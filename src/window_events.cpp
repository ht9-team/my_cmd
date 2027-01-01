#include "window.hpp"
#include <shellapi.h>
#include "workspace_ui.hpp"
#include <windowsx.h>
#include <imm.h>
#include <stdexcept>
#include <utility>

namespace mycmd {
LRESULT Window::message(UINT msg,WPARAM wp,LPARAM lp) {
    switch (msg) {
    case WM_KEYDOWN: case WM_KEYUP:
        if (wp==VK_CONTROL || wp==VK_SHIFT) {
            redraw();
            POINT pos{};
            if (GetCursorPos(&pos) && WindowFromPoint(pos)==hwnd) {
                ScreenToClient(hwnd,&pos);
                if (client.contains(float(pos.x),float(pos.y)))
                    SendMessageW(hwnd,WM_SETCURSOR,reinterpret_cast<WPARAM>(hwnd),MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
            }
        }
        break;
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
            if (!model.tabs.empty() && pressed(VK_CONTROL) && !pressed(VK_SHIFT) && !pressed(VK_MENU))
                if (auto pane=model.tabs[model.current].root->paneAt(float(pos.x),float(pos.y)))
                    if (linkAt(*pane,pos.x,pos.y)) cursor=IDC_HAND;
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

LRESULT CALLBACK Window::procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp) noexcept {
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

} // namespace mycmd
