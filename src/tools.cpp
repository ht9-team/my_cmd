#include "tools.hpp"
#include "thumbnail.hpp"
#include <objbase.h>
#include "dialogs.h"
#include "resources.hpp"
#include <putty/mycmd.h>
#include <windows.h>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <cstdlib>

namespace {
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

// PuTTY can exit from inside a callback. Restore the caller's console even
// on those paths, so the next local CMD prompt still echoes and edits text.
void preserveConsole() {
    static DWORD inputMode,outputMode;
    static const bool input=GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),&inputMode)!=FALSE;
    static const bool output=GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE),&outputMode)!=FALSE;
    static const UINT inputCP=GetConsoleCP(),outputCP=GetConsoleOutputCP();
    std::atexit([] {
        if (input) SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE),inputMode);
        if (output) SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE),outputMode);
        if (inputCP && inputCP!=GetConsoleCP()) SetConsoleCP(inputCP);
        if (outputCP && outputCP!=GetConsoleOutputCP()) SetConsoleOutputCP(outputCP);
    });
}

int installAliases() {
    // Aliases are private to this ConPTY. START /WAIT makes cmd wait for the
    // GUI-subsystem image, including when the caller needs its exit status.
    for (auto name : {L"plink",L"pscp",L"psftp",L"imgcat"}) {
        std::wstring alias=name, shell=L"cmd.exe";
        std::wstring target=L"start \"\" /b /wait \"%MY_CMD_EXE%\" --"+alias+L" $*";
        if (!AddConsoleAliasW(alias.data(),target.data(),shell.data())) return 1;
    }
    std::wstring alias=L"view",shell=L"cmd.exe",target=L"start \"\" \"%MY_CMD_EXE%\" --view $*";
    if (!AddConsoleAliasW(alias.data(),target.data(),shell.data())) return 1;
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
    if (arg==L"--imgcat") {
        if (arg.size()>=line.size()) return 2;
        auto name=line.substr(arg.size()+1);
        while (!name.empty() && name.front()==L' ') name.remove_prefix(1);
        if (name.size()>=2 && name.front()==L'"' && name.back()==L'"') name=name.substr(1,name.size()-2);
        if (name.empty()) return 2;
        attachConsole();
        preserveConsole();
        if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
        int status=printThumbnail(std::filesystem::path(name));
        CoUninitialize();
        if (status) std::fputs("Cannot show image. Check the path, file size and console output.\n",stderr);
        return status;
    }
    if (arg!=L"--plink" && arg!=L"--pscp" && arg!=L"--psftp" &&
        arg!=L"--licenses" && arg!=L"--init-cmd") return std::nullopt;

    attachConsole();
    if (arg==L"--init-cmd") return installAliases();
    if (arg==L"--licenses") {
        for (int id : {IDR_PUTTY_LICENSE,IDR_TOML_LICENSE,IDR_MD4C_LICENSE}) {
            auto s=resource(id);
            std::fwrite(s.data(),1,s.size(),stdout);
            std::putchar('\n');
        }
        return std::ferror(stdout) ? 1 : 0;
    }
    auto tool=arg==L"--plink" ? MYCMD_PLINK : arg==L"--pscp" ? MYCMD_PSCP : MYCMD_PSFTP;
    preserveConsole();
    return mycmd_putty(tool,command);
}
