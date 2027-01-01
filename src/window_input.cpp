#include "window.hpp"
#include "clipboard.hpp"
#include "keys.hpp"
#include <windowsx.h>
#include <imm.h>
#include <shellapi.h>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace mycmd {
void Window::syncInput() {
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

void Window::redraw() { syncInput(); InvalidateRect(hwnd,nullptr,FALSE); }

POINT Window::imeAnchor() {
    auto& p=active();
    auto [x,y]=p.screen.cursor();
    return {std::lround(p.box.x+renderer.gutter+x*renderer.cell),
            std::lround(p.box.y+renderer.gutter+y*renderer.line)};
}

void Window::positionIme(bool fontChanged) {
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

void Window::runSearch(int direction) {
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

void Window::showSearch(bool open) {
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

void Window::arrow(unsigned vk,bool resize) {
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

void Window::copy(CopyMode mode) try {
    notice(copyTerminalText(hwnd,active(),mode));
} catch (const std::exception& ex) { notice(wide(ex.what())); }

void Window::copyImage() try {
    auto& pane=active();
    auto size=clipboard::copyImage(hwnd,renderer,pane.screen,settings,pane.selection);
    notice(L"已复制图片    "+std::to_wstring(size.cx)+L" × "+std::to_wstring(size.cy));
} catch (const std::exception& ex) { notice(wide(ex.what())); }

void Window::paste(bool image,bool singleLine) try {
    if (!active().session) return notice(L"当前会话已结束");
    auto destination=active().id;
    auto payload=preparePaste(hwnd,active().remote,image,singleLine);
    if (model.tabs.empty() || active().id!=destination || !active().session) return;
    if (!payload.text.empty()) active().send(pasteSequence(utf8(payload.text),active().screen.bracketed));
    if (!payload.feedback.empty()) notice(std::move(payload.feedback));
} catch (const std::exception& ex) { notice(wide(ex.what())); }

bool Window::key(unsigned vk) {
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
    if (ctrl && !alt && vk==VK_F6) { action(shift?NextInGroup:PreviousTab); return true; }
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

void Window::character(wchar_t ch,bool alt) {
    if (ch>=0xd800 && ch<=0xdbff) { high=ch; return; }
    std::wstring str;
    if (high && ch>=0xdc00 && ch<=0xdfff) str+=high;
    high=0;
    str+=ch;
    blinkOff=false;
    active().send((alt ? "\x1b" : "")+utf8(str));
    redraw();
}

Point Window::point(Pane& p,int x,int y) const {
    return {std::clamp(int((x-p.box.x-renderer.gutter)/renderer.cell),0,p.screen.columns()-1),
            std::clamp(int((y-p.box.y-renderer.gutter)/renderer.line),0,p.screen.lines()-1)};
}

std::optional<TerminalLink> Window::linkAt(Pane& pane,int x,int y) const {
    if (selecting || mouseDown || dragging || movingTab || gallery.open || browser.open || finding) return {};
    auto left=pane.box.x+renderer.gutter,top=pane.box.y+renderer.gutter;
    if (x<left || y<top || x>=left+pane.screen.columns()*renderer.cell || y>=top+pane.screen.lines()*renderer.line)
        return {};
    return terminalLink(pane.screen,point(pane,x,y),!pane.remote);
}

void Window::openLink(Pane& pane,const TerminalLink& link) try {
    if (link.web) {
        if (INT_PTR(ShellExecuteW(hwnd,L"open",link.text.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
            notice(L"无法调用默认浏览器");
        return;
    }
    if (pane.remote) return;
    std::filesystem::path path(link.text);
    if (!path.is_absolute()) path=pane.cwd()/path;
    path=path.lexically_normal();
    if (!path.is_absolute() || path.root_name().native().size()!=2) return notice(L"无法定位本地文件");
    files(path,false,link.line);
} catch (const std::exception& e) { notice(wide(e.what())); }

void Window::mouse(UINT msg,int x,int y,WPARAM flags) {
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
        if ((flags&MK_CONTROL) || chrome.pointerY<renderer.bar || y<renderer.bar || tab.dividerAt(chrome.pointerX,chrome.pointerY)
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
    if (left && (flags&MK_CONTROL) && !(flags&MK_SHIFT) && !pressed(VK_MENU)) {
        if (auto pane=model.tabs[model.current].root->paneAt(float(x),float(y)))
            if (auto link=linkAt(*pane,x,y)) return openLink(*pane,*link);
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

void Window::scroll(WPARAM wp,LPARAM lp) {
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

} // namespace mycmd
