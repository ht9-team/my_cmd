#include "window.hpp"
#include "connect.hpp"
#include "preferences.hpp"
#include "clipboard.hpp"
#include <shellapi.h>
#include "picker.hpp"
#include "workspace_ui.hpp"
#include "resources.hpp"
#include <stdexcept>
#include <utility>

namespace mycmd {
void Window::files(const std::filesystem::path& path,bool prompt,unsigned line) {
    if (finding) showSearch(false);
    if (gallery.open) finishGallery(false);
    if (GetCapture()==hwnd) ReleaseCapture();
    SetFocus(hwnd);
    browser.attach(hwnd,settings);
    if (prompt) browser.pick(hwnd,path);
    else browser.browse(path,{},false,line);
    caption();
    redraw();
}

void Window::browserAction(Browser::Result result) {
    if (result==Browser::Result::unchanged) return;
    try {
        if (result==Browser::Result::pick) browser.pick(hwnd,browser.directory());
        if (result==Browser::Result::terminal || result==Browser::Result::selectedTerminal) {
            auto path=result==Browser::Result::terminal?browser.directory():browser.selectedFolder();
            if (path.empty()) return;
            newTab({},path);
            browser.dismiss();
        }
        if ((result==Browser::Result::terminal || result==Browser::Result::selectedTerminal || result==Browser::Result::exit) &&
            settings.restoreSessions && !workspace.enabled() && startTracking()) saveWindow();
        if (result==Browser::Result::exit) {
            if (GetCapture()==hwnd) ReleaseCapture();
            browser.dismiss();
        }
    } catch (const std::exception& e) {
        MessageBoxW(hwnd,wide(e.what()).c_str(),L"My Cmd · 文件浏览",MB_ICONWARNING);
    }
    caption();
    redraw();
}

void Window::showGallery() {
    if (finding) showSearch(false);
    if (GetCapture()==hwnd) ReleaseCapture();
    SetFocus(hwnd);
    gallery=Gallery{};
    gallery.saved=settings;
    gallery.open=true;
    for (int i=0;i<themeCount;++i)
        if (std::wstring_view(settings.name)==themes[i].name) gallery.index=i;
    gallery.layout(renderer,client);
    redraw();
}

void Window::finishGallery(bool apply) {
    gallery.open=false;
    if (!apply) {
        static_cast<Theme&>(settings)=gallery.saved;
        syncColors();
        return;
    }
    previewTheme(gallery.index);
    try {
        saveTheme(appDirectory()/L"settings.toml",settings);
        notice(std::wstring(L"配色方案    ")+settings.name);
    } catch (const std::exception&) {
        notice(L"仅本次生效，未能写入 settings.toml");
    }
}

void Window::galleryKey(unsigned vk,bool shift) {
    switch (vk) {
    case VK_HOME: previewTheme(0); break;
    case VK_END: previewTheme(themeCount-1); break;
    case VK_LEFT: previewTheme(gallery.index-1); break;
    case VK_RIGHT: previewTheme(gallery.index+1); break;
    case VK_TAB: previewTheme((gallery.index+(shift?themeCount-1:1))%themeCount); break;
    case VK_UP: previewTheme(gallery.index-gallery.columns); break;
    case VK_DOWN: previewTheme(gallery.index+gallery.columns); break;
    case VK_PRIOR: previewTheme(gallery.index-gallery.columns*gallery.rows); break;
    case VK_NEXT: previewTheme(gallery.index+gallery.columns*gallery.rows); break;
    case VK_SPACE: gallery.preview=!gallery.preview; previewTheme(gallery.index); break;
    case VK_RETURN: finishGallery(true); break;
    case VK_ESCAPE: finishGallery(false); break;
    }
}

void Window::action(unsigned id) {
    if (model.tabs.empty()) return;
    try {
        if (id>=ProfileBase && id-ProfileBase<settings.profiles.size())
            return openRemote(settings.profiles[id-ProfileBase]);
        switch (id) {
        case Ssh: case Sftp:
            if (auto remote=connectDialog(hwnd,settings,settings.profiles,id==Sftp); remote && IsWindow(hwnd))
                openRemote(*remote);
            break;
        case ShowThemes: if (gallery.open) finishGallery(false); else showGallery(); break;
        case SearchBuffer:
            if (browser.open) browserAction(browser.key(hwnd,'F',true,false));
            else showSearch(true);
            break;
        case DismissSearch: showSearch(false); break;
        case FindPrevious: runSearch(-1); break;
        case FindNext: runSearch(1); break;
        case ToggleCase: caseMatch=!caseMatch; runSearch(); break;
        case ToggleFullscreen: toggleFullscreen(); break;
        case TerminalMenu: {
            if (browser.open || gallery.open) break;
            auto anchor=imeAnchor();
            menu(anchor.x,anchor.y+int(renderer.line),Popup::terminal);
            break;
        }
        case ResetBrowserLayout:
            if (browser.open) browserAction(browser.key(hwnd,VK_F9,true,false));
            break;
        case ScrollTop: case ScrollBottom: {
            auto& screen=active().screen;
            active().selection.reset();
            screen.scrollView(id==ScrollTop?screen.historySize():-screen.offset());
            feedback.clear();
            redraw();
            break;
        }
        case ClearHistory:
            if (active().screen.alternate()) break;
            active().screen.clearHistory();
            active().selection.reset();
            if (finding) runSearch();
            notice(L"滚动历史已清除");
            break;
        case CopyHistory: case SaveHistory: {
            auto info=exportTranscript(hwnd,active().screen,id==SaveHistory);
            if (IsWindow(hwnd) && !info.empty()) notice(std::move(info));
            break;
        }
        case CommandPalette: {
            auto paneId=active().id;
            auto chosen=showCommands(hwnd,settings,commandState());
            if (chosen && IsWindow(hwnd) && !model.tabs.empty() && active().id==paneId) action(chosen);
            break;
        }
        case Preferences: {
            auto initial=settings;
            initial.size=initialSize;
            if (showPreferences(hwnd,initial) && IsWindow(hwnd)) action(ReloadSettings);
            break;
        }
        case OpenSettings: {
            auto path=appDirectory()/L"settings.toml";
            createSettingsIfMissing(path);
            auto line=L"\""+path.wstring()+L"\"";
            if (INT_PTR(ShellExecuteW(hwnd,L"open",L"notepad.exe",line.c_str(),nullptr,SW_SHOWNORMAL))<=32)
                throw std::runtime_error("无法打开设置文件。");
            break;
        }
        case ReloadSettings: {
            auto updated=loadSettings(appDirectory()/L"settings.toml");
            if (updated.history!=settings.history) for (auto& tab:model.tabs) for (auto* pane:tab.panes()) {
                auto offset=pane->screen.offset();
                pane->screen.setHistoryLimit(updated.history);
                if (pane->screen.offset()!=offset) pane->selection.reset();
            }
            settings=std::move(updated);
            if (!settings.restoreSessions) KillTimer(hwnd,4);
            else if (startTracking()) SetTimer(hwnd,4,4000,nullptr);
            initialSize=settings.size;
            configure();
            layout();
            notice(L"设置已重新加载");
            break;
        }
        case Browse:
            if (active().remote) return notice(L"此操作仅适用于本地窗格");
            files(active().cwd());
            break;
        case PickPreview: files(active().cwd(),true); break;
        case BrowseHere: browserAction(Browser::Result::terminal); break;
        case SaveAll: saveAll(); break;
        case WorkspaceList: case SaveWorkspace: case OpenWorkspace: {
            auto message=workspaceAction(hwnd,id,settings);
            if (IsWindow(hwnd) && !message.empty()) notice(message);
            break;
        }
        case FavoriteFolders: {
            auto currentFolder=active().remote?std::filesystem::path{}:active().cwd();
            auto path=chooseFavorite(hwnd,settings,currentFolder);
            if (IsWindow(hwnd) && !path.empty() && !model.tabs.empty()) files(path);
            break;
        }
        case RecentTabs: case ReopenTab: case DuplicateTab: restoreTab(id); break;
        case RenameTab:
            model.rename(hwnd,settings);
            if (IsWindow(hwnd)) { caption(); redraw(); saveWindow(); }
            break;
        case PinTab:
            if (GetCapture()==hwnd) ReleaseCapture();
            notice(model.togglePinned()?L"标签已固定到左侧":L"标签已取消固定");
            layout();
            break;
        case NextInGroup:
            if (auto index=model.nextInGroup()) focus(*index);
            else notice(L"在标签编辑器中给多个标签设置相同组名");
            break;
        case PreviousTab:
            if (auto index=model.previous()) focus(*index);
            else notice(L"没有上次使用的标签");
            break;
        case MoveTabLeft: case MoveTabRight:
            if (GetCapture()==hwnd) ReleaseCapture();
            if (model.moveOne(id==MoveTabRight)) {
                feedback.clear();
                layout();
            }
            else notice(L"已到当前标签组边界");
            break;
        case CloseOthers: case CloseToLeft: case CloseToRight:
            if (GetCapture()==hwnd) ReleaseCapture();
            if (auto count=model.closeGroup(hwnd,id); !count) {
                notice(L"标签或窗格已变化，请重新选择");
            } else if (*count) {
                focus(model.current);
                saveWindow();
                notice(L"已关闭 "+std::to_wstring(*count)+L" 个标签"+settings.keys.label(RecentTabs,L"    最近关闭    "));
            }
            break;
        case ResetDividers:
            if (GetCapture()==hwnd) ReleaseCapture();
            model.resetDividers();
            layout();
            break;
        case ZoomPane: toggleZoom(); break;
        case SwitchPane: switchPane(); break;
        case CopyDirectory: case TabHere: {
            if (active().remote) return notice(L"此操作仅适用于本地窗格");
            auto path=active().cwd();
            if (path.empty()) return notice(L"没有可用的工作目录");
            if (id==TabHere) newTab({},path);
            else notice(clipboard::writeText(hwnd,path.wstring())?L"已复制工作目录":L"无法复制工作目录");
            break;
        }
        case RetryDirectory: {
            auto& pane=active();
            auto path=pane.pendingDirectory;
            if (path.empty() || !std::filesystem::is_directory(path))
                return notice(L"原目录仍不可用");
            auto command=pane.kind==ShellKind::powershell?powerShell(false):
                pane.kind==ShellKind::pwsh?powerShell(true):
                pane.kind==ShellKind::wsl?systemExe(L"wsl.exe"):defaultCmd();
            newTab(command,path);
            pane.pendingDirectory.clear();
            saveWindow();
            break;
        }
        case RestoreAll: {
            if (!startTracking()) return notice(L"无法访问窗口记录");
            int count=workspace.reopen();
            notice(count?L"正在恢复 "+std::to_wstring(count)+L" 个窗口":L"没有待恢复的窗口");
            break;
        }
        case RegisterShell: case UnregisterShell:
            setIntegration(id==RegisterShell);
            notice(id==RegisterShell?L"已注册当前用户的资源管理器菜单和运行命令":L"已取消系统注册");
            break;
        case NewTab: launchLocal(); break;
        case Cmd: launchLocal(defaultCmd()); break;
        case PowerShell: launchLocal(powerShell(false)); break;
        case Pwsh: launchLocal(powerShell(true)); break;
        case Wsl: launchLocal(systemExe(L"wsl.exe")); break;
        case Right: split(false); break;
        case Below: split(true); break;
        case NextPane: {
            auto panes=model.tabs[model.current].panes();
            size_t i=std::find(panes.begin(),panes.end(),&active())-panes.begin();
            focus(model.current,panes[(i+1)%panes.size()]);
            break;
        }
        case ClosePane: closePane(model.current,&active()); break;
        case CloseTab: closeTab(model.current); break;
        case SelectScreen: {
            const auto& screen=active().screen;
            active().selection=Selection{{0,0},{screen.columns()-1,screen.lines()-1}};
            redraw();
            break;
        }
        case CopyPicture: copyImage(); break;
        case PasteImage: paste(true); break;
        case CopyLine: copy(CopyMode::cursorLine); break;
        case PasteLine: paste(false,true); break;
        case Copy:
            if (browser.open) browserAction(browser.key(hwnd,'C',true,false));
            else copy();
            break;
        case Paste: paste(); break;
        }
    } catch (const std::exception& ex) {
        MessageBoxW(hwnd,wide(ex.what()).c_str(),L"My Cmd · 操作失败",MB_ICONERROR);
    }
}

CommandState Window::commandState() {
    CommandState state;
    model.describe(state);
    const auto& pane=active();
    auto& screen=pane.screen;
    state.remote=pane.remote;
    state.selection=pane.selection.has_value();
    state.fullscreen=fullscreen;
    state.previewKey=settings.ctrlOPreview && !pane.remote && !screen.alternate();
    state.retry=!pane.pendingDirectory.empty();
    state.canPasteText=pane.session && IsClipboardFormatAvailable(CF_UNICODETEXT);
    state.canPasteImage=pane.session && !pane.remote && clipboard::hasImage();
    state.history=screen.historySize()>0;
    state.canScrollUp=screen.offset()<screen.historySize();
    state.canScrollDown=screen.offset()>0;
    return state;
}

void Window::menu(int x,int y,Popup kind) {
    auto paneId=active().id;
    auto id=showMenu(hwnd,{x,y},kind,settings,commandState());
    if (id && !model.tabs.empty() && active().id==paneId) action(id);
}

} // namespace mycmd
