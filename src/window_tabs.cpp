#include "window.hpp"
#include "picker.hpp"
#include "workspace_ui.hpp"
#include <stdexcept>
#include <utility>

namespace mycmd {
void Window::focus(size_t index,Pane* p) {
    if (GetCapture()==hwnd) ReleaseCapture();
    selecting=mouseDown=false;
    high=0;
    model.focus(index,p);
    if (feedbackPane && active().id!=feedbackPane) feedback.clear();
    layout();
}

bool Window::startTracking() try {
    if (workspace.enabled()) return true;
    Snapshot unused;
    if (!workspace.begin(false,{},unused)) return false;
    if (settings.restoreSessions) SetTimer(hwnd,4,4000,nullptr);
    return true;
} catch (...) { return false; }

bool Window::saveWindow(bool manual) try {
    if (!manual && !settings.restoreSessions) return false;
    if (endingSession || !workspace.enabled() || model.tabs.empty()) return false;
    Snapshot saved;
    saved.current=int(model.current);
    WINDOWPLACEMENT state{sizeof(state)};
    if (fullscreen) state=placement;
    else GetWindowPlacement(hwnd,&state);
    saved.normal=state.rcNormalPosition;
    saved.maximized=state.showCmd==SW_SHOWMAXIMIZED;
    for (auto& tab:model.tabs) saved.tabs.push_back(snapshotTab(tab));
    workspace.save(saved);
    if (!saveError.empty()) { saveError.clear(); notice(L"会话已重新保存"); }
    return true;
} catch (const std::exception& e) {
    saveError=L"会话未保存 · "+wide(e.what());
    redraw();
    return false;
}

void Window::saveAll() {
    auto totals=saveOpenWindows();
    notice(L"已保存 "+std::to_wstring(totals.saved)+L" 个窗口"+(totals.failed?L"  ·  有窗口未保存":L""));
}

void Window::restoreWindow(const Snapshot& state,int& show) {
    auto rc=state.normal;
    if (MonitorFromRect(&rc,MONITOR_DEFAULTTONULL)) {
        WINDOWPLACEMENT location{sizeof(location)};
        GetWindowPlacement(hwnd,&location);
        location.rcNormalPosition=rc;
        location.showCmd=SW_HIDE;
        SetWindowPlacement(hwnd,&location);
    }
    if (state.maximized) show=SW_SHOWMAXIMIZED;
    bool fallback=false;
    for (auto& saved:state.tabs) model.tabs.push_back(launcher(content).restore(saved,fallback));
    focus(size_t(state.current));
    notice(state.recovered?L"已从备份恢复窗口":fallback?L"已恢复布局，部分目录或程序已回退至本地终端":L"已恢复窗口和工作目录");
}

PaneLauncher Window::launcher(Rect area) {
    return {hwnd,counter,settings,cols(area),rows(area)};
}

void Window::newTab(const std::wstring& command,const std::filesystem::path& start) {
    if (model.tabs.size()>=MaxTabs || model.paneCount()>=MaxPanes)
        throw std::runtime_error("此窗口的标签或窗格数已达上限，请新建窗口");
    auto tree=launcher(content).create(command,start);
    auto pane=tree->pane.get();
    model.tabs.push_back({std::move(tree),pane,{}});
    focus(model.tabs.size()-1);
}

void Window::launchLocal(const std::wstring& command) {
    std::filesystem::path start;
    if (settings.inheritDirectory && !active().remote) start=active().cwd();
    newTab(command,start);
}

void Window::openRemote(const Remote& remote) {
    newTab(remote.command());
    active().label=remote.label();
    active().remote=true;
    caption();
}

void Window::split(bool stacked) {
    auto slot=locate(model.tabs[model.current].root,&active());
    Rect area=(*slot)->bounds;
    if (model.paneCount()>=MaxPanes || model.tabs[model.current].panes().size()>=MaxPerTab || (stacked ? rows(area)<8 : cols(area)<28)) {
        MessageBeep(MB_ICONINFORMATION);
        return;
    }
    if (stacked) area.h=(area.h-2)/2;
    else area.w=(area.w-2)/2;
    auto child=launcher(area).create({},active().cwd());
    auto pane=child->pane.get();
    *slot=std::make_unique<Node>(std::move(*slot),std::move(child),stacked);
    model.tabs[model.current].options.zoomed=false;
    focus(model.current,pane);
}

void Window::switchPane() {
    auto paneId=choosePane(hwnd,settings,model.tabs,active());
    if (!IsWindow(hwnd) || !paneId) return;
    for (size_t i=0;i<model.tabs.size();++i)
        if (auto pane=model.tabs[i].root->findPane(paneId)) return focus(i,pane);
    notice(L"该窗格已关闭");
}

void Window::toggleZoom() {
    auto& tab=model.tabs[model.current];
    if (tab.root->pane) return notice(L"当前标签只有一个窗格");
    if (GetCapture()==hwnd) ReleaseCapture();
    tab.options.zoomed=!tab.options.zoomed;
    layout();
}

void Window::restoreTab(unsigned actionId) {
    bool duplicate=actionId==DuplicateTab;
    auto key=model.closed.latest();
    if (!duplicate && !key) return notice(L"没有可恢复的标签");
    if (actionId==RecentTabs) {
        key=model.closed.choose(hwnd,settings);
        if (!key || !IsWindow(hwnd) || model.tabs.empty()) return;
    }
    auto entry=model.closed.find(key);
    if (!duplicate && !entry) return notice(L"该记录已恢复或过期");
    auto saved=duplicate?snapshotTab(model.tabs[model.current]):*entry;
    if (model.tabs.size()>=MaxTabs || model.paneCount()+(saved.nodes.size()+1)/2>MaxPanes)
        return notice(L"标签或分屏数量已达上限");
    if (duplicate) {
        saved.options.pinned=false;
        if (!saved.options.name.empty() && saved.options.name.size()+5<=MaxTabName)
            saved.options.name+=L" · 副本";
    }
    bool fallback=false;
    auto restored=launcher(content).restore(saved,fallback);
    auto index=saved.options.pinned?model.pinnedCount():model.tabs.size();
    model.tabs.insert(model.tabs.begin()+index,std::move(restored));
    if (!duplicate) model.closed.forget(key);
    focus(index);
    notice(fallback?L"部分目录或程序已回退至本地终端":duplicate?L"已在新会话中复制标签布局":L"已重新打开标签");
}

void Window::closeTab(size_t index) {
    dragging=nullptr;
    movingTab.reset();
    model.remove(index,!endingSession);
    if (model.tabs.empty()) { if (!endingSession) workspace.discard(); DestroyWindow(hwnd); return; }
    focus(model.current);
}

void Window::closePane(size_t index,Pane* p) {
    auto& tab=model.tabs[index];
    if (tab.root->pane) return closeTab(index);
    bool change=tab.focus==p;
    dragging=nullptr;
    removeLeaf(tab.root,p);
    if (tab.root->pane) tab.options.zoomed=false;
    if (change) tab.focus=tab.panes().front();
    focus(model.current);
}

void Window::output(UINT_PTR id) {
    for (size_t i=0;i<model.tabs.size();++i) {
        if (auto pane=model.tabs[i].root->findPane(id);pane && pane->session) {
            auto data=pane->session->read();
            auto& screen=pane->screen;
            auto old=screen.title;
            pane->session->send(screen.feed(data.bytes));
            if (data.exitCode && endingSession) {
                // If shutdown is canceled the exited pane can still be closed with Enter.
                pane->session.reset();
                return;
            }
            if (data.exitCode) {
                if (*data.exitCode==0) return closePane(i,pane);
                pane->session.reset();
                screen.feed("\r\n\x1b[0m[Process exited: "+std::to_string(*data.exitCode)+
                            ". Press Enter to close.]\r\n");
            }
            if (i!=model.current && !model.tabs[i].unread && !data.bytes.empty()) {
                model.tabs[i].unread=true;
                redraw();
            }
            if (finding && pane==&active()) {
                searchOutdated=true;
                if (!searchScheduled) searchScheduled=SetTimer(hwnd,2,180,nullptr)!=0;
            }
            if (screen.title!=old && model.tabs[i].focus==pane) { caption(); redraw(); }
            if (composing && pane==&active()) positionIme();
            if (i==model.current && !browser.open && (!model.tabs[i].options.zoomed || pane==&active())) redraw();
            return;
        }
    }
}

} // namespace mycmd
