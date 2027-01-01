#include "file_list.hpp"
#include "locations.hpp"
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <stdexcept>

namespace fs=std::filesystem;
namespace {
std::wstring extension(const fs::path& path) {
    auto ext=path.extension().wstring();
    for (auto& c:ext) c=wchar_t(std::towlower(c));
    return ext;
}
uint64_t value(DWORD high,DWORD low) { return (uint64_t(high)<<32)|low; }
std::wstring_view leaf(const fs::path& path) {
    std::wstring_view name=path.native();
    return name.substr(name.find_last_of(L"\\/")+1);
}
int compareName(const fs::path& a,const fs::path& b) {
    auto x=leaf(a),y=leaf(b);
    auto order=CompareStringOrdinal(x.data(),int(x.size()),y.data(),int(y.size()),TRUE);
    if (order==CSTR_EQUAL || !order) return x.compare(y);
    return order-CSTR_EQUAL;
}
struct Search {
    HANDLE handle;
    ~Search() { if (handle!=INVALID_HANDLE_VALUE) FindClose(handle); }
};
}
static bool pictureExtension(std::wstring_view ext) {
    for (auto s:{L".png",L".jpeg",L".jpg",L".gif",L".bmp",L".tif",L".tiff",L".ico",L".webp",L".jfif"})
        if (ext==s) return true;
    return false;
}

bool isPicture(const fs::path& file) { return pictureExtension(extension(file)); }
static bool markdownExtension(std::wstring_view ext) {
    return ext==L".md" || ext==L".markdown" || ext==L".mdown";
}
bool isMarkdown(const fs::path& file) { return markdownExtension(extension(file)); }
FileFilter fileType(const FileItem& item) {
    if (item.directory) return FileFilter::folders;
    auto ext=extension(item.path);
    if (pictureExtension(ext)) return FileFilter::picture;
    if (markdownExtension(ext)) return FileFilter::markdown;
    auto name=item.path.filename();
    if (!_wcsicmp(name.c_str(),L"CMakeLists.txt") || !_wcsicmp(name.c_str(),L"Makefile"))
        return FileFilter::code;
    if (ext==L".txt" || ext==L".log" || ext==L".csv" || ext==L".tsv" || ext==L".out")
        return FileFilter::text;
    for (auto type:{L".cpp",L".cc",L".cxx",L".c",L".h",L".hpp",L".cs",L".py",L".go",L".rs",L".rb",
         L".ts",L".js",L".tsx",L".jsx",L".html",L".css",L".sh",L".ps1",L".bat",L".cmd",L".java",
         L".ini",L".conf",L".toml",L".yaml",L".yml",L".xml",L".json",L".cmake",L".sql"})
        if (ext==type) return FileFilter::code;
    return FileFilter::all;
}
bool showFile(const FileItem& item,FileFilter filter) {
    return item.directory || filter==FileFilter::all || fileType(item)==filter;
}
int orderFiles(std::vector<FileItem>& items,FileOrder order,const fs::path& selected) {
    std::sort(items.begin(),items.end(),[order](const FileItem& a,const FileItem& b) {
        if (a.directory!=b.directory) return a.directory;
        if ((order==FileOrder::newest || order==FileOrder::oldest) && a.modified!=b.modified)
            return order==FileOrder::newest?a.modified>b.modified:a.modified<b.modified;
        if ((order==FileOrder::largest || order==FileOrder::smallest) && !a.directory && a.bytes!=b.bytes)
            return order==FileOrder::largest?a.bytes>b.bytes:a.bytes<b.bytes;
        int names=compareName(a.path,b.path);
        return order==FileOrder::reverseName?names>0:names<0;
    });
    if (selected.empty()) return -1;
    int fallback=-1;
    for (int i=0;i<int(items.size());++i) {
        const auto& path=items[i].path;
        if (path==selected) return i;
        if (fallback<0 && sameLocation(path,selected)) fallback=i;
    }
    return fallback;
}
FolderContents listFolder(const fs::path& requested,const fs::path& focus,FileOrder order,
                          const std::atomic_size_t& sequence,size_t ticket) {
    auto path=normalizedLocation(fs::absolute(requested));
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&attr))
        throw std::runtime_error("文件不存在或无法访问");
    bool directory=(attr.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
    FolderContents result;
    result.folder=directory?path:path.parent_path();
    auto target=directory?(focus.empty()?result.folder/L"README.md":focus):path;
    // Use metadata from enumeration itself. Avoid stat calls for each row,
    // particularly on large network folders and during every sort.
    WIN32_FIND_DATAW data{};
    Search search{FindFirstFileExW((result.folder/L"*").c_str(),FindExInfoBasic,&data,FindExSearchNameMatch,nullptr,0)};
    if (search.handle!=INVALID_HANDLE_VALUE) {
        do {
            if (sequence!=ticket) return {};
            std::wstring_view name=data.cFileName;
            if (name==L"." || name==L"..") continue;
            if (result.items.size()==MaxEntries) { result.truncated=true; break; }
            bool dir=(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
            result.items.push_back({result.folder/data.cFileName,dir,value(data.nFileSizeHigh,data.nFileSizeLow),
                value(data.ftLastWriteTime.dwHighDateTime,data.ftLastWriteTime.dwLowDateTime)});
        } while (FindNextFileW(search.handle,&data));
        if (!result.truncated && GetLastError()!=ERROR_NO_MORE_FILES) throw std::runtime_error("无法读取目录");
    } else if (GetLastError()!=ERROR_FILE_NOT_FOUND) throw std::runtime_error("无法访问目录");
    result.index=orderFiles(result.items,order,target);
    if (!directory && result.index<0) {
        if (result.items.size()==MaxEntries) result.items.pop_back();
        result.items.push_back({path,false,value(attr.nFileSizeHigh,attr.nFileSizeLow),
            value(attr.ftLastWriteTime.dwHighDateTime,attr.ftLastWriteTime.dwLowDateTime)});
        result.index=orderFiles(result.items,order,path);
    }
    return result;
}
std::wstring fileSizeText(uint64_t bytes) {
    if (bytes<1024) return std::to_wstring(bytes)+L" B";
    constexpr const wchar_t* units[]={L"KiB",L"MiB",L"GiB",L"TiB",L"PiB",L"EiB"};
    double size=double(bytes)/1024;
    size_t unit=0;
    while (size>=1024 && unit+1<std::size(units)) { size/=1024; ++unit; }
    wchar_t text[48]{};
    swprintf_s(text,size<10?L"%.1f %ls":L"%.0f %ls",size,units[unit]);
    return text;
}
std::wstring modifiedText(uint64_t stamp,bool compact) {
    FILETIME utc{DWORD(stamp),DWORD(stamp>>32)};
    SYSTEMTIME time{},local{};
    if (!stamp || !FileTimeToSystemTime(&utc,&time) || !SystemTimeToTzSpecificLocalTime(nullptr,&time,&local)) return {};
    wchar_t text[32]{};
    if (compact) {
        SYSTEMTIME today{};
        GetLocalTime(&today);
        if (local.wYear==today.wYear && local.wMonth==today.wMonth && local.wDay==today.wDay)
            swprintf_s(text,L"%02u:%02u",local.wHour,local.wMinute);
        else if (local.wYear==today.wYear) swprintf_s(text,L"%02u-%02u",local.wMonth,local.wDay);
        else swprintf_s(text,L"%04u-%02u",local.wYear,local.wMonth);
    } else swprintf_s(text,L"%04u-%02u-%02u %02u:%02u",local.wYear,local.wMonth,local.wDay,local.wHour,local.wMinute);
    return text;
}
