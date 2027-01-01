#include "commands.hpp"
#include <windows.h>
#include <utility>

std::vector<Command> commands(const Settings& settings,const CommandState& state) {
    std::vector<Command> out;
    for (const auto& b:bindings)
        out.push_back({b.action,b.title,b.group,settings.keys.label(b.action,L""),wide(b.key)+L" "+b.aliases});
    out.push_back({NextInGroup,L"切换到同组下一标签",L"标签",L"Ctrl+Shift+F6",L"next group tab",state.sameGroup});
    out.push_back({PreviousTab,L"切回上次使用的标签",L"标签",L"Ctrl+F6",L"previous tab last used",state.previous});
    out.push_back({MoveTabLeft,L"标签左移",L"标签",L"Ctrl+Shift+PageUp",L"move tab left",state.moveLeft});
    out.push_back({MoveTabRight,L"标签右移",L"标签",L"Ctrl+Shift+PageDown",L"move tab right",state.moveRight});
    auto group=[&](unsigned id,const wchar_t* title,const wchar_t* alias,unsigned count) {
        auto text=std::wstring(title);
        if (count) text+=L" ("+std::to_wstring(count)+L")…";
        out.push_back({id,std::move(text),L"标签",L"",alias,count>0});
    };
    group(CloseToLeft,L"关闭左侧标签",L"close tabs left",state.leftCount);
    group(CloseToRight,L"关闭右侧标签",L"close tabs right",state.rightCount);
    group(CloseOthers,L"关闭其他标签",L"close other tabs",state.leftCount+state.rightCount);
    out.push_back({ResetDividers,L"重置全部分隔线",L"窗格",L"",L"reset split layout dividers",state.split});
    out.push_back({TerminalMenu,L"终端右键菜单",L"窗格",L"Shift+F10",L"terminal context menu"});
    out.push_back({ScrollTop,L"跳到历史开头",L"历史",L"Ctrl+Shift+Home",L"scroll top",state.canScrollUp});
    out.push_back({ScrollBottom,L"回到最新输出",L"历史",L"Ctrl+Shift+End",L"scroll bottom",state.canScrollDown});
    out.push_back({ClearHistory,L"清除滚动历史",L"历史",L"",L"clear history",state.history});
    out.push_back({FavoriteFolders,L"收藏目录",L"文件",L"",L"favorite folders bookmarks"});
    out.push_back({WorkspaceList,L"工作区列表",L"会话",L"",L"workspace list switch projects"});
    out.push_back({TabHere,L"在当前目录新建标签",L"标签",L"",L"tab here directory",!state.remote});
    out.push_back({Preferences,L"图形设置",L"设置",L"Ctrl+,",L"preferences settings"});
    out.push_back({OpenSettings,L"编辑 settings.toml",L"设置",L"Ctrl+Shift+,",L"config"});
    out.push_back({ToggleFullscreen,state.fullscreen?L"退出全屏":L"全屏",L"视图",L"F11",L"fullscreen"});
    out.push_back({PickPreview,L"打开文件预览",L"文件",state.previewKey?L"Ctrl+O":L"",L"preview file"});
    out.push_back({CopyLine,L"复制光标所在行",L"剪贴板",L"",L"copy current line"});
    out.push_back({Cmd,L"命令提示符",L"终端",L"",L"cmd"});
    out.push_back({PowerShell,L"Windows PowerShell",L"终端",L"",L"powershell"});
    out.push_back({Pwsh,L"PowerShell 7",L"终端",L"",L"pwsh"});
    out.push_back({Wsl,L"WSL",L"终端",L"",L"linux 子系统"});
    out.push_back({Sftp,L"SFTP 连接",L"连接",L"",L"sftp"});
    if (state.retry) out.push_back({RetryDirectory,L"在新标签重试原目录",L"文件",L"",L"retry directory"});
    for (auto& c:out) switch (c.id) {
        case PinTab: if (state.pinned) c.title=L"取消固定标签"; break;
        case ZoomPane:
            if (state.zoomed) c.title=L"还原分屏";
            c.enabled=state.split;
            break;
        case CopyDirectory: case Browse: c.enabled=!state.remote; break;
        case PasteImage: c.enabled=state.canPasteImage && !state.remote; break;
        case PasteLine: c.enabled=state.canPasteText; break;
        case Paste: c.enabled=state.canPasteText || (state.canPasteImage && !state.remote); break;
        case Copy: if (state.selection) c.title=L"复制选中文字"; break;
        case CopyPicture: if (state.selection) c.title=L"复制选区为图片"; break;
        case RecentTabs: case ReopenTab: c.enabled=state.closed; break;
        default: break;
    }
    return out;
}
// AND across words, with literal ordinal comparisons inside each word.
// Document search deliberately stays a separate, exact substring search.
bool matchesTerms(std::wstring_view text,std::wstring_view query) {
    constexpr std::wstring_view spaces=L" \t\r\n\u3000";
    for (auto pos=query.find_first_not_of(spaces);pos!=query.npos;) {
        auto end=query.find_first_of(spaces,pos);
        auto word=query.substr(pos,end-pos);
        if (text.empty() || FindStringOrdinal(FIND_FROMSTART,text.data(),int(text.size()),
                                               word.data(),int(word.size()),TRUE)<0) return false;
        if (end==query.npos) break;
        pos=query.find_first_not_of(spaces,end);
    }
    return true;
}
