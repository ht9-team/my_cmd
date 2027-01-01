#include "native_menu.hpp"
#include "menus.hpp"
#include "workspace.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

HMENU createMenu(Popup kind,const Settings& settings,const CommandState& state) {
    auto catalog=commands(settings,state);
    auto add=[&](const NativeMenu& menu,std::initializer_list<unsigned> ids) {
        for (auto id:ids) {
            if (!id) { menu.separator(); continue; }
            auto it=std::find_if(catalog.begin(),catalog.end(),[&](auto& entry){return entry.id==id;});
            if (it!=catalog.end()) menu.add(id,it->keys.empty()?it->title:it->title+L"\t"+it->keys,it->enabled);
        }
    };
    auto launch=[&](NativeMenu& menu) {
        add(menu,{NewTab,TabHere,0,Cmd,PowerShell,Pwsh,Wsl,0,Ssh,Sftp});
        if (!settings.profiles.empty()) menu.separator();
        for (size_t i=0;i<settings.profiles.size();++i)
            menu.add(ProfileBase+unsigned(i),settings.profiles[i].label());
    };
    auto tabs=[&](NativeMenu& menu) {
        add(menu,{SwitchPane,PreviousTab,NextInGroup,RenameTab,PinTab,DuplicateTab});
        NativeMenu arrange;
        add(arrange,{MoveTabLeft,MoveTabRight,0,CloseToLeft,CloseToRight,CloseOthers});
        menu.submenu(L"整理标签",arrange);
        add(menu,{0,Right,Below,NextPane,ZoomPane,ResetDividers,0,TabHere,CopyDirectory,0,ReopenTab,RecentTabs,0,ClosePane});
        menu.add(CloseTab,L"关闭整个标签");
    };
    NativeMenu root;
    if (kind==Popup::tab) tabs(root);
    else if (kind==Popup::launch) launch(root);
    else if (kind==Popup::terminal) {
        add(root,{state.selection?Copy:CopyLine,CopyPicture,SelectScreen,0,Paste,PasteLine,PasteImage,0,SearchBuffer});
        NativeMenu history,panes;
        add(history,{ScrollTop,ScrollBottom,0,CopyHistory,SaveHistory,0,ClearHistory});
        root.submenu(L"输出与历史",history);
        add(panes,{Right,Below,NextPane,ZoomPane,ResetDividers});
        root.submenu(L"分屏与布局",panes);
        add(root,{0,TabHere,CopyDirectory,Browse,0,CommandPalette});
    }
    else {
        NativeMenu start,tab,edit,system;
        add(root,{CommandPalette,SwitchPane,0});
        launch(start);
        root.submenu(L"新建终端与连接",start);
        tabs(tab);
        root.submenu(L"标签与窗格",tab);
        add(edit,{SelectScreen,Copy,CopyLine,CopyPicture,0,Paste,PasteLine,PasteImage,0,CopyHistory,SaveHistory});
        add(edit,{0,ScrollTop,ScrollBottom,ClearHistory});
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
