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
enum class FileFilter { all,picture,markdown,text,code,folders };
inline constexpr const wchar_t* filterNames[]={L"全部类型",L"图片",L"Markdown",L"文本与日志",L"源码与配置",L"仅文件夹"};
bool isPicture(const std::filesystem::path& file);
bool isMarkdown(const std::filesystem::path& file);
FileFilter fileType(const FileItem& item);
bool showFile(const FileItem& item,FileFilter filter);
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
