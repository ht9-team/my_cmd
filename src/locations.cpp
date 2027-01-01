#include "locations.hpp"
#include "resources.hpp"
#include "settings.hpp"
#include "workspace.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs=std::filesystem;
fs::path localRoot() {
    wchar_t local[32768]{};
    auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
    if (!n || n>=32768) throw std::runtime_error("无法获取本机用户目录");
    return fs::path(local)/L"MyCmd";
}
fs::path normalizedLocation(fs::path path) {
    path=path.lexically_normal();
    if (!path.has_filename() && path!=path.root_path()) path=path.parent_path();
    return path;
}
namespace {
constexpr size_t MaxFavorites=128,MaxFileSize=2*1024*1024;
struct WriteLock {
    HANDLE handle;
    ~WriteLock() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
Locations readLocations(const fs::path& file) {
    if (!fs::exists(file)) return {};
    if (fs::file_size(file)>MaxFileSize) throw std::runtime_error("收藏文件过大");
    std::ifstream in(file,std::ios::binary);
    if (!in) throw std::runtime_error("无法读取收藏文件");
    auto data=toml::parse(in);
    auto entries=data["folders"].as_array();
    if (data["version"].value_or(0)!=1 || !entries || entries->size()>MaxFavorites)
        throw std::runtime_error("收藏文件格式无效");
    Locations result;
    for (const auto& entry:*entries) {
        auto value=entry.value_exact<std::string>();
        if (!value || value->find('\0')!=value->npos) throw std::runtime_error("收藏路径无效");
        auto path=normalizedLocation(wide(*value));
        if (!path.is_absolute()) throw std::runtime_error("收藏路径需要使用绝对路径");
        if (!containsLocation(result,path)) result.push_back(std::move(path));
    }
    return result;
}
}
bool sameLocation(const fs::path& a,const fs::path& b) {
    return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL;
}
bool containsLocation(const Locations& paths,const fs::path& path) {
    auto key=normalizedLocation(path);
    return std::any_of(paths.begin(),paths.end(),[&](const auto& item){return sameLocation(item,key);});
}
Locations favoriteFolders() {
    return readLocations(localRoot()/L"Favorites.toml");
}
void setFavorite(const fs::path& folder,bool saved) {
    if (!folder.is_absolute() || folder.native().find(L'\0')!=std::wstring::npos)
        throw std::runtime_error("请选择有效的目录");
    auto path=normalizedLocation(folder);
    auto root=localRoot();
    fs::create_directories(root);
    // Serialize the complete read/modify/replace operation across windows.
    // Explicit add/remove remains idempotent even with a stale picker.
    WriteLock lock{CreateFileW((root/L"Favorites.lock").c_str(),GENERIC_WRITE|DELETE,0,nullptr,
                               OPEN_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,nullptr)};
    if (lock.handle==INVALID_HANDLE_VALUE) throw std::runtime_error("无法锁定收藏文件，请稍后重试");
    auto file=root/L"Favorites.toml";
    auto folders=readLocations(file);
    if (containsLocation(folders,path)==saved) return;
    if (saved) {
        if (folders.size()>=MaxFavorites) throw std::runtime_error("最多收藏 128 个目录");
        folders.insert(folders.begin(),path);
    } else std::erase_if(folders,[&](const auto& entry){return sameLocation(entry,path);});
    toml::array entries;
    for (const auto& item:folders) entries.push_back(utf8(item.native()));
    std::ostringstream text;
    text<<toml::table{{"version",1},{"folders",std::move(entries)}};
    auto bytes=text.str();
    if (bytes.size()>MaxFileSize) throw std::runtime_error("收藏文件过大");
    writeAtomic(file,bytes,true,true);
}
Locations namedWorkspaces(const fs::path& startup) {
    Locations result;
    if (!startup.empty()) result.push_back(normalizedLocation(startup));
    auto first=result.size();
    // Do not parse bundles, follow saved directories or access the startup
    // location until the user has confirmed which workspace to launch.
    for (const auto& entry:fs::directory_iterator(workspaceFolder())) {
        const auto& file=entry.path();
        if (_wcsicmp(file.extension().c_str(),L".toml") || (first && sameLocation(file,result.front()))) continue;
        std::error_code ec;
        if (entry.is_regular_file(ec)) result.push_back(file);
    }
    std::sort(result.begin()+first,result.end(),[](const auto& a,const auto& b) {
        return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN;
    });
    return result;
}
