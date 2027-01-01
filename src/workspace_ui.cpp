#include "workspace_ui.hpp"
#include "locations.hpp"
#include "workspace.hpp"
#include "picker.hpp"
#include <commdlg.h>
#include <stdexcept>

namespace fs=std::filesystem;
Totals saveOpenWindows() {
    Totals totals;
    EnumWindows([](HWND window,LPARAM data)->BOOL {
        wchar_t name[80]{};
        if (GetClassNameW(window,name,80) && std::wstring_view(name)==ClassName) {
            auto& results=*reinterpret_cast<Totals*>(data);
            DWORD_PTR value=0;
            if (SendMessageTimeoutW(window,SaveWindowMessage,0,0,SMTO_ABORTIFHUNG,2000,&value) && value)
                ++results.saved;
            else ++results.failed;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&totals));
    return totals;
}
void captureBundle(const std::filesystem::path& path,bool overwrite) {
    auto totals=saveOpenWindows();
    if (totals.failed) throw std::runtime_error("部分窗口未保存，请重试");
    exportBundle(std::filesystem::absolute(path),totals.saved,overwrite);
}
std::filesystem::path fileArgument(std::wstring name) {
    if (name.size()>=2 && name.front()==L'"' && name.back()==L'"') name=name.substr(1,name.size()-2);
    if (name.empty() || name.find(L'"')!=name.npos) throw std::runtime_error("请选择工作区文件");
    return std::filesystem::absolute(name);
}
bool anotherWindow(HWND current) {
    HWND other=nullptr;
    while ((other=FindWindowExW(nullptr,other,ClassName,nullptr))!=nullptr)
        if (other!=current) return true;
    return false;
}

namespace {
fs::path selectFile(HWND owner,bool save) {
    auto folder=workspaceFolder();
    std::wstring name(32768,0);
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=owner;
    dialog.lpstrFile=name.data();
    dialog.nMaxFile=DWORD(name.size());
    dialog.lpstrFilter=L"My Cmd 工作区 (*.toml)\0*.toml\0";
    dialog.lpstrDefExt=L"toml";
    dialog.lpstrInitialDir=folder.c_str();
    dialog.lpstrTitle=save?L"将全部窗口另存为工作区":L"在新窗口中打开工作区";
    dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
        (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog)) return name.c_str();
    if (CommDlgExtendedError()) throw std::runtime_error("无法打开工作区文件选择器");
    return {};
}
std::wstring label(const fs::path& path) {
    return path.has_filename()?path.filename().wstring():path.wstring();
}
fs::path pickWorkspace(HWND owner,const Settings& settings) {
    auto paths=namedWorkspaces(settings.defaultWorkspace);
    auto chosen=showPicker(owner,settings,L"工作区列表",L"按工作区名称或路径查找，在新窗口中打开",
        [&](std::wstring_view query,bool) {
            PickerRows rows;
            for (size_t i=0;i<paths.size() && rows.size()<200;++i) {
                const auto& path=paths[i];
                auto group=i==0 && !settings.defaultWorkspace.empty()?L"默认":L"工作区";
                if (matchesTerms(std::wstring(group)+L" "+path.native(),query))
                    rows.push_back({unsigned(i+1),path.stem().wstring(),group,path.parent_path().wstring()});
            }
            if (query.empty() || matchesTerms(L"浏览 其他工作区文件 browse",query))
                rows.push_back({unsigned(paths.size()+1),L"浏览其他工作区文件…",L"打开",L""});
            return rows;
        },{},nullptr,L"打开");
    if (!chosen || !IsWindow(owner)) return {};
    if (chosen>paths.size()) return selectFile(owner,false);
    return paths[chosen-1];
}
}
std::wstring workspaceAction(HWND owner,unsigned action,const Settings& settings) {
    auto path=action==WorkspaceList?pickWorkspace(owner,settings):selectFile(owner,action==SaveWorkspace);
    if (path.empty() || !IsWindow(owner)) return {};
    if (action==SaveWorkspace) {
        captureBundle(path,true);
        return L"已将全部窗口保存到 "+path.filename().wstring();
    }
    auto windows=readBundle(path);
    launchBundle(path,0,windows.size());
    return L"正在打开 "+path.stem().wstring()+L"    "+std::to_wstring(windows.size())+L" 个窗口";
}

fs::path chooseFavorite(HWND owner,const Theme& theme,const fs::path& raw) {
    auto current=normalizedLocation(raw);
    auto paths=favoriteFolders();
    bool canAdd=!current.empty() && !containsLocation(paths,current);
    constexpr unsigned add=1001,remove=1002;
    auto filter=[&](std::wstring_view query,bool editing) {
        PickerRows rows;
        for (size_t i=0;i<paths.size();++i) {
            const auto& path=paths[i];
            if (matchesTerms(path.native(),query))
                rows.push_back({unsigned(i+1),label(path),editing?L"移除":L"收藏",path.parent_path().wstring()});
        }
        if (!editing && canAdd && matchesTerms(L"收藏当前目录 "+current.wstring(),query))
            rows.push_back({add,L"收藏当前目录",L"添加",label(current)});
        if (!editing && !paths.empty() && matchesTerms(L"移除收藏 remove",query))
            rows.push_back({remove,L"移除收藏…",L"管理",L"保留原目录和文件"});
        return rows;
    };
    auto chosen=showPicker(owner,theme,L"收藏目录",L"按名称或完整路径筛选收藏目录",filter,{},nullptr,L"选择");
    if (!chosen || !IsWindow(owner)) return {};
    if (chosen==add) {
        setFavorite(current,true);
        return current;
    }
    if (chosen==remove) {
        auto i=showPicker(owner,theme,L"移除收藏",L"仅移除收藏记录，保留原目录和文件",
            [&](std::wstring_view query,bool){return filter(query,true);},{},nullptr,L"移除");
        if (i && i<=paths.size() && IsWindow(owner)) setFavorite(paths[i-1],false);
        return {};
    }
    return paths.at(chosen-1);
}
