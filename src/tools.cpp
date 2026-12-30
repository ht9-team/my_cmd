#include "tools.hpp"
#include "dialogs.h"
#include <putty/mycmd.h>
#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace {
std::string_view resource(int id) {
    HRSRC item=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);
    HGLOBAL loaded=item ? LoadResource(nullptr,item) : nullptr;
    auto data=loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    if (!data) throw std::runtime_error("Missing built-in resource");
    return {data,SizeofResource(nullptr,item)};
}

void attachConsole() {
    // GUI processes have no automatic console attachment. Preserve pipes and
    // redirected files passed by the caller. Reopen only real console streams.
    AttachConsole(ATTACH_PARENT_PROCESS);
    auto bind=[](DWORD id,FILE* stream,const char* device,const char* mode) {
        DWORD flags;
        if (!GetConsoleMode(GetStdHandle(id),&flags)) return;
        FILE* reopened=nullptr;
        if (freopen_s(&reopened,device,mode,stream)!=0)
            throw std::runtime_error("Cannot open console stream");
    };
    bind(STD_INPUT_HANDLE,stdin,"CONIN$","r");
    bind(STD_OUTPUT_HANDLE,stdout,"CONOUT$","w");
    bind(STD_ERROR_HANDLE,stderr,"CONOUT$","w");
}

int installAliases() {
    // Aliases are private to this ConPTY. START /WAIT makes cmd wait for the
    // GUI-subsystem image, including when the caller needs its exit status.
    for (auto name : {L"plink",L"pscp",L"psftp"}) {
        std::wstring alias=name, shell=L"cmd.exe";
        std::wstring target=L"start \"\" /b /wait \"%MY_CMD_EXE%\" --"+alias+L" $*";
        if (!AddConsoleAliasW(alias.data(),target.data(),shell.data())) return 1;
    }
    return 0;
}
}

std::optional<int> runTool(wchar_t* command) {
    std::wstring request;
    std::wstring_view line=command;
    if (line==L"--remote-session") {
        // The GUI supplies the entire command privately to this session.
        // Host and key file names never pass through cmd.exe's parser.
        DWORD n=GetEnvironmentVariableW(L"MY_CMD_REQUEST",nullptr,0);
        if (!n) return 2;
        request.resize(n);
        DWORD used=GetEnvironmentVariableW(L"MY_CMD_REQUEST",request.data(),n);
        if (!used || used>=n) return 2;
        SetEnvironmentVariableW(L"MY_CMD_REQUEST",nullptr);
        request.resize(used);
        command=request.data();
        line=request;
    }
    auto arg=line.substr(0,line.find_first_of(L" \t"));
    if (arg!=L"--plink" && arg!=L"--pscp" && arg!=L"--psftp" &&
        arg!=L"--licenses" && arg!=L"--init-cmd") return std::nullopt;

    attachConsole();
    if (arg==L"--init-cmd") return installAliases();
    if (arg==L"--licenses") {
        for (int id : {IDR_PUTTY_LICENSE,IDR_TOML_LICENSE}) {
            auto s=resource(id);
            std::fwrite(s.data(),1,s.size(),stdout);
            std::putchar('\n');
        }
        return std::ferror(stdout) ? 1 : 0;
    }
    auto tool=arg==L"--plink" ? MYCMD_PLINK : arg==L"--pscp" ? MYCMD_PSCP : MYCMD_PSFTP;
    return mycmd_putty(tool,command);
}

void createSettingsIfMissing(const std::filesystem::path& path) {
    auto sample=resource(IDR_DEFAULT_SETTINGS);
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) {
        DWORD error=GetLastError();
        if (error==ERROR_FILE_EXISTS) return;
        throw std::system_error(int(error),std::system_category(),"Cannot create settings.toml");
    }
    DWORD bytes=0;
    bool written=WriteFile(file,sample.data(),DWORD(sample.size()),&bytes,nullptr) && bytes==sample.size();
    CloseHandle(file);
    if (!written) {
        DeleteFileW(path.c_str());
        throw std::runtime_error("Cannot write settings.toml");
    }
}
