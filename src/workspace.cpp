#include "resources.hpp"
#include "locations.hpp"
#include "workspace.hpp"
#include "settings.hpp"
#include "remote.hpp"
#include <objbase.h>
#include <ktmw32.h>
#include <shlobj.h>
#include <toml++/toml.hpp>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fs=std::filesystem;
std::wstring cleanTabName(std::wstring text) {
    std::erase_if(text,[](wchar_t c){return c<32 || c==127 || c==0x2028 || c==0x2029;});
    text.erase(0,text.find_first_not_of(L' '));
    if (text.size()>MaxTabName) text.resize(MaxTabName);
    if (!text.empty() && text.back()>=0xd800 && text.back()<=0xdbff) text.pop_back();
    text.erase(text.find_last_not_of(L' ')+1);
    return text;
}
namespace {
std::string serialize(const Snapshot& state) {
    auto b=state.normal;
    toml::table data{{"version",1},{"current",state.current},{"maximized",state.maximized},
                     {"x",int(b.left)},{"y",int(b.top)},{"w",int(b.right-b.left)},{"h",int(b.bottom-b.top)}};
    toml::array tabs;
    for (auto& tab:state.tabs) {
        toml::array nodes;
        for (auto& item:tab.nodes) {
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
        if (!tab.options.name.empty()) t.insert("name",utf8(tab.options.name));
        if (!tab.options.group.empty()) t.insert("group",utf8(tab.options.group));
        if (tab.options.color) t.insert("color",int(tab.options.color));
        if (tab.options.pinned) t.insert("pinned",true);
        if (tab.options.zoomed && tab.nodes.size()>1) t.insert("zoomed",true);
        t.insert("nodes",std::move(nodes));
        tabs.push_back(std::move(t));
    }
    data.insert("tabs",std::move(tabs));
    std::ostringstream out;
    out<<data;
    return out.str();
}
constexpr size_t MaxBytes=2*1024*1024;
Snapshot parseSnapshot(const toml::table& data) {
    auto invalid=[] { throw std::runtime_error("无法读取窗口记录"); };
    auto tabs=data["tabs"].as_array();
    if (data["version"].value_or(0)!=1 || !tabs || tabs->empty() || tabs->size()>MaxTabs) invalid();
    Snapshot result;
    result.current=std::clamp(data["current"].value_or(0),0,int(tabs->size())-1);
    result.maximized=data["maximized"].value_or(false);
    auto x=std::clamp(data["x"].value_or(0),-100000,100000);
    auto y=std::clamp(data["y"].value_or(0),-100000,100000);
    result.normal={x,y,x+std::clamp(data["w"].value_or(1020),350,16384),
                        y+std::clamp(data["h"].value_or(680),220,16384)};
    size_t panes=0;
    for (auto& tab:*tabs) {
        toml::node_view entry{tab};
        auto nodes=entry["nodes"].as_array();
        if (!nodes || nodes->empty() || nodes->size()>2*MaxPerTab-1) invalid();
        auto& saved=result.tabs.emplace_back();
        saved.options.name=cleanTabName(wide(entry["name"].value_or(std::string{})));
        saved.options.group=cleanTabName(wide(entry["group"].value_or(std::string{})));
        auto color=entry["color"].value_or(0);
        if (color>0 && size_t(color)<std::size(tabColors)) saved.options.color=unsigned(color);
        saved.options.pinned=entry["pinned"].value_or(false);
        saved.options.zoomed=nodes->size()>1 && entry["zoomed"].value_or(false);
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
                if (++panes>MaxPanes) invalid();
                --needed;
                node.focused=item["focus"].value_or(false);
                node.shell=ShellKind(std::clamp(item["shell"].value_or(0),0,int(ShellKind::remote)));
                node.directory=wide(item["directory"].value_or(std::string{}));
            }
            saved.nodes.push_back(std::move(node));
        }
        if (needed) invalid();
    }
    // Hand-edited files can interleave pinned and normal tabs. Follow the
    // active tab through the same stable partition used for display.
    auto pinned=[](const SavedTab& tab){return tab.options.pinned;};
    auto active=result.tabs.begin()+result.current;
    auto before=std::count_if(result.tabs.begin(),active,pinned);
    if (pinned(*active)) result.current=int(before);
    else result.current+=int(std::count_if(active,result.tabs.end(),pinned));
    std::stable_partition(result.tabs.begin(),result.tabs.end(),pinned);
    return result;
}
fs::path backup(fs::path path) { return path.replace_extension(L".bak"); }
Snapshot load(const fs::path& path) {
    auto read=[](const fs::path& p) {
        if (fs::file_size(p)>MaxBytes) throw std::runtime_error("窗口记录过大");
        std::ifstream in(p,std::ios::binary);
        return parseSnapshot(toml::parse(in));
    };
    try { return read(path); }
    catch (const std::exception&) {
        auto state=read(backup(path));
        state.recovered=true;
        return state;
    }
}
bool validId(const std::wstring& id) {
    GUID value{};
    return id.size()==38 && id[0]==L'{' && id.back()==L'}' && SUCCEEDED(CLSIDFromString(id.c_str(),&value));
}
void launchWindow(const std::wstring& arguments) {
    auto exe=appExecutable();
    std::wstring command=L"\""+exe.wstring()+L"\" "+arguments;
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
        if ((path.extension()!=L".toml" && path.extension()!=L".bak") ||
            path==file || (!file.empty() && path==backup(file)) || !entry.is_regular_file()) continue;
        if (busy(root/(id+L".lock"))) continue;
        result.push_back(id);
    }
    std::sort(result.begin(),result.end());
    result.erase(std::unique(result.begin(),result.end()),result.end());
    return result;
}
bool Workspace::begin(bool resume,const std::wstring& id,Snapshot& saved,bool explicitRestore) {
    root=localRoot()/L"Sessions";
    fs::create_directories(root);
    if (!id.empty()) {
        if (!claim(id)) return false;
        saved=load(file);
        previous=serialize(saved);
        repair=saved.recovered;
        return true;
    }
    auto ids=resume?inactive(!explicitRestore):std::vector<std::wstring>{};
    for (auto& candidate:ids) {
        Snapshot parsed;
        try { parsed=load(root/(candidate+L".toml")); } catch (...) { continue; }
        if (!claim(candidate)) break;
        saved=std::move(parsed);
        previous=serialize(saved);
        repair=saved.recovered;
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
        launchWindow(L"--resume "+id);
        if (++count==32) break;
    }
    return count;
}
void Workspace::save(const Snapshot& state) {
    if (!enabled() || state.tabs.empty()) return;
    auto text=serialize(state);
    if (!repair && text==previous) return;
    if (text.size()>MaxBytes) throw std::runtime_error("窗口记录超过 2 MiB，请减少标签或分屏");
    // Never replace either known-good copy with a snapshot our reader rejects.
    (void)parseSnapshot(toml::parse(text));
    if (!repair) writeAtomic(backup(file),previous.empty()?text:previous);
    writeAtomic(file,text);
    previous=std::move(text);
    repair=false;
}
void Workspace::discard() {
    if (enabled()) { DeleteFileW(backup(file).c_str()); DeleteFileW(file.c_str()); }
    previous.clear();
}

namespace {
constexpr size_t MaxBundle=8*1024*1024,MaxWindows=32;
std::vector<Snapshot> parseBundle(const toml::table& data) {
    auto list=data["windows"].as_array();
    if (data["workspace_version"].value_or(0)!=1 || !list || list->empty() || list->size()>MaxWindows)
        throw std::runtime_error("工作区格式无效或超过 32 个窗口");
    std::vector<Snapshot> result;
    size_t panes=0;
    for (auto& item:*list) {
        if (!item.is_table()) throw std::runtime_error("工作区窗口格式无效");
        auto window=parseSnapshot(*item.as_table());
        if (serialize(window).size()>MaxBytes) throw std::runtime_error("单个窗口记录超过 2 MiB");
        for (auto& tab:window.tabs)
            for (auto& node:tab.nodes) if (!node.split && ++panes>MaxPanes)
                throw std::runtime_error("工作区超过 256 个窗格");
        result.push_back(std::move(window));
    }
    return result;
}
}
fs::path workspaceFolder() {
    auto path=localRoot()/L"Workspaces";
    fs::create_directories(path);
    return path;
}
std::vector<Snapshot> readBundle(const fs::path& path) {
    if (!fs::is_regular_file(path) || fs::file_size(path)>MaxBundle)
        throw std::runtime_error("工作区文件不可用或超过 8 MiB");
    std::ifstream input(path,std::ios::binary);
    if (!input) throw std::runtime_error("无法读取工作区");
    return parseBundle(toml::parse(input));
}
void exportBundle(const fs::path& path,size_t expected,bool overwrite) {
    if (!expected || expected>MaxWindows) throw std::runtime_error("工作区需要 1 至 32 个窗口");
    auto sessions=localRoot()/L"Sessions";
    if (fs::equivalent(path.parent_path(),sessions) || _wcsicmp(path.extension().c_str(),L".toml"))
        throw std::runtime_error("请在会话目录以外选择 TOML 文件");
    toml::array list;
    for (auto& entry:fs::directory_iterator(sessions)) {
        auto file=entry.path();
        if (file.extension()!=L".toml" || !validId(file.stem().wstring())) continue;
        auto lock=file;
        lock.replace_extension(L".lock");
        HANDLE f=CreateFileW(lock.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,0,nullptr);
        if (f!=INVALID_HANDLE_VALUE) { CloseHandle(f); continue; }
        if (GetLastError()!=ERROR_SHARING_VIOLATION) continue;
        auto snapshot=load(file);
        if (snapshot.recovered) throw std::runtime_error("部分窗口没有可用的最新记录");
        list.push_back(toml::parse(serialize(snapshot)));
    }
    if (list.size()!=expected) throw std::runtime_error("窗口数量已变化，请重试");
    toml::table data{{"workspace_version",1}};
    data.insert("windows",std::move(list));
    (void)parseBundle(data);
    std::ostringstream out;
    out<<data;
    auto text=out.str();
    if (text.size()>MaxBundle) throw std::runtime_error("工作区超过 8 MiB");
    writeAtomic(path,text,overwrite,true);
}
void launchBundle(const fs::path& path,size_t begin,size_t end) {
    auto file=fs::absolute(path).wstring();
    if (file.find(L'"')!=file.npos || begin>end || end>MaxWindows)
        throw std::runtime_error("工作区路径无效");
    for (size_t i=begin;i<end;++i)
        launchWindow(L"--workspace-window "+std::to_wstring(i)+L" \""+file+L"\"");
}

namespace {
constexpr wchar_t appPath[]=LR"(Software\Microsoft\Windows\CurrentVersion\App Paths\my_cmd.exe)";
constexpr wchar_t owner[]=L"HT9.MyCmd.v1";
struct Key {
    HKEY key=nullptr;
    ~Key() { if (key) RegCloseKey(key); }
    std::wstring get(const wchar_t* name) const {
        DWORD bytes=0;
        if (RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,nullptr,&bytes)!=ERROR_SUCCESS ||
            !bytes || bytes>131072) return {};
        std::wstring value(bytes/sizeof(wchar_t)+1,0);
        if (RegGetValueW(key,nullptr,name,RRF_RT_REG_SZ,nullptr,value.data(),&bytes)!=ERROR_SUCCESS) return {};
        value.resize(wcslen(value.c_str()));
        return value;
    }
    void set(const wchar_t* name,const std::wstring& value) {
        if (RegSetValueExW(key,name,0,REG_SZ,reinterpret_cast<const BYTE*>(value.c_str()),
                           DWORD((value.size()+1)*sizeof(wchar_t)))!=ERROR_SUCCESS)
            throw std::runtime_error("无法写入当前用户注册表");
    }
};
struct Verb { std::wstring path,label,arguments; };
std::vector<Verb> entries() {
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
    return verbs;
}
struct Transaction {
    HANDLE handle=CreateTransaction(nullptr,nullptr,0,0,0,0,nullptr);
    ~Transaction() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
}
Integration integrationStatus() {
    bool any=false,complete=true;
    auto exe=appExecutable().wstring();
    auto quoted=L"\""+exe+L"\"";
    for (const auto& v:entries()) {
        Key key;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,v.path.c_str(),0,KEY_READ,&key.key)!=ERROR_SUCCESS ||
            key.get(L"MyCmdOwner")!=owner) { complete=false; continue; }
        any=true;
        if (v.arguments.empty()) { complete&=key.get(nullptr)==exe; continue; }
        Key cmd;
        if (key.get(nullptr)!=v.label || key.get(L"Icon")!=quoted ||
            RegOpenKeyExW(key.key,L"command",0,KEY_READ,&cmd.key)!=ERROR_SUCCESS ||
            cmd.get(nullptr)!=quoted+L" "+v.arguments) complete=false;
    }
    return complete?Integration::installed:any?Integration::partial:Integration::absent;
}
void setIntegration(bool install) {
    // All verbs, including App Paths, change together. Closing an uncommitted
    // transaction rolls it back even if an exception leaves the loop early.
    Transaction tx;
    if (tx.handle==INVALID_HANDLE_VALUE) throw std::runtime_error("无法启动注册表事务");
    auto exe=appExecutable().wstring();
    auto quoted=L"\""+exe+L"\"";
    for (const auto& v:entries()) {
        Key key;
        if (!install) {
            auto rc=RegOpenKeyTransactedW(HKEY_CURRENT_USER,v.path.c_str(),0,KEY_READ,&key.key,tx.handle,nullptr);
            if (rc==ERROR_FILE_NOT_FOUND || rc==ERROR_PATH_NOT_FOUND) continue;
            if (rc!=ERROR_SUCCESS) throw std::runtime_error("无法检查当前用户注册项");
            if (key.get(L"MyCmdOwner")!=owner) continue;
            auto remove=[&](const std::wstring& path) {
                auto result=RegDeleteKeyTransactedW(HKEY_CURRENT_USER,path.c_str(),0,0,tx.handle,nullptr);
                if (result!=ERROR_SUCCESS && result!=ERROR_FILE_NOT_FOUND && result!=ERROR_PATH_NOT_FOUND)
                    throw std::runtime_error("无法移除 My Cmd 注册项，已撤销操作");
            };
            if (!v.arguments.empty()) remove(v.path+L"\\command");
            remove(v.path);
            continue;
        }
        auto create=[&](Key& dest,const std::wstring& path) {
            DWORD disposition=0;
            if (RegCreateKeyTransactedW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,0,KEY_READ|KEY_WRITE,
                nullptr,&dest.key,&disposition,tx.handle,nullptr)!=ERROR_SUCCESS)
                throw std::runtime_error("无法注册 My Cmd");
            return disposition;
        };
        if (create(key,v.path)==REG_OPENED_EXISTING_KEY && key.get(L"MyCmdOwner")!=owner)
            throw std::runtime_error("注册项已由其他程序使用，已撤销操作");
        key.set(L"MyCmdOwner",owner);
        if (v.arguments.empty()) { key.set(nullptr,exe); continue; }
        key.set(nullptr,v.label);
        key.set(L"Icon",quoted);
        Key command;
        create(command,v.path+L"\\command");
        command.set(nullptr,quoted+L" "+v.arguments);
    }
    if (!CommitTransaction(tx.handle)) throw std::runtime_error("无法提交注册表事务");
    SHChangeNotify(SHCNE_ASSOCCHANGED,SHCNF_IDLIST,nullptr,nullptr);
}
