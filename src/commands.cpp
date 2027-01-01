#include "commands.hpp"
#include <windows.h>

namespace {
struct Fixed {
    unsigned id;
    wchar_t letter;
    const wchar_t *title,*group,*aliases;
};
constexpr Fixed fixed[]={
    {SwitchPane,L'F',L"查找标签和窗格",L"窗格",L"switch tab pane directory"},
    {ZoomPane,L'Z',L"放大当前窗格",L"窗格",L"zoom restore pane"},
    {RenameTab,L'N',L"重命名标签",L"标签",L"rename tab"},
    {PinTab,L'P',L"固定到左侧",L"标签",L"pin unpin tab 固定标签"},
    {DuplicateTab,L'D',L"复制标签布局",L"标签",L"duplicate tab layout"},
    {ReopenTab,L'T',L"恢复上次关闭的标签",L"标签",L"reopen tab"},
    {RecentTabs,L'H',L"最近关闭的标签",L"标签",L"recent closed tabs history"},
    {CopyDirectory,L'Y',L"复制工作目录",L"文件",L"copy directory path"},
    {CopyPicture,L'C',L"复制窗格为图片",L"剪贴板",L"copy image"},
    {PasteImage,L'V',L"粘贴图片路径",L"剪贴板",L"paste image"},
    {PasteLine,L'L',L"粘贴为单行",L"剪贴板",L"paste line"},
    {CopyHistory,L'A',L"复制全部输出",L"历史",L"copy history transcript"},
    {SaveHistory,L'E',L"导出终端输出",L"历史",L"export history log transcript"},
    {OpenWorkspace,L'O',L"打开工作区",L"会话",L"open workspace"},
    {SaveWorkspace,L'W',L"另存工作区",L"会话",L"save workspace"},
    {SaveAll,L'S',L"保存全部窗口",L"会话",L"save sessions"},
    {RestoreAll,L'R',L"恢复已关闭窗口",L"会话",L"restore windows"}
};
const wchar_t* groupOf(unsigned action) {
    switch (action) {
    case NewTab: return L"标签";
    case ClosePane: case Right: case Below: case NextPane: return L"窗格";
    case Browse: return L"文件";
    case SearchBuffer: return L"历史";
    case Ssh: return L"连接";
    case SelectScreen: case Copy: case Paste: return L"剪贴板";
    default: return L"设置";
    }
}
}
unsigned fixedShortcut(unsigned vk) {
    for (const auto& item:fixed) if (item.letter==vk) return item.id;
    return 0;
}
std::vector<Command> commands(const Settings& settings,const CommandState& state) {
    std::vector<Command> out;
    for (const auto& b:bindings)
        out.push_back({b.action,b.title,groupOf(b.action),settings.keys.label(b.action,L""),wide(b.key)});
    for (const auto& item:fixed)
        out.push_back({item.id,item.title,item.group,std::wstring(L"Ctrl+Alt+")+item.letter,item.aliases});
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
        case PasteImage: case CopyDirectory: c.enabled=!state.remote; break;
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
