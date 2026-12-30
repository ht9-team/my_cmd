#include "workspace.hpp"
#include "settings.hpp"
#include "remote.hpp"
#include <objbase.h>
#include <shlobj.h>
#include <toml++/toml.hpp>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fs=std::filesystem;
namespace {
std::string serialize(const Snapshot& state) {
    auto b=state.normal;
    toml::table data{{"version",1},{"current",state.current},{"maximized",state.maximized},
                     {"x",int(b.left)},{"y",int(b.top)},{"w",int(b.right-b.left)},{"h",int(b.bottom-b.top)}};
    toml::array tabs;
    for (auto& tab:state.tabs) {
        toml::array nodes;
        for (auto& item:tab) {
            toml::table n{{"split",item.split}};
            if (item.split) n.insert("ratio",double(item.ratio));
            else {
                n.insert("directory",utf8(item.directory.wstring()));
                n.insert("shell",int(item.shell));
                n.insert("focus",item.focused);
            }
            nodes.push_back(std::move(n));
        }
        toml::table t;
        t.insert("nodes",std::move(nodes));
        tabs.push_back(std::move(t));
    }
    data.insert("tabs",std::move(tabs));
    std::ostringstream out;
    out<<data;
    return out.str();
}
Snapshot load(const fs::path& file) {
    auto invalid=[] { throw std::runtime_error("无法读取窗口记录"); };
    if (fs::file_size(file)>2*1024*1024) invalid();
    std::ifstream in(file,std::ios::binary);
    auto data=toml::parse(in);
    auto tabs=data["tabs"].as_array();
    if (data["version"].value_or(0)!=1 || !tabs || tabs->empty() || tabs->size()>128) invalid();
    Snapshot result;
    result.current=std::clamp(data["current"].value_or(0),0,int(tabs->size())-1);
    result.maximized=data["maximized"].value_or(false);
    auto x=std::clamp(data["x"].value_or(0),-100000,100000);
    auto y=std::clamp(data["y"].value_or(0),-100000,100000);
    result.normal={x,y,x+std::clamp(data["w"].value_or(1020),350,16384),
                        y+std::clamp(data["h"].value_or(680),220,16384)};
    size_t panes=0;
    for (auto& tab:*tabs) {
        auto nodes=toml::node_view{tab}["nodes"].as_array();
        if (!nodes || nodes->empty() || nodes->size()>31) invalid();
        auto& out=result.tabs.emplace_back();
        int needed=1;
        for (auto& nodeValue:*nodes) {
            toml::node_view item{nodeValue};
            SavedNode node;
            node.split=item["split"].value_or(-1);
            if (!needed || node.split<0 || node.split>2) invalid();
            if (node.split) {
                ++needed;
                auto ratio=item["ratio"].value_or(0.5);
                if (!std::isfinite(ratio)) invalid();
                node.ratio=float(std::clamp(ratio,0.1,0.9));
            } else {
                if (++panes>256) invalid();
                --needed;
                node.focused=item["focus"].value_or(false);
                node.shell=ShellKind(std::clamp(item["shell"].value_or(0),0,int(ShellKind::remote)));
                node.directory=wide(item["directory"].value_or(std::string{}));
            }
            out.push_back(std::move(node));
        }
        if (needed) invalid();
    }
    return result;
}
bool validId(const std::wstring& id) {
    GUID value{};
    return id.size()==38 && id[0]==L'{' && id.back()==L'}' && SUCCEEDED(CLSIDFromString(id.c_str(),&value));
}
void launchWindow(const std::wstring& id) {
    auto exe=appExecutable();
    std::wstring command=L"\""+exe.wstring()+L"\" --resume "+id;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))
        throw std::runtime_error("无法恢复其他窗口，请稍后重试");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}
}
Workspace::~Workspace() { if (enabled()) CloseHandle(lock); }
bool Workspace::claim(const std::wstring& id) {
    if (!validId(id)) throw std::runtime_error("无效的窗口编号");
    auto marker=root/(id+L".lock");
    lock=CreateFileW(marker.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                     FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if (!enabled()) return false;
    file=root/(id+L".toml");
    return true;
}
std::vector<std::wstring> Workspace::inactive(bool onlyIfFirst) const {
    std::vector<std::wstring> result;
    if (root.empty()) return result;
    // A power loss can leave the marker on disk. Only an open exclusive
    // handle represents a running window, so reclaim stale markers.
    auto busy=[](const fs::path& marker) {
        HANDLE stale=CreateFileW(marker.c_str(),DELETE,0,nullptr,OPEN_EXISTING,
                                 FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if (stale!=INVALID_HANDLE_VALUE) { CloseHandle(stale); return false; }
        return GetLastError()!=ERROR_FILE_NOT_FOUND;
    };
    for (auto& entry:fs::directory_iterator(root)) {
        auto path=entry.path();
        auto id=path.stem().wstring();
        if (!validId(id)) continue;
        if (path.extension()==L".lock" && onlyIfFirst && busy(path)) return {};
        if (path.extension()!=L".toml" || path==file || !entry.is_regular_file()) continue;
        if (busy(root/(id+L".lock"))) continue;
        result.push_back(id);
    }
    std::sort(result.begin(),result.end());
    return result;
}
bool Workspace::begin(bool resume,const std::wstring& id,Snapshot& saved) {
    wchar_t local[32768]{};
    auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
    if (!n || n>=32768) throw std::runtime_error("无法获取本机用户目录");
    root=fs::path(local)/L"MyCmd"/L"Sessions";
    fs::create_directories(root);
    if (!id.empty()) {
        if (!claim(id)) return false;
        saved=load(file);
        return true;
    }
    auto ids=resume?inactive(true):std::vector<std::wstring>{};
    for (auto& candidate:ids) {
        Snapshot parsed;
        try { parsed=load(root/(candidate+L".toml")); } catch (...) { continue; }
        if (!claim(candidate)) break;
        saved=std::move(parsed);
        return true;
    }
    GUID value{};
    wchar_t guid[40]{};
    if (FAILED(CoCreateGuid(&value)) || !StringFromGUID2(value,guid,40) || !claim(guid))
        throw std::runtime_error("无法记录此窗口");
    return true;
}
int Workspace::reopen() const {
    int count=0;
    for (auto& id:inactive(false)) {
        try { (void)load(root/(id+L".toml")); } catch (...) { continue; }
        launchWindow(id);
        if (++count==32) break;
    }
    return count;
}
void Workspace::save(const Snapshot& state) {
    if (!enabled() || state.tabs.empty()) return;
    auto text=serialize(state);
    if (text==previous) return;
    auto temp=file;
    temp+=L".tmp";
    HANDLE f=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f==INVALID_HANDLE_VALUE) throw std::runtime_error("无法写入窗口记录");
    DWORD n=0;
    bool ok=WriteFile(f,text.data(),DWORD(text.size()),&n,nullptr) && n==text.size() && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        throw std::runtime_error("无法保存窗口记录");
    }
    previous=std::move(text);
}
void Workspace::discard() {
    if (enabled()) DeleteFileW(file.c_str());
    previous.clear();
}

namespace {
constexpr wchar_t appPath[]=LR"(Software\Microsoft\Windows\CurrentVersion\App Paths\my_cmd.exe)";
constexpr wchar_t owner[]=L"HT9.MyCmd.v1";
struct Key {
    HKEY key=nullptr;
    ~Key() { if (key) RegCloseKey(key); }
    void set(const wchar_t* name,const std::wstring& value) {
        if (RegSetValueExW(key,name,0,REG_SZ,reinterpret_cast<const BYTE*>(value.c_str()),
                           DWORD((value.size()+1)*sizeof(wchar_t)))!=ERROR_SUCCESS)
            throw std::runtime_error("无法写入当前用户注册表");
    }
};
bool owned(const std::wstring& path) {
    wchar_t value[64]{};
    DWORD bytes=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,path.c_str(),L"MyCmdOwner",RRF_RT_REG_SZ,nullptr,value,&bytes)
            ==ERROR_SUCCESS && std::wstring_view(value)==owner;
}
struct Verb { std::wstring path,label,arguments; };
}
bool integrationInstalled() { return owned(appPath); }
void setIntegration(bool install) {
    const std::wstring base=LR"(Software\Classes\)";
    std::vector<Verb> verbs{{appPath,L"",L""}};
    for (auto folder:{L"Directory",L"Directory\\Background",L"Drive"}) {
        bool background=std::wstring_view(folder)==L"Directory\\Background";
        verbs.push_back({base+folder+LR"(\shell\MyCmd)",L"在此处打开 My Cmd",
                         background?L"--here \"%V\"":L"--here \"%1\""});
    }
    for (auto ext:{L".md",L".markdown",L".txt",L".log",L".png",L".bmp",L".jpg",L".jpeg",L".gif",L".tif",L".tiff",L".ico"})
        verbs.push_back({base+L"SystemFileAssociations\\"+ext+LR"(\shell\MyCmdPreview)",
                         L"使用 My Cmd 预览",L"--view \"%1\""});
    std::wstring exe=appExecutable().wstring();
    for (const auto& verb:verbs) {
        Key current;
        auto result=RegOpenKeyExW(HKEY_CURRENT_USER,verb.path.c_str(),0,KEY_READ,&current.key);
        if (result==ERROR_FILE_NOT_FOUND || result==ERROR_PATH_NOT_FOUND) continue;
        if (install && (result!=ERROR_SUCCESS || !owned(verb.path)))
            throw std::runtime_error("注册项已由其他程序使用，未修改");
    }
    for (const auto& verb:verbs) {
        if (!install) {
            if (owned(verb.path) && RegDeleteTreeW(HKEY_CURRENT_USER,verb.path.c_str())!=ERROR_SUCCESS)
                throw std::runtime_error("无法移除 My Cmd 注册项");
            continue;
        }
        auto create=[](Key& key,const std::wstring& path) {
            if (RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_WRITE,nullptr,&key.key,nullptr)!=ERROR_SUCCESS)
                throw std::runtime_error("无法注册 My Cmd");
        };
        Key key;
        create(key,verb.path);
        key.set(L"MyCmdOwner",owner);
        if (verb.arguments.empty()) { key.set(nullptr,exe); continue; }
        key.set(nullptr,verb.label);
        key.set(L"Icon",L"\""+exe+L"\",0");
        Key command;
        create(command,verb.path+L"\\command");
        command.set(nullptr,L"\""+exe+L"\" "+verb.arguments);
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
}
