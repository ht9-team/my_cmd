#include "resources.hpp"
#include "dialogs.h"
#include <windows.h>
#include <objbase.h>
#include <stdexcept>
#include <system_error>

std::string_view resource(int id) {
    HRSRC item=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);
    HGLOBAL loaded=item ? LoadResource(nullptr,item) : nullptr;
    auto data=loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    if (!data) throw std::runtime_error("Missing built-in resource");
    return {data,SizeofResource(nullptr,item)};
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

void writeAtomic(const std::filesystem::path& file,std::string_view text,bool overwrite,bool external) {
    if (text.size()>MAXDWORD) throw std::runtime_error("文件过大");
    auto temp=file;
    if (external) {
        GUID id{};
        wchar_t suffix[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id,suffix,40))
            throw std::runtime_error("无法创建临时文件");
        temp+=suffix;
    }
    temp+=L".tmp";
    HANDLE f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,external?CREATE_NEW:CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f==INVALID_HANDLE_VALUE) throw std::runtime_error("无法写入文件");
    DWORD n=0;
    bool ok=WriteFile(f,text.data(),DWORD(text.size()),&n,nullptr) && n==text.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(),file.c_str(),(overwrite?MOVEFILE_REPLACE_EXISTING:0)|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        throw std::runtime_error("无法保存文件");
    }
}
