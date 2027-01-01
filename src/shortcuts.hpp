#pragma once
#include "actions.hpp"
#include <string>
#include <array>
#include <optional>
#include <string_view>

struct Binding {
    unsigned action;
    const char* key;
    const wchar_t* title;
    wchar_t letter;
    const wchar_t* group;
    bool alt=false;
    const wchar_t* aliases=L"";
};
inline constexpr Binding bindings[]={
    {CommandPalette,"palette",L"命令面板",L'J',L"设置"},
    {NewTab,"new_tab",L"新建标签页",L'T',L"标签"},
    {ClosePane,"close_pane",L"关闭当前窗格",L'W',L"窗格"},
    {Right,"split_right",L"向右分屏",L'D',L"窗格"},
    {Below,"split_down",L"向下分屏",L'E',L"窗格"},
    {NextPane,"next_pane",L"切换窗格",L'P',L"窗格"},
    {Browse,"browse",L"浏览当前目录",L'B',L"文件"},
    {ShowThemes,"themes",L"配色方案",L'K',L"设置"},
    {SearchBuffer,"search",L"搜索历史",L'F',L"历史"},
    {Ssh,"ssh",L"SSH 连接",L'S',L"连接"},
    {ReloadSettings,"reload",L"重新加载设置",L'R',L"设置"},
    {SelectScreen,"select",L"选择当前屏幕",L'A',L"剪贴板"},
    {Copy,"copy",L"复制文字",L'C',L"剪贴板"},
    {Paste,"paste",L"粘贴文字或图片",L'V',L"剪贴板"},
    {SwitchPane,"switch_pane",L"查找标签和窗格",L'F',L"窗格",true,L"switch tab pane directory"},
    {ZoomPane,"zoom_pane",L"放大当前窗格",L'Z',L"窗格",true,L"zoom restore pane"},
    {RenameTab,"rename_tab",L"重命名、分组与颜色",L'N',L"标签",true,L"重命名标签 rename tab group color"},
    {PinTab,"pin_tab",L"固定到左侧",L'P',L"标签",true,L"pin unpin tab 固定标签"},
    {DuplicateTab,"duplicate_tab",L"复制标签布局",L'D',L"标签",true,L"duplicate tab layout"},
    {ReopenTab,"reopen_tab",L"恢复上次关闭的标签",L'T',L"标签",true,L"reopen tab"},
    {RecentTabs,"recent_tabs",L"最近关闭的标签",L'H',L"标签",true,L"recent closed tabs history"},
    {CopyDirectory,"copy_directory",L"复制工作目录",L'Y',L"文件",true,L"copy directory path"},
    {CopyPicture,"copy_picture",L"复制窗格为图片",L'C',L"剪贴板",true,L"copy image"},
    {PasteImage,"paste_image",L"粘贴图片路径",L'V',L"剪贴板",true,L"paste image"},
    {PasteLine,"paste_line",L"粘贴为单行",L'L',L"剪贴板",true,L"paste line"},
    {CopyHistory,"copy_history",L"复制全部输出",L'A',L"历史",true,L"copy history transcript"},
    {SaveHistory,"save_history",L"导出终端输出",L'E',L"历史",true,L"export history log transcript"},
    {OpenWorkspace,"open_workspace",L"打开工作区",L'O',L"会话",true,L"open workspace"},
    {SaveWorkspace,"save_workspace",L"另存工作区",L'W',L"会话",true,L"save workspace"},
    {SaveAll,"save_all",L"保存全部窗口",L'S',L"会话",true,L"save sessions"},
    {RestoreAll,"restore_all",L"恢复已关闭窗口",L'R',L"会话",true,L"restore windows"}
};
struct Shortcuts {
    std::array<wchar_t,std::size(bindings)> letters{};
    Shortcuts() {
        for (size_t i=0;i<letters.size();++i) letters[i]=bindings[i].letter;
    }
    unsigned action(unsigned vk,bool alt=false) const {
        for (size_t i=0;i<letters.size();++i)
            if (bindings[i].alt==alt && letters[i] && letters[i]==vk) return bindings[i].action;
        return 0;
    }
    std::wstring label(unsigned id,const wchar_t* separator=L"\t") const {
        for (size_t i=0;i<letters.size();++i)
            if (bindings[i].action==id && letters[i]) return std::wstring(separator)+(bindings[i].alt?L"Ctrl+Alt+":L"Ctrl+Shift+")+letters[i];
        return {};
    }
    std::optional<size_t> assign(size_t index,wchar_t letter);
    void validate() const;
};
