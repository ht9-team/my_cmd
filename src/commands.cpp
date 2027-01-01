#include "commands.hpp"
#include <windows.h>

std::vector<Command> commands(const Settings& settings,const CommandState& state) {
    std::vector<Command> out;
    for (const auto& b:bindings)
        out.push_back({b.action,b.title,b.group,settings.keys.label(b.action,L""),wide(b.key)+L" "+b.aliases});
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
