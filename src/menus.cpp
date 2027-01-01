#include "menus.hpp"
#include "workspace.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace {
struct Menu {
    HMENU handle=CreatePopupMenu();
    Menu() { if (!handle) throw std::runtime_error("无法创建菜单"); }
    ~Menu() { if (handle) DestroyMenu(handle); }
    Menu(const Menu&)=delete;
    Menu& operator=(const Menu&)=delete;
    void separator() const { AppendMenuW(handle,MF_SEPARATOR,0,nullptr); }
    void add(unsigned id,const std::wstring& title,bool enabled=true) const {
        AppendMenuW(handle,MF_STRING|(enabled?MF_ENABLED:MF_GRAYED),id,title.c_str());
    }
    void submenu(const wchar_t* title,Menu& child) const {
        if (!AppendMenuW(handle,MF_POPUP,reinterpret_cast<UINT_PTR>(child.handle),title))
            throw std::runtime_error("无法创建子菜单");
        child.handle=nullptr;
    }
};
}
HMENU createMenu(Popup kind,const Settings& settings,const CommandState& state) {
    auto catalog=commands(settings,state);
    auto add=[&](const Menu& menu,std::initializer_list<unsigned> ids) {
        for (auto id:ids) {
            if (!id) { menu.separator(); continue; }
            auto it=std::find_if(catalog.begin(),catalog.end(),[&](auto& entry){return entry.id==id;});
            if (it!=catalog.end()) menu.add(id,it->keys.empty()?it->title:it->title+L"\t"+it->keys,it->enabled);
        }
    };
    auto launch=[&](Menu& menu) {
        add(menu,{NewTab,TabHere,0,Cmd,PowerShell,Pwsh,Wsl,0,Ssh,Sftp});
        if (!settings.profiles.empty()) menu.separator();
        for (size_t i=0;i<settings.profiles.size();++i)
            menu.add(ProfileBase+unsigned(i),settings.profiles[i].label());
    };
    auto tabs=[&](Menu& menu) {
        add(menu,{SwitchPane,RenameTab,PinTab,DuplicateTab,0,Right,Below,NextPane,ZoomPane,0,
                  TabHere,CopyDirectory,0,ReopenTab,RecentTabs,0,ClosePane});
        menu.add(CloseTab,L"关闭整个标签");
    };
    Menu root;
    if (kind==Popup::tab) tabs(root);
    else if (kind==Popup::launch) launch(root);
    else {
        Menu start,tab,edit,system;
        add(root,{CommandPalette,SwitchPane,0});
        launch(start);
        root.submenu(L"新建终端与连接",start);
        tabs(tab);
        root.submenu(L"标签与窗格",tab);
        add(edit,{SelectScreen,Copy,CopyLine,CopyPicture,0,Paste,PasteLine,PasteImage,0,CopyHistory,SaveHistory});
        edit.separator();
        edit.add(ClearHistory,L"清除滚动历史");
        root.submenu(L"编辑与历史",edit);
        add(root,{Browse,FavoriteFolders,PickPreview,SearchBuffer,0,ShowThemes,ToggleFullscreen,0,Preferences,OpenSettings,ReloadSettings});
        add(system,{WorkspaceList,SaveWorkspace,OpenWorkspace,0,SaveAll,RestoreAll,RetryDirectory});
        system.separator();
        auto status=integrationStatus();
        system.add(RegisterShell,status==Integration::partial?L"修复系统注册":L"注册右键菜单和运行命令");
        system.add(UnregisterShell,L"取消系统注册",status!=Integration::absent);
        root.submenu(L"会话与系统集成",system);
    }
    return std::exchange(root.handle,nullptr);
}
unsigned showMenu(HWND owner,POINT client,Popup kind,const Settings& settings,const CommandState& state) {
    auto popup=createMenu(kind,settings,state);
    ClientToScreen(owner,&client);
    auto id=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,client.x,client.y,0,owner,nullptr);
    DestroyMenu(popup);
    return id;
}
