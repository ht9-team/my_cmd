#include "actions.hpp"
#include "connect.hpp"
#include "preferences.hpp"
#include "chrome.hpp"
#include "gallery.hpp"
#include "browser.hpp"
#include "clipboard.hpp"
#include "dialogs.h"
#include <shellapi.h>
#include "terminal_edit.hpp"
#include <algorithm>
#include "tab_manager.hpp"
#include "launcher.hpp"
#include "picker.hpp"
#include "menus.hpp"
#include <objbase.h>
#include "keys.hpp"
#include "renderer.hpp"
#include "session.hpp"
#include "workspace.hpp"
#include "workspace_ui.hpp"
#include "tools.hpp"
#include "resources.hpp"
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {
bool pressed(int key) { return (GetKeyState(key)&0x8000)!=0; }

class Window {
    Settings settings;
    Renderer renderer;
    HWND hwnd = nullptr;
    TabManager model;
    UINT_PTR counter=0;
    Rect client, content;
    Chrome chrome;
    Gallery gallery;
    Browser browser;
    Workspace workspace;
    bool endingSession=false;
    std::wstring saveError;
    Node* dragging=nullptr;
    bool resizeWaiting=false;
    std::optional<size_t> movingTab;
    HWND searchEdit=nullptr;
    HFONT editFont=nullptr;
    HBRUSH editBrush=nullptr;
    bool finding=false,caseMatch=false,fullscreen=false,elevated=false;
    WINDOWPLACEMENT placement{sizeof(placement)};
    std::vector<Match> hits;
    int hitIndex=-1;
    bool searchOutdated=true,searchScheduled=false;
    std::wstring lastQuery;
    std::wstring feedback;
    UINT_PTR feedbackPane=0;
    unsigned clickCount=0;
    DWORD lastClick=0;
    Point lastPoint;
    void notice(std::wstring text) {
        feedbackPane=model.tabs.empty()?0:active().id;
        feedback=std::move(text);
        SetTimer(hwnd,1,1900,nullptr);
        redraw();
    }
    int initialSize;
    wchar_t high=0;
    UINT_PTR inputPane=0;
    bool hasFocus=false,composing=false,blinkTimer=false,blinkOff=false;
    bool selecting=false, mouseDown=false;
    int tabWheel=0,zoomWheel=0,galleryWheel=0,browserWheel=0;
    Pane& active() { return *model.tabs[model.current].focus; }
    int cols(Rect r) const { return std::max(2,int((r.w-2*renderer.gutter)/renderer.cell)); }
    int rows(Rect r) const { return std::max(1,int((r.h-2*renderer.gutter)/renderer.line)); }
    void syncInput() {
        auto next=hasFocus && !model.tabs.empty() && !browser.open && !gallery.open && !finding &&
            !IsIconic(hwnd)?active().id:UINT_PTR{};
        if (next!=inputPane) {
            if (inputPane) for (auto& tab:model.tabs) {
                if (auto p=tab.root->findPane(inputPane)) {
                    if (p->session && p->screen.focusEvents) p->session->send("\x1b[O");
                    break;
                }
            }
            inputPane=next;
            high=0;
            blinkOff=false;
            if (next && active().session && active().screen.focusEvents) active().session->send("\x1b[I");
        }
        bool blink=false;
        if (next && !composing) {
            const auto& screen=active().screen;
            blink=screen.cursorVisible && !screen.offset() &&
                screen.cursorBlink.value_or(screen.cursorStyle?(screen.cursorStyle%2!=0):settings.cursorBlink);
        }
        if (blink && !blinkTimer) {
            auto interval=GetCaretBlinkTime();
            if (interval && interval!=INFINITE) blinkTimer=SetTimer(hwnd,5,interval,nullptr)!=0;
        } else if (!blink && blinkTimer) {
            KillTimer(hwnd,5);
            blinkTimer=blinkOff=false;
        }
    }
    void redraw() { syncInput(); InvalidateRect(hwnd,nullptr,FALSE); }
    POINT imeAnchor() {
        auto& p=active();
        auto [x,y]=p.screen.cursor();
        return {std::lround(p.box.x+renderer.gutter+x*renderer.cell),
                std::lround(p.box.y+renderer.gutter+y*renderer.line)};
    }
    void positionIme(bool fontChanged=false) {
        if (model.tabs.empty() || browser.open || gallery.open || finding) return;
        HIMC ctx=ImmGetContext(hwnd);
        if (!ctx) return;
        if (fontChanged) {
            LOGFONTW font{};
            font.lfHeight=-std::lround(settings.size*renderer.scale);
            font.lfCharSet=DEFAULT_CHARSET;
            wcsncpy_s(font.lfFaceName,settings.font.c_str(),_TRUNCATE);
            ImmSetCompositionFontW(ctx,&font);
        }
        COMPOSITIONFORM form{};
        form.dwStyle=CFS_POINT;
        form.ptCurrentPos=imeAnchor();
        ImmSetCompositionWindow(ctx,&form);
        CANDIDATEFORM cand{};
        cand.dwStyle=CFS_EXCLUDE;
        cand.ptCurrentPos=form.ptCurrentPos;
        auto [x,y]=form.ptCurrentPos;
        cand.rcArea={x,y,x+LONG(std::ceil(renderer.cell)),y+LONG(renderer.line)};
        ImmSetCandidateWindow(ctx,&cand);
        ImmReleaseContext(hwnd,ctx);
    }
    void caption() {
        if (model.tabs.empty()) return;
        std::wstring s=(browser.open?browser.title():active().title())+L"  —  My Cmd";
        auto& options=model.tabs[model.current].options;
        if (!browser.open && !options.name.empty()) s=options.name+L"  ·  "+s;
        if (model.tabs.size()>1) s+=L"  ["+std::to_wstring(model.current+1)+L"/"+std::to_wstring(model.tabs.size())+L"]";
        auto count=model.tabs[model.current].panes().size();
        if (count>1) s+=L"  ("+std::to_wstring(count)+L")";
        if (options.zoomed && !browser.open) s+=L"  ·  窗格已放大";
        SetWindowTextW(hwnd,s.c_str());
    }
    void runSearch(int direction=0) {
        if (!finding || model.tabs.empty()) return;
        auto& p=active();
        auto& screen=p.screen;
        std::wstring query(GetWindowTextLengthW(searchEdit)+1,L'\0');
        query.resize(GetWindowTextW(searchEdit,query.data(),int(query.size())));
        KillTimer(hwnd,2);
        searchScheduled=false;
        bool fresh=hitIndex<0 || query!=lastQuery;
        if (!direction || searchOutdated || query!=lastQuery) {
            hits=screen.find(query,caseMatch);
            lastQuery=std::move(query);
            searchOutdated=false;
        }
        int count=int(hits.size());
        if (!count) { hitIndex=-1; p.selection.reset(); }
        else {
            hitIndex=(direction==0 || fresh)?count-1:(std::min(hitIndex,count-1)+count+direction)%count;
            auto selected=screen.reveal(hits[hitIndex]);
            p.selection=Selection{selected.start,selected.end};
        }
        redraw();
    }
    void showSearch(bool open) {
        if (!searchEdit || model.tabs.empty()) return;
        if (open && !finding) {
            auto& pane=active();
            if (pane.selection) {
                auto selection=pane.screen.selection(pane.selection->start,pane.selection->end);
                if (selection.size()<=256 && selection.find(L'\n')==selection.npos)
                    SetWindowTextW(searchEdit,selection.c_str());
            }
        }
        finding=open;
        if (open) {
            layout();
            ShowWindow(searchEdit,SW_SHOW);
            SetFocus(searchEdit);
            SendMessageW(searchEdit,EM_SETSEL,0,-1);
        } else {
            KillTimer(hwnd,2);
            ShowWindow(searchEdit,SW_HIDE);
            SetFocus(hwnd);
            searchOutdated=true;
            searchScheduled=false;
            hits.clear();
            hitIndex=-1;
            layout();
        }
    }
    static COLORREF nativeColor(uint32_t color) {
        return RGB(color>>16,(color>>8)&255,color&255);
    }
    void syncColors() {
        BOOL dark=!settings.light();
        DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
        COLORREF title=nativeColor(settings.surface(4));
        DwmSetWindowAttribute(hwnd,35,&title,sizeof(title));
        if (editBrush) DeleteObject(editBrush);
        editBrush=CreateSolidBrush(nativeColor(settings.surface(10)));
        if (searchEdit) InvalidateRect(searchEdit,nullptr,TRUE);
        redraw();
    }
    void previewTheme(int index) {
        gallery.index=std::clamp(index,0,themeCount-1);
        static_cast<Theme&>(settings)=themes[gallery.index];
        gallery.layout(renderer,client);
        syncColors();
    }
    void files(const std::filesystem::path& path,bool prompt=false) {
        if (finding) showSearch(false);
        if (gallery.open) finishGallery(false);
        if (GetCapture()==hwnd) ReleaseCapture();
        SetFocus(hwnd);
        browser.attach(hwnd,settings);
        if (prompt) browser.pick(hwnd,path);
        else browser.browse(path);
        caption();
        redraw();
    }
    void browserAction(Browser::Result result) {
        if (result==Browser::Result::unchanged) return;
        try {
            if (result==Browser::Result::pick) browser.pick(hwnd,browser.directory());
            if (result==Browser::Result::terminal) {
                auto path=browser.directory();
                if (path.empty()) return;
                newTab({},path);
                browser.dismiss();
            }
            if ((result==Browser::Result::terminal || result==Browser::Result::exit) &&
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
    void showGallery() {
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
    void finishGallery(bool apply) {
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
    void galleryKey(unsigned vk,bool shift) {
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
    void configure() {
        syncColors();
        renderer.configure(settings,GetDpiForWindow(hwnd));
        positionIme(true);
        auto font=CreateFontW(-int(14*renderer.scale),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        if (font) {
            SendMessageW(searchEdit,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
            if (editFont) DeleteObject(editFont);
            editFont=font;
        }
    }
    void toggleFullscreen() {
        if (!fullscreen) {
            GetWindowPlacement(hwnd,&placement);
            MONITORINFO info{sizeof(info)};
            GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info);
            auto r=info.rcMonitor;
            SetWindowLongPtrW(hwnd,GWL_STYLE,(GetWindowLongPtrW(hwnd,GWL_STYLE)&~WS_OVERLAPPEDWINDOW)|WS_POPUP);
            SetWindowPos(hwnd,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(hwnd,GWL_STYLE,(GetWindowLongPtrW(hwnd,GWL_STYLE)&~WS_POPUP)|WS_OVERLAPPEDWINDOW);
            SetWindowPlacement(hwnd,&placement);
            SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE);
        }
        fullscreen=!fullscreen;
    }
    void arrow(unsigned vk,bool resize) {
        bool vertical=vk==VK_UP || vk==VK_DOWN;
        int sign=vk==VK_UP || vk==VK_LEFT ? -1 : 1;
        if (resize) {
            if (model.tabs[model.current].options.zoomed) return notice(L"请先还原分屏"+settings.keys.label(ZoomPane,L"    "));
            if (auto parent=model.tabs[model.current].root->ancestor(&active(),vertical)) {
                parent->ratio=std::clamp(parent->ratio+sign*0.05f,0.1f,0.9f);
                layout();
            }
            return;
        }
        auto center=[&](Pane& pane) {
            // Use the split tree geometry even while a pane fills the window.
            auto a=(*locate(model.tabs[model.current].root,&pane))->bounds;
            return std::pair{a.x+a.w/2,a.y+a.h/2};
        };
        auto [x,y]=center(active());
        Pane* best=nullptr;
        float distance=1e9f;
        for (auto p:model.tabs[model.current].panes()) {
            auto [px,py]=center(*p);
            float delta=(vertical?py-y:px-x)*sign;
            float off=std::abs(vertical?px-x:py-y);
            if (delta>0 && delta+off*2<distance) { distance=delta+off*2; best=p; }
        }
        if (best) focus(model.current,best);
    }
    void place(Node& tree,Rect area) {
        tree.bounds=area;
        if (tree.pane) {
            Pane& p=*tree.pane;
            if (model.tabs[model.current].options.zoomed) {
                if (&p!=&active()) { p.box={}; return; }
                area=content;
            }
            p.box=area;
            int w=cols(area),h=rows(area);
            if (w!=p.screen.columns() || h!=p.screen.lines()) {
                p.selection.reset();
                p.screen.resize(w,h);
                if (p.session) p.session->resize(w,h);
            }
            return;
        }
        Rect a=area,b=area;
        float gap=std::ceil(5*renderer.scale);
        float room=std::max(0.f,(tree.stacked?area.h:area.w)-gap);
        float minSize=std::min(room/2,(tree.stacked?3*renderer.line:10*renderer.cell)+renderer.gutter*2);
        float first=std::clamp(std::round(room*tree.ratio),minSize,room-minSize);
        if (tree.stacked) {
            a.h=first; b.h=room-first; b.y+=first+gap;
            tree.divider={area.x,area.y+first,area.w,gap};
        } else {
            a.w=first; b.w=room-first; b.x+=first+gap;
            tree.divider={area.x+first,area.y,gap,area.h};
        }
        place(*tree.first,a);
        place(*tree.second,b);
    }
    void layout() {
        RECT rc{};
        GetClientRect(hwnd,&rc);
        if (rc.right<=0 || rc.bottom<=0) return;
        const float bar=renderer.bar;
        client={0,0,float(rc.right),float(rc.bottom)};
        content={0,bar,client.w,std::max(1.f,client.h-bar-renderer.status)};
        if (model.tabs.empty()) return;
        chrome.layout(renderer,client.w,model.current,model.tabs.size(),finding);
        if (gallery.open) gallery.layout(renderer,client);
        if (finding) {
            auto e=chrome.editor;
            MoveWindow(searchEdit,int(e.x),int(e.y+renderer.scale),int(e.w),int(e.h),TRUE);
        }
        place(*model.tabs[model.current].root,content);
        if (finding) runSearch();
        caption();
        positionIme();
        redraw();
    }
    void focus(size_t index,Pane* p=nullptr) {
        if (GetCapture()==hwnd) ReleaseCapture();
        selecting=mouseDown=false;
        high=0;
        model.focus(index,p);
        if (feedbackPane && active().id!=feedbackPane) feedback.clear();
        layout();
    }
    bool startTracking() try {
        if (workspace.enabled()) return true;
        Snapshot unused;
        if (!workspace.begin(false,{},unused)) return false;
        if (settings.restoreSessions) SetTimer(hwnd,4,4000,nullptr);
        return true;
    } catch (...) { return false; }
    bool saveWindow(bool manual=false) try {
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
    void saveAll() {
        auto totals=saveOpenWindows();
        notice(L"已保存 "+std::to_wstring(totals.saved)+L" 个窗口"+(totals.failed?L"  ·  有窗口未保存":L""));
    }
    void restoreWindow(const Snapshot& state,int& show) {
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
    PaneLauncher launcher(Rect area) {
        return {hwnd,counter,settings,cols(area),rows(area)};
    }
    void newTab(const std::wstring& command={},const std::filesystem::path& start={}) {
        if (model.tabs.size()>=MaxTabs || model.paneCount()>=MaxPanes)
            throw std::runtime_error("此窗口的标签或窗格数已达上限，请新建窗口");
        auto tree=launcher(content).create(command,start);
        auto pane=tree->pane.get();
        model.tabs.push_back({std::move(tree),pane,{}});
        focus(model.tabs.size()-1);
    }
    void launchLocal(const std::wstring& command={}) {
        std::filesystem::path start;
        if (settings.inheritDirectory && !active().remote) start=active().cwd();
        newTab(command,start);
    }
    void openRemote(const Remote& remote) {
        newTab(remote.command());
        active().label=remote.label();
        active().remote=true;
        caption();
    }
    void split(bool stacked) {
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
    void switchPane() {
        auto paneId=choosePane(hwnd,settings,model.tabs,active());
        if (!IsWindow(hwnd) || !paneId) return;
        for (size_t i=0;i<model.tabs.size();++i)
            if (auto pane=model.tabs[i].root->findPane(paneId)) return focus(i,pane);
        notice(L"该窗格已关闭");
    }
    void toggleZoom() {
        auto& tab=model.tabs[model.current];
        if (tab.root->pane) return notice(L"当前标签只有一个窗格");
        if (GetCapture()==hwnd) ReleaseCapture();
        tab.options.zoomed=!tab.options.zoomed;
        layout();
    }
    void restoreTab(unsigned actionId) {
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
    void closeTab(size_t index) {
        dragging=nullptr;
        movingTab.reset();
        model.remove(index,!endingSession);
        if (model.tabs.empty()) { if (!endingSession) workspace.discard(); DestroyWindow(hwnd); return; }
        focus(model.current);
    }
    void closePane(size_t index,Pane* p) {
        auto& tab=model.tabs[index];
        if (tab.root->pane) return closeTab(index);
        bool change=tab.focus==p;
        dragging=nullptr;
        removeLeaf(tab.root,p);
        if (tab.root->pane) tab.options.zoomed=false;
        if (change) tab.focus=tab.panes().front();
        focus(model.current);
    }
    void output(UINT_PTR id) {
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
    void draw(HDC print=nullptr) {
        PAINTSTRUCT ps{};
        if (!print) BeginPaint(hwnd,&ps);
        if (!model.tabs.empty() && (!IsIconic(hwnd) || print)) {
            renderer.begin(hwnd,settings.background,print);
            if (browser.open) {
                browser.draw(renderer,client,settings);
                renderer.end(hwnd);
                if (!print) EndPaint(hwnd,&ps);
                return;
            }
            float s=renderer.scale,bar=renderer.bar;
            renderer.fill({0,0,client.w,bar},settings.surface(4));
            renderer.fill({0,bar-1,client.w,1},settings.surface(15));
            for (size_t slot=0;slot<chrome.count;++slot) {
                size_t i=chrome.first+slot;
                auto& tab=model.tabs[i];
                chrome.tab(renderer,settings,slot,tab.title(),i==model.current,tab.focus->remote,tab.unread,tab.options.pinned);
            }
            std::wstring matchCount;
            if (finding) matchCount=std::to_wstring(hitIndex+1)+L" / "+std::to_wstring(hits.size());
            chrome.draw(renderer,settings,caseMatch,matchCount);
            auto panes=model.tabs[model.current].panes();
            bool zoomed=model.tabs[model.current].options.zoomed;
            if (panes.size()>1 && !zoomed) renderer.fill(content,settings.background==themes[0].background?0x374356:settings.surface(26));
            for (auto* p:panes) {
                if (p->box.w<=0 || p->box.h<=0) continue;
                renderer.fill(p->box,settings.background);
                if (p==&active() && panes.size()>1 && !zoomed)
                    renderer.fill({p->box.x,p->box.y,p->box.w,2*s},settings.accent);
                renderer.paint(p->screen,p->box,settings,p->id==inputPane,p->selection,false,blinkOff && !print);
            }
            if (auto divider=dragging?dragging:model.tabs[model.current].dividerAt(chrome.pointerX,chrome.pointerY))
                renderer.fill(divider->divider,settings.accent,0.72f);
            auto& p=active();
            float bottom=client.h-renderer.status;
            renderer.fill({0,bottom,client.w,renderer.status},settings.surface(5));
            renderer.fill({0,bottom,client.w,1},settings.surface(14));
            float start=26*s;
            renderer.dot(15*s,bottom+renderer.status/2,3.5f*s,p.session?settings.accent:0xFA9177);
            if (elevated) {
                renderer.text(L"管理员",{start,bottom,50*s,renderer.status},settings.light()?0x8B5000:0xF5C882);
                start+=51*s;
            }
            std::wstring status=feedback.empty()?saveError:feedback;
            if (status.empty() && !p.pendingDirectory.empty()) status=L"待重试目录 · "+p.pendingDirectory.wstring();
            if (status.empty()) {
                if (auto b=chrome.hit(chrome.pointerX,chrome.pointerY)) status=b->hint+settings.keys.label(b->action,L"    ");
                else if (dragging) status=L"调整分屏比例";
                else if (auto slot=chrome.hoveredTab(renderer);slot && *slot<model.tabs.size()) {
                    const auto& tab=model.tabs[*slot];
                    status=std::to_wstring(*slot+1)+L"    "+std::wstring(tab.title());
                    if (!tab.root->pane) status+=L"    ·    "+std::to_wstring(tab.panes().size())+L" 个窗格";
                    if (!tab.focus->remote && !tab.focus->directory.empty()) status+=L"    ·    "+tab.focus->directory.wstring();
                }
                else if (!p.session) status=L"会话已结束    Enter 关闭";
                else if (p.screen.offset()) status=L"历史记录    "+std::to_wstring(p.screen.offset())+L" / "+std::to_wstring(p.screen.historySize());
                else if (p.selection) status=L"已选择文字"+settings.keys.label(Copy,L"    ");
                else if (zoomed) status=L"窗格已放大    还原分屏"+settings.keys.label(ZoomPane,L"    ");
                else if (p.remote) status=p.label;
                else status=L"本地    /    "+p.label;
            }
            chrome.drawStatus(renderer,settings,client,status,start,initialSize,p.screen);
            if (gallery.open) gallery.draw(renderer,client);
            renderer.end(hwnd);
        }
        if (!print) EndPaint(hwnd,&ps);
    }
    void copy(CopyMode mode=CopyMode::normal) try {
        notice(copyTerminalText(hwnd,active(),mode));
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
    void copyImage() try {
        auto& pane=active();
        auto size=clipboard::copyImage(hwnd,renderer,pane.screen,settings,pane.selection);
        notice(L"已复制图片    "+std::to_wstring(size.cx)+L" × "+std::to_wstring(size.cy));
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
    void paste(bool image=false,bool singleLine=false) try {
        if (!active().session) return notice(L"当前会话已结束");
        auto destination=active().id;
        auto payload=preparePaste(hwnd,active().remote,image,singleLine);
        if (model.tabs.empty() || active().id!=destination || !active().session) return;
        if (!payload.text.empty()) active().send(pasteSequence(utf8(payload.text),active().screen.bracketed));
        if (!payload.feedback.empty()) notice(std::move(payload.feedback));
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
    void action(unsigned id) {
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
            case Browse: files(active().cwd()); break;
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
            case RenameTab: model.rename(hwnd,settings); if (IsWindow(hwnd)) { caption(); redraw(); } break;
            case PinTab:
                if (GetCapture()==hwnd) ReleaseCapture();
                notice(model.togglePinned()?L"标签已固定到左侧":L"标签已取消固定");
                layout();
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
    CommandState commandState() {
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
    void menu(int x,int y,Popup kind=Popup::main) {
        auto paneId=active().id;
        auto id=showMenu(hwnd,{x,y},kind,settings,commandState());
        if (id && !model.tabs.empty() && active().id==paneId) action(id);
    }
    void zoom(int delta) {
        settings.size=delta ? std::clamp(settings.size+delta,10,40) : initialSize;
        configure();
        layout();
    }
    bool key(unsigned vk) {
        if (model.tabs.empty() || vk==VK_PROCESSKEY || vk==VK_PACKET) return false;
        if (composing) return false;
        blinkOff=false;
        bool ctrl=pressed(VK_CONTROL), shift=pressed(VK_SHIFT), alt=pressed(VK_MENU);
        if (browser.open) {
            if (alt && vk==VK_F4) return false;
            if (ctrl && shift && vk>='A' && vk<='Z') {
                auto id=settings.keys.action(vk);
                if (id==Browse) browserAction(Browser::Result::exit);
                else if (id==Copy) browserAction(browser.key(hwnd,'C',true,true));
                else if (id==SearchBuffer) action(SearchBuffer);
                return true;
            }
            browserAction(browser.key(hwnd,vk,ctrl,shift,alt));
            return true;
        }
        if (ctrl && !alt && !shift && vk=='O' && settings.ctrlOPreview &&
            !active().remote && !active().screen.alternate()) { action(PickPreview); return true; }
        if (gallery.open) {
            if (alt && vk==VK_F4) return false;
            if (ctrl && shift && settings.keys.action(vk)==ShowThemes) finishGallery(false);
            else galleryKey(vk,shift);
            return true;
        }
        if (!ctrl && !alt && shift && vk==VK_F10) { action(TerminalMenu); return true; }
        if (ctrl && !alt && !shift && vk==VK_F6) { action(PreviousTab); return true; }
        if (ctrl && shift && !alt) {
            if (vk==VK_PRIOR || vk==VK_NEXT) { action(vk==VK_PRIOR?MoveTabLeft:MoveTabRight); return true; }
            if ((vk==VK_HOME || vk==VK_END) && !active().screen.alternate()) {
                action(vk==VK_HOME?ScrollTop:ScrollBottom);
                return true;
            }
        }
        if (ctrl && alt && !shift && !pressed(VK_RMENU)) {
            if (auto id=settings.keys.action(vk,true)) { action(id); return true; }
        }
        if (ctrl && !alt && !shift && vk=='V' && settings.ctrlVPaste &&
            !active().remote && !active().screen.alternate()) {
            paste();
            return true;
        }
        if (vk==VK_F11 && !alt && !ctrl && !shift) { toggleFullscreen(); return true; }
        if (alt && !ctrl && vk>=VK_LEFT && vk<=VK_DOWN) { arrow(vk,shift); return true; }
        if (ctrl && !alt) {
            if (vk==VK_OEM_COMMA) { action(shift?OpenSettings:Preferences); return true; }
            if (vk>='1' && vk<='9' && vk-'1'<model.tabs.size()) { focus(vk-'1'); return true; }
            if (vk==VK_TAB) {
                focus((model.current+(shift?model.tabs.size()-1:1))%model.tabs.size());
                return true;
            }
            if (vk==VK_OEM_PLUS || vk==VK_ADD) { zoom(1); return true; }
            if (vk==VK_OEM_MINUS || vk==VK_SUBTRACT) { zoom(-1); return true; }
            if (vk=='0') { zoom(0); return true; }
            if (shift) {
                if (vk==VK_SPACE) { menu(12,int(renderer.bar)); return true; }
                if (auto id=settings.keys.action(vk)) { action(id); return true; }
            }
            if (vk==VK_INSERT) { copy(); return true; }
        }
        if (shift && vk==VK_INSERT) { paste(); return true; }
        auto& p=active();
        if (!p.session && vk==VK_RETURN) { action(ClosePane); return true; }
        if (shift && (vk==VK_PRIOR || vk==VK_NEXT)) {
            p.selection.reset();
            p.screen.scrollView((vk==VK_PRIOR?1:-1)*std::max(1,p.screen.lines()-1));
            redraw();
            return true;
        }
        if (alt && vk==VK_F4) return false;
        if (p.selection && vk==VK_ESCAPE) { p.selection.reset(); redraw(); return true; }
        if (p.selection && ctrl && !alt && vk=='C') { copy(); return true; }
        auto bytes=keySequence(vk,shift,ctrl,alt,p.screen.applicationKeys);
        if (bytes.empty()) return false;
        p.send(std::move(bytes));
        redraw();
        return true;
    }
    void character(wchar_t ch,bool alt) {
        if (ch>=0xd800 && ch<=0xdbff) { high=ch; return; }
        std::wstring str;
        if (high && ch>=0xdc00 && ch<=0xdfff) str+=high;
        high=0;
        str+=ch;
        blinkOff=false;
        active().send((alt ? "\x1b" : "")+utf8(str));
        redraw();
    }
    Point point(Pane& p,int x,int y) const {
        return {std::clamp(int((x-p.box.x-renderer.gutter)/renderer.cell),0,p.screen.columns()-1),
                std::clamp(int((y-p.box.y-renderer.gutter)/renderer.line),0,p.screen.lines()-1)};
    }
    void mouse(UINT msg,int x,int y,WPARAM flags) {
        if (browser.open) {
            if (msg==WM_MOUSEMOVE && !chrome.tracking) {
                TRACKMOUSEEVENT ev{sizeof(ev),TME_LEAVE,hwnd,0};
                chrome.tracking=TrackMouseEvent(&ev)!=0;
            }
            browserAction(browser.mouse(hwnd,msg,float(x),float(y)));
            return;
        }
        bool left=msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK, right=msg==WM_RBUTTONDOWN;
        if (gallery.open) {
            int hit=gallery.hit(float(x),float(y));
            if (gallery.preview && hit<themeCount) hit=-1;
            if (hit!=gallery.hover) { gallery.hover=hit; redraw(); }
            if (right || (left && hit==Gallery::cancel)) finishGallery(false);
            else if (left && hit==Gallery::apply) finishGallery(true);
            else if (left && hit==Gallery::inspect) galleryKey(VK_SPACE,false);
            else if (left && hit>=0 && hit<themeCount) {
                previewTheme(hit);
                if (msg==WM_LBUTTONDBLCLK) finishGallery(true);
            }
            return;
        }
        if (msg==WM_MOUSEMOVE) {
            if (!chrome.tracking) {
                TRACKMOUSEEVENT ev{sizeof(ev),TME_LEAVE,hwnd,0};
                chrome.tracking=TrackMouseEvent(&ev)!=0;
            }
            auto& tab=model.tabs[model.current];
            if (chrome.pointerY<renderer.bar || y<renderer.bar || tab.dividerAt(chrome.pointerX,chrome.pointerY)
                || chrome.latest.contains(float(x),float(y)) || chrome.latest.contains(chrome.pointerX,chrome.pointerY)
                || tab.dividerAt(float(x),float(y))) redraw();
            chrome.pointerX=float(x);
            chrome.pointerY=float(y);
        }
        if (dragging) {
            if (msg==WM_MOUSEMOVE) {
                auto area=dragging->bounds;
                float relative=dragging->stacked?(y-area.y)/std::max(1.f,area.h):(x-area.x)/std::max(1.f,area.w);
                dragging->ratio=std::clamp(relative,0.1f,0.9f);
                if (!resizeWaiting) { SetTimer(hwnd,3,25,nullptr); resizeWaiting=true; }
                redraw();
            }
            if (msg==WM_LBUTTONUP) { ReleaseCapture(); layout(); }
            return;
        }
        if (movingTab) {
            if (msg==WM_MOUSEMOVE && chrome.tabWidth>0 && y<renderer.bar) {
                int slot=int((x-chrome.tabStart)/chrome.tabWidth);
                if (slot>=0 && size_t(slot)<chrome.count) {
                    size_t target=chrome.first+size_t(slot);
                    if (target!=*movingTab && target<model.tabs.size() &&
                        model.tabs[target].options.pinned==model.tabs[model.current].options.pinned) {
                        movingTab=target;
                        model.moveCurrent(target);
                        feedback.clear();
                        layout();
                    }
                }
            }
            if (msg==WM_LBUTTONUP) ReleaseCapture();
            return;
        }
        if (left || right || msg==WM_MBUTTONDOWN) {
            if (y<renderer.bar) {
                float tx=x-chrome.tabStart;
                bool onTab=tx>=0 && tx<chrome.count*chrome.tabWidth;
                if (right && onTab) {
                    auto index=chrome.first+size_t(tx/chrome.tabWidth);
                    if (finding) showSearch(false);
                    focus(index);
                    return menu(x,y,Popup::tab);
                }
                if (right) return menu(x,y);
                if (auto button=chrome.hit(float(x),float(y))) {
                    if (button->action==ShowMenu) return menu(x,int(renderer.bar));
                    if (button->action==LaunchMenu) return menu(x,int(renderer.bar),Popup::launch);
                    return action(button->action);
                }
                if (onTab) {
                    size_t slot=size_t(tx/chrome.tabWidth);
                    bool pinned=model.tabs[chrome.first+slot].options.pinned;
                    if (pinned && msg==WM_MBUTTONDOWN) return notice(L"已固定标签，请从右键菜单关闭");
                    if (!pinned && (msg==WM_MBUTTONDOWN || chrome.tabClose(renderer,slot).contains(float(x),float(y))))
                        closeTab(chrome.first+slot);
                    else {
                        focus(chrome.first+slot);
                        if (msg==WM_LBUTTONDBLCLK) return action(RenameTab);
                        movingTab=model.current;
                        SetCapture(hwnd);
                    }
                }
                return;
            }
            if (y>=content.y+content.h) {
                if (left && active().screen.offset() && chrome.latest.contains(float(x),float(y))) action(ScrollBottom);
                return;
            }
            if (finding) showSearch(false);
            SetFocus(hwnd);
            if (left) if (auto node=model.tabs[model.current].dividerAt(float(x),float(y))) {
                if (msg==WM_LBUTTONDBLCLK) { node->ratio=0.5f; layout(); }
                else { dragging=node; SetCapture(hwnd); }
                return;
            }
            if (auto p=model.tabs[model.current].root->paneAt(float(x),float(y));p && p!=&active())
                focus(model.current,p);
        }
        auto& p=active();
        if (!selecting && !mouseDown && !p.box.contains(float(x),float(y))) return;
        if (!mouseDown && !selecting && !left && !right && msg!=WM_MBUTTONDOWN && msg!=WM_MOUSEMOVE) return;
        Point pt=point(p,x,y);
        if (mouseDown || (p.screen.mouseMode && !(flags&MK_SHIFT) && !selecting && y>=renderer.bar)) {
            bool release=msg==WM_LBUTTONUP || msg==WM_RBUTTONUP || msg==WM_MBUTTONUP;
            int button=(right || msg==WM_RBUTTONUP || (flags&MK_RBUTTON)) ? 2 :
                       (msg==WM_MBUTTONDOWN || msg==WM_MBUTTONUP || (flags&MK_MBUTTON)) ? 1 : 0;
            if (msg==WM_MOUSEMOVE) {
                if (p.screen.mouseMode<1002 || (p.screen.mouseMode==1002 && !mouseDown)) return;
                button=32+(mouseDown?button:3);
            } else {
                mouseDown=!release;
                if (release) ReleaseCapture(); else SetCapture(hwnd);
            }
            p.send(mouseSequence(button,pt.x,pt.y,release,p.screen.mouseSgr));
            return;
        }
        if (right) {
            if (settings.rightClickMenu || (flags&MK_SHIFT)) return menu(x,y,Popup::terminal);
            if (p.selection) copy(); else paste();
            return;
        }
        if (left) {
            DWORD now=GetTickCount();
            clickCount=lastPoint==pt && now-lastClick<=GetDoubleClickTime() ? clickCount%3+1 : 1;
            lastClick=now;
            lastPoint=pt;
            if (clickCount>1) {
                auto word=p.screen.word(pt);
                p.selection=clickCount==2?Selection{word.start,word.end}:Selection{{0,pt.y},{p.screen.columns()-1,pt.y}};
                if (settings.copyOnSelect) copy(CopyMode::automatic);
                redraw();
                return;
            }
            selecting=true;
            SetCapture(hwnd);
            p.selection=Selection{pt,pt};
            redraw();
        } else if (selecting && p.selection && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            p.selection->end=pt;
            if (msg==WM_LBUTTONUP) {
                selecting=false;
                ReleaseCapture();
                if (pt==p.selection->start) p.selection.reset();
                else if (settings.copyOnSelect) copy(CopyMode::automatic);
            }
            redraw();
        }
    }
    void scroll(WPARAM wp,LPARAM lp) {
        // High-resolution wheels deliver fractional detents. Keep them local
        // to their destination instead of applying a remainder to another pane.
        auto consume=[wp](int& remainder) {
            remainder+=GET_WHEEL_DELTA_WPARAM(wp);
            auto steps=remainder/WHEEL_DELTA;
            remainder%=WHEEL_DELTA;
            return steps;
        };
        POINT pos{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&pos);
        if (browser.open) {
            if (auto steps=consume(browserWheel)) {
                browser.wheel(float(pos.x),float(pos.y),steps,(wp&MK_CONTROL)!=0);
                caption();
                redraw();
            }
            return;
        }
        if (gallery.open) {
            if (auto steps=consume(galleryWheel)) previewTheme(gallery.index-steps*gallery.columns);
            return;
        }
        if (wp&MK_CONTROL) {
            if (auto steps=consume(zoomWheel)) zoom(steps);
            return;
        }
        if (!client.contains(float(pos.x),float(pos.y))) return;
        if (pos.y<renderer.bar) {
            if (auto steps=consume(tabWheel))
                focus((model.current+(steps>0?model.tabs.size()-1:1))%model.tabs.size());
            return;
        }
        auto target=model.tabs[model.current].root->paneAt(float(pos.x),float(pos.y));
        if (!target) return;
        auto steps=consume(target->wheelRemainder);
        if (!steps) return;
        if (target->screen.mouseMode && !(wp&MK_SHIFT)) {
            auto [x,y]=point(*target,pos.x,pos.y);
            for (int i=0;i<std::abs(steps);++i)
                target->send(mouseSequence(steps>0?64:65,x,y,false,target->screen.mouseSgr));
        } else {
            target->selection.reset();
            target->screen.scrollView(steps*3);
        }
        redraw();
    }
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_PAINT: draw(); return 0;
        case WM_PRINTCLIENT: if (wp) draw(reinterpret_cast<HDC>(wp)); return 0;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp)==searchEdit) {
                auto dc=reinterpret_cast<HDC>(wp);
                SetBkColor(dc,nativeColor(settings.surface(10)));
                SetTextColor(dc,nativeColor(settings.foreground));
                return reinterpret_cast<LRESULT>(editBrush);
            }
            break;
        case SaveWindowMessage: return startTracking() && saveWindow(true);
        case WM_QUERYENDSESSION:
            saveWindow();
            endingSession=true; // Preserve all panes if shells exit before WM_ENDSESSION.
            return TRUE;
        case WM_ENDSESSION:
            if (!wp) endingSession=false;
            else if (!endingSession) { saveWindow(); endingSession=true; }
            return 0;
        case WM_TIMER:
            if (wp==4) { saveWindow(); return 0; }
            if (wp==5) {
                if (blinkTimer) { blinkOff=!blinkOff; redraw(); }
                return 0;
            }
            KillTimer(hwnd,wp);
            if (wp==1) { feedback.clear(); redraw(); }
            if (wp==2) runSearch();
            if (wp==3) { resizeWaiting=false; if (dragging) layout(); }
            return 0;
        case WM_MOUSELEAVE:
            browser.leave();
            chrome.tracking=false;
            chrome.pointerX=chrome.pointerY=-1;
            redraw(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: if (wp!=SIZE_MINIMIZED) layout(); else syncInput(); return 0;
        case WM_DPICHANGED: {
            auto rc=*reinterpret_cast<RECT*>(lp);
            configure();
            SetWindowPos(hwnd,nullptr,rc.left,rc.top,rc.right-rc.left,rc.bottom-rc.top,SWP_NOZORDER|SWP_NOACTIVATE);
            layout();
            return 0;
        }
        case WM_GETMINMAXINFO: {
            int dpi=GetDpiForWindow(hwnd);
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={MulDiv(350,dpi,96),MulDiv(220,dpi,96)};
            return 0;
        }
        case WM_SETFOCUS: case WM_KILLFOCUS:
            hasFocus=msg==WM_SETFOCUS;
            if (!hasFocus) composing=false;
            else positionIme(true);
            redraw();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp)==HTCLIENT) {
                POINT pos{};
                GetCursorPos(&pos);
                ScreenToClient(hwnd,&pos);
                if (browser.open) {
                    float x=float(pos.x),y=float(pos.y);
                    SetCursor(LoadCursorW(nullptr,browser.resizingAt(x,y)?IDC_SIZEWE:browser.clickable(x,y)?IDC_HAND:IDC_ARROW));
                    return TRUE;
                }
                if (gallery.open) {
                    int hit=gallery.hit(float(pos.x),float(pos.y));
                    SetCursor(LoadCursorW(nullptr,hit>=(gallery.preview?themeCount:0)?IDC_HAND:IDC_ARROW));
                    return TRUE;
                }
                auto cursor=pos.y<renderer.bar || pos.y>=content.y+content.h ? IDC_ARROW : IDC_IBEAM;
                if (chrome.hit(float(pos.x),float(pos.y)) || chrome.latest.contains(float(pos.x),float(pos.y)) ||
                    (pos.y<renderer.bar && pos.x>=chrome.tabStart && pos.x<chrome.tabStart+chrome.count*chrome.tabWidth))
                    cursor=IDC_HAND;
                if (!model.tabs.empty()) if (auto node=model.tabs[model.current].dividerAt(float(pos.x),float(pos.y)))
                    cursor=node->stacked?IDC_SIZENS:IDC_SIZEWE;
                SetCursor(LoadCursorW(nullptr,cursor));
                return TRUE;
            }
            break;
        case WM_INPUTLANGCHANGE: positionIme(true); break;
        case WM_IME_STARTCOMPOSITION:
            composing=true;
            if (!model.tabs.empty() && !browser.open && !gallery.open && !finding) {
                active().selection.reset();
                active().screen.scrollView(-active().screen.offset());
            }
            positionIme(true);
            redraw();
            break;
        case WM_IME_COMPOSITION:
            // Let the system own the preedit and emit committed WM_IME_CHAR
            // exactly once. Never send GCS_COMPSTR to the child.
            positionIme();
            break;
        case WM_IME_ENDCOMPOSITION: composing=false; redraw(); break;
        case WM_IME_NOTIFY: if (wp==IMN_OPENCANDIDATE) positionIme(); break;
        case WM_IME_REQUEST:
            if (wp==IMR_QUERYCHARPOSITION && lp && !model.tabs.empty() && !browser.open && !gallery.open && !finding) {
                auto query=reinterpret_cast<IMECHARPOSITION*>(lp);
                if (query->dwSize<sizeof(*query) || query->dwCharPos!=0) break;
                query->pt=imeAnchor();
                ClientToScreen(hwnd,&query->pt);
                query->cLineHeight=UINT(renderer.line);
                auto box=active().box;
                query->rcDocument={LONG(box.x),LONG(box.y),LONG(box.x+box.w),LONG(box.y+box.h)};
                MapWindowPoints(hwnd,nullptr,reinterpret_cast<POINT*>(&query->rcDocument),2);
                return TRUE;
            }
            break;
        case WM_UNICHAR:
            if (wp==UNICODE_NOCHAR) return TRUE;
            if (!model.tabs.empty() && !gallery.open && !browser.open && wp<=0x10ffff && !(wp>=0xd800 && wp<=0xdfff)) {
                high=0;
                if (wp>=0x10000) {
                    auto cp=wp-0x10000;
                    character(wchar_t(0xd800+(cp>>10)),false);
                    character(wchar_t(0xdc00+(cp&1023)),false);
                } else character(wchar_t(wp),false);
            }
            return 0;
        case WM_DROPFILES: {
            HDROP drop=reinterpret_cast<HDROP>(wp);
            std::wstring path(DragQueryFileW(drop,0,nullptr,0)+1,0);
            path.resize(DragQueryFileW(drop,0,path.data(),UINT(path.size())));
            DragFinish(drop);
            try { if (!path.empty()) files(path); }
            catch (const std::exception& e) { notice(wide(e.what())); }
            return 0;
        }
        case WM_CAPTURECHANGED: browser.release(); selecting=mouseDown=false; movingTab.reset(); dragging=nullptr; return 0;
        case WM_CLOSE:
            if ((model.tabs.size()>1 || (!model.tabs.empty() && !model.tabs.front().root->pane)) &&
                MessageBoxW(hwnd,L"关闭窗口将结束所有标签页和窗格中的会话。继续？",L"My Cmd",
                            MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return 0;
            saveWindow();
            break;
        case WM_DESTROY: model.tabs.clear(); PostQuitMessage(0); return 0;
        case PreviewReady:
            if (browser.open && !model.tabs.empty()) { browser.receive(); caption(); redraw(); }
            return 0;
        case OutputReady: output(wp); return 0;
        }
        if (!model.tabs.empty()) {
            switch (msg) {
            case WM_CONTEXTMENU:
                if (lp==-1 && reinterpret_cast<HWND>(wp)==hwnd) {
                    if (browser.open) browserAction(browser.key(hwnd,VK_F10,false,true));
                    else action(TerminalMenu);
                    return 0;
                }
                break;
            case WM_COMMAND:
                if (lp && reinterpret_cast<HWND>(lp)==searchEdit) {
                    if (HIWORD(wp)==EN_CHANGE && finding) searchScheduled=SetTimer(hwnd,2,80,nullptr)!=0;
                } else action(LOWORD(wp));
                return 0;
            case WM_IME_CHAR: case WM_CHAR: case WM_SYSCHAR:
                if (!gallery.open && !browser.open) character(wchar_t(wp),msg==WM_SYSCHAR && !pressed(VK_RMENU));
                return 0;
            case WM_MOUSEWHEEL: scroll(wp,lp); return 0;
            case WM_XBUTTONDOWN:
                if (browser.open) {
                    auto vk=GET_XBUTTON_WPARAM(wp)==XBUTTON1?VK_LEFT:VK_RIGHT;
                    browserAction(browser.key(hwnd,vk,false,false,true));
                    return TRUE;
                }
                break;
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MOUSEMOVE:
                mouse(msg,GET_X_LPARAM(lp),GET_Y_LPARAM(lp),wp); return 0;
            }
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    static LRESULT CALLBACK procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp) noexcept {
        auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            self=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd=window;
            SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window,msg,wp,lp);
        try { return self->message(msg,wp,lp); }
        catch (const std::exception& ex) {
            SetWindowLongPtrW(window,GWLP_USERDATA,0);
            MessageBoxA(window,ex.what(),"My Cmd",MB_ICONERROR);
            PostQuitMessage(1);
            return 0;
        }
    }
public:
    explicit Window(Settings config) : settings(std::move(config)),initialSize(settings.size) {}
    ~Window() {
        if (editFont) DeleteObject(editFont);
        if (editBrush) DeleteObject(editBrush);
    }
    int run(HINSTANCE instance,int show,std::wstring command) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance=instance;
        wc.style=CS_DBLCLKS;
        wc.lpfnWndProc=procedure;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(IDI_MYCMD));
        wc.hIconSm=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_MYCMD),IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
        HANDLE token=nullptr;
        if (OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) {
            TOKEN_ELEVATION level{};
            DWORD size=0;
            if (GetTokenInformation(token,TokenElevation,&level,sizeof(level),&size)) elevated=level.TokenIsElevated!=0;
            CloseHandle(token);
        }
        wc.lpszClassName=ClassName;
        if (!RegisterClassExW(&wc)) throw std::runtime_error("Could not register window");
        UINT dpi=GetDpiForSystem();
        if (!CreateWindowExW(0,ClassName,L"My Cmd",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
            CW_USEDEFAULT,CW_USEDEFAULT,std::min(MulDiv(1050,dpi,96),GetSystemMetrics(SM_CXSCREEN)),
            std::min(MulDiv(690,dpi,96),GetSystemMetrics(SM_CYSCREEN)),nullptr,nullptr,instance,this))
            throw std::runtime_error("Could not create window");
        searchEdit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,0,0,0,0,hwnd,
                             reinterpret_cast<HMENU>(IDC_SEARCH),instance,nullptr);
        if (!searchEdit) throw std::runtime_error("Cannot create search field");
        SendMessageW(searchEdit,EM_SETLIMITTEXT,512,0);
        configure();
        layout();
        DragAcceptFiles(hwnd,TRUE);
        bool viewer=command==L"--view" || command.starts_with(L"--view ");
        bool restoring=command==L"--restore";
        bool fresh=command==L"--new";
        auto id=command.starts_with(L"--resume ")?command.substr(9):L"";
        std::filesystem::path here;
        if (command.starts_with(L"--here ")) {
            auto path=command.substr(7);
            if (path.size()>=2 && path.front()==L'"' && path.back()==L'"') path=path.substr(1,path.size()-2);
            here=std::filesystem::absolute(path);
            if (!std::filesystem::is_directory(here)) throw std::runtime_error("指定目录不存在");
        }
        Snapshot saved;
        bool normal=command.empty();
        if (!viewer && (settings.restoreSessions || restoring || !id.empty())) {
            try {
                if (!workspace.begin(normal || restoring,id,saved,restoring)) return 0;
            } catch (const std::exception&) {
                if (!id.empty()) return 1;
                notice(L"本次无法自动保存会话");
            }
        }
        std::filesystem::path bundle;
        size_t part=0,additional=0;
        if (command.starts_with(L"--workspace ")) bundle=fileArgument(command.substr(12));
        else if (command.starts_with(L"--workspace-window ")) {
            auto rest=command.substr(19);
            size_t split=0;
            part=std::stoul(rest,&split);
            if (split>=rest.size() || rest[split]!=L' ') return 1;
            bundle=fileArgument(rest.substr(split+1));
        } else if (normal && saved.tabs.empty() && !settings.defaultWorkspace.empty() && !anotherWindow(hwnd))
            bundle=settings.defaultWorkspace;
        if (!bundle.empty()) {
            try {
                auto windows=readBundle(bundle);
                saved=std::move(windows.at(part));
                if (!command.starts_with(L"--workspace-window ")) additional=windows.size();
            } catch (const std::exception&) {
                if (!normal) throw std::runtime_error("无法打开工作区，请检查文件和窗口数量");
                notice(L"默认工作区不可用，已启动普通终端");
            }
        }
        if (viewer) {
            auto path=command.size()>7?command.substr(7):L".";
            if (path.size()>=2 && path.front()==L'"' && path.back()==L'"') path=path.substr(1,path.size()-2);
            newTab(defaultCmd());
            files(path);
        } else if (!saved.tabs.empty()) {
            restoreWindow(saved,show);
        } else if (fresh || restoring || !here.empty()) {
            newTab({},here);
        } else if (command.starts_with(L"--ssh ") || command.starts_with(L"--sftp ")) {
            bool sftp=command.starts_with(L"--sftp ");
            auto target=command.substr(sftp?7:6);
            if (target.size()>=2 && target.front()==L'"' && target.back()==L'"') target=target.substr(1,target.size()-2);
            openRemote(parseRemote(target,sftp,settings.profiles));
        } else {
            bool prompt=command==L"--ssh" || command==L"--sftp";
            if (command.starts_with(L"-- ")) command.erase(0,3);
            newTab(prompt?L"":command);
            if (prompt) PostMessageW(hwnd,WM_COMMAND,command==L"--ssh"?Ssh:Sftp,0);
        }
        ShowWindow(hwnd,show);
        UpdateWindow(hwnd);
        if (workspace.enabled()) {
            saveWindow();
            if (settings.restoreSessions) SetTimer(hwnd,4,4000,nullptr);
            if (bundle.empty() && id.empty() && (!saved.tabs.empty() || restoring)) {
                try { workspace.reopen(); } catch (const std::exception& e) { notice(wide(e.what())); }
            }
        }
        if (additional>1) {
            try { launchBundle(bundle,1,additional); }
            catch (const std::exception& e) { notice(wide(e.what())); }
        }
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            if (msg.hwnd==searchEdit && (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN)) {
                if (msg.wParam==VK_ESCAPE) { showSearch(false); continue; }
                if (msg.wParam==VK_RETURN || msg.wParam==VK_F3) {
                    KillTimer(hwnd,2);
                    runSearch(pressed(VK_SHIFT)?1:-1); continue;
                }
                if (settings.keys.action(unsigned(msg.wParam),true)==CopyPicture && pressed(VK_MENU) &&
                    pressed(VK_CONTROL) && !pressed(VK_SHIFT) && !pressed(VK_RMENU)) {
                    action(CopyPicture); continue;
                }
                if (msg.wParam=='C' && pressed(VK_MENU) && !pressed(VK_CONTROL)) { action(ToggleCase); continue; }
                if (settings.keys.action(unsigned(msg.wParam))==Copy && pressed(VK_CONTROL) && pressed(VK_SHIFT)) { copy(); continue; }
                if (msg.wParam=='A' && pressed(VK_CONTROL)) { SendMessageW(searchEdit,EM_SETSEL,0,-1); continue; }
            }
            if (msg.hwnd==hwnd && (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) &&
                key(unsigned(msg.wParam))) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return int(msg.wParam);
    }
};
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int show) {
    try {
        if (auto code=runTool(command)) return *code;
        if (std::wstring_view(command).starts_with(L"--export-workspace ")) {
            try { captureBundle(fileArgument(command+19),false); return 0; }
            catch (const std::exception&) { return 1; }
        }
        if (std::wstring_view(command)==L"--register" || std::wstring_view(command)==L"--unregister") {
            try { setIntegration(std::wstring_view(command)==L"--register"); return 0; }
            catch (...) { return 1; }
        }
        if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))
            throw std::runtime_error("Cannot initialize Windows imaging");
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (!SetEnvironmentVariableW(L"MY_CMD_EXE",appExecutable().c_str()) ||
            !SetEnvironmentVariableW(L"MY_CMD_SESSION",L"1"))
            throw std::runtime_error("Cannot initialise terminal environment");
        auto config=loadSettings(appDirectory()/L"settings.toml");
        return Window(std::move(config)).run(instance,show,command);
    } catch (const std::exception& ex) {
        MessageBoxW(nullptr,wide(ex.what()).c_str(),L"My Cmd · 启动失败",MB_ICONERROR);
        return 1;
    }
}
