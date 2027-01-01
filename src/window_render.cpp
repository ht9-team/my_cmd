#include "window.hpp"
#include <dwmapi.h>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mycmd {
void Window::notice(std::wstring text) {
    feedbackPane=model.tabs.empty()?0:active().id;
    feedback=std::move(text);
    SetTimer(hwnd,1,1900,nullptr);
    redraw();
}

void Window::caption() {
    if (model.tabs.empty()) return;
    std::wstring s=(browser.open?browser.title():active().title())+L"  —  My Cmd";
    auto& options=model.tabs[model.current].options;
    if (!browser.open && !options.name.empty()) s=options.name+L"  ·  "+s;
    if (!browser.open) s=options.prefix()+s;
    if (model.tabs.size()>1) s+=L"  ["+std::to_wstring(model.current+1)+L"/"+std::to_wstring(model.tabs.size())+L"]";
    auto count=model.tabs[model.current].panes().size();
    if (count>1) s+=L"  ("+std::to_wstring(count)+L")";
    if (options.zoomed && !browser.open) s+=L"  ·  窗格已放大";
    SetWindowTextW(hwnd,s.c_str());
}

COLORREF Window::nativeColor(uint32_t color) {
    return RGB(color>>16,(color>>8)&255,color&255);
}

void Window::syncColors() {
    BOOL dark=!settings.light();
    DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
    COLORREF title=nativeColor(settings.surface(4));
    DwmSetWindowAttribute(hwnd,35,&title,sizeof(title));
    if (editBrush) DeleteObject(editBrush);
    editBrush=CreateSolidBrush(nativeColor(settings.surface(10)));
    if (searchEdit) InvalidateRect(searchEdit,nullptr,TRUE);
    redraw();
}

void Window::previewTheme(int index) {
    gallery.index=std::clamp(index,0,themeCount-1);
    static_cast<Theme&>(settings)=themes[gallery.index];
    gallery.layout(renderer,client);
    syncColors();
}

void Window::configure() {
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

void Window::toggleFullscreen() {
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

void Window::place(Node& tree,Rect area) {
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

void Window::layout() {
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

void Window::draw(HDC print) {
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
            chrome.tab(renderer,settings,slot,tab.title(),i==model.current,tab.focus->remote,tab.unread,tab.options.pinned,tabColors[tab.options.color]);
        }
        std::wstring matchCount;
        if (finding) matchCount=std::to_wstring(hitIndex+1)+L" / "+std::to_wstring(hits.size());
        chrome.draw(renderer,settings,caseMatch,matchCount);
        auto panes=model.tabs[model.current].panes();
        bool zoomed=model.tabs[model.current].options.zoomed;
        if (panes.size()>1 && !zoomed) renderer.fill(content,settings.background==themes[0].background?0x374356:settings.surface(26));
        std::optional<TerminalLink> hover;
        bool inspecting=hasFocus && pressed(VK_CONTROL) && !pressed(VK_SHIFT) && !pressed(VK_MENU);
        for (auto* p:panes) {
            if (p->box.w<=0 || p->box.h<=0) continue;
            renderer.fill(p->box,settings.background);
            if (p==&active() && panes.size()>1 && !zoomed)
                renderer.fill({p->box.x,p->box.y,p->box.w,2*s},settings.accent);
            renderer.paint(p->screen,p->box,settings,p->id==inputPane,p->selection,false,blinkOff && !print);
            if (inspecting && p->box.contains(chrome.pointerX,chrome.pointerY))
                if (auto link=linkAt(*p,int(chrome.pointerX),int(chrome.pointerY))) {
                    hover=std::move(link);
                    for (int y=std::max(0,hover->first.y);y<=std::min(p->screen.lines()-1,hover->last.y);++y) {
                        int from=y==hover->first.y?hover->first.x:0;
                        int to=y==hover->last.y?hover->last.x+1:p->screen.columns();
                        renderer.fill({p->box.x+renderer.gutter+from*renderer.cell,
                            p->box.y+renderer.gutter+(y+1)*renderer.line-s,(to-from)*renderer.cell,s},settings.accent);
                    }
                }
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
        if (hover) {
            status=(hover->web?L"Ctrl + 单击打开网页    ":L"Ctrl + 单击预览    ")+hover->text;
            if (hover->line) status+=L"    第 "+std::to_wstring(hover->line)+L" 行";
        }
        if (status.empty() && !p.pendingDirectory.empty()) status=L"待重试目录 · "+p.pendingDirectory.wstring();
        if (status.empty()) {
            if (auto b=chrome.hit(chrome.pointerX,chrome.pointerY)) status=b->hint+settings.keys.label(b->action,L"    ");
            else if (dragging) status=L"调整分屏比例";
            else if (auto slot=chrome.hoveredTab(renderer);slot && *slot<model.tabs.size()) {
                const auto& tab=model.tabs[*slot];
                status=std::to_wstring(*slot+1)+L"    "+tab.options.prefix()+std::wstring(tab.title());
                if (tab.options.color) status+=L"    ·    "+std::wstring(tabColorNames[tab.options.color]);
                if (!tab.root->pane) status+=L"    ·    "+std::to_wstring(tab.panes().size())+L" 个窗格";
                if (!tab.focus->remote && !tab.focus->directory.empty()) status+=L"    ·    "+tab.focus->directory.wstring();
            }
            else if (!p.session) status=L"会话已结束    Enter 关闭";
            else if (p.screen.offset()) status=L"历史记录    "+std::to_wstring(p.screen.offset())+L" / "+std::to_wstring(p.screen.historySize());
            else if (p.selection) status=L"已选择文字"+settings.keys.label(Copy,L"    ");
            else if (zoomed) status=L"窗格已放大    还原分屏"+settings.keys.label(ZoomPane,L"    ");
            else if (p.remote) status=p.label;
            else status=L"本地    /    "+p.label;
            if (!chrome.hoveredTab(renderer) && !chrome.hit(chrome.pointerX,chrome.pointerY))
                status=model.tabs[model.current].options.prefix()+status;
        }
        chrome.drawStatus(renderer,settings,client,status,start,initialSize,p.screen);
        if (gallery.open) gallery.draw(renderer,client);
        renderer.end(hwnd);
    }
    if (!print) EndPaint(hwnd,&ps);
}

void Window::zoom(int delta) {
    settings.size=delta ? std::clamp(settings.size+delta,10,40) : initialSize;
    configure();
    layout();
}

} // namespace mycmd
