#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct FileItem {
    std::filesystem::path path;
    bool directory=false;
    uint64_t bytes=0,modified=0;
};
enum class FileOrder { name,reverseName,newest,oldest,largest,smallest };
inline constexpr const wchar_t* orderNames[]={L"名称升序",L"名称降序",L"最近修改",L"最早修改",L"从大到小",L"从小到大"};
struct FolderContents {
    std::filesystem::path folder;
    std::vector<FileItem> items;
    int index=-1;
    bool truncated=false;
};
constexpr size_t MaxEntries=20000;
int orderFiles(std::vector<FileItem>& items,FileOrder order,const std::filesystem::path& selected);
FolderContents listFolder(const std::filesystem::path& path,const std::filesystem::path& focus,
                          FileOrder order,const std::atomic_size_t& sequence,size_t ticket);
std::wstring fileSizeText(uint64_t bytes);
std::wstring modifiedText(uint64_t stamp,bool compact=false);
