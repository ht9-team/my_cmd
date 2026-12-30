#include "actions.hpp"
#include "connect.hpp"
#include "keys.hpp"
#include "renderer.hpp"
#include "session.hpp"
#include <windowsx.h>
#include <dwmapi.h>
#include <imm.h>
#include <cmath>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>

namespace {
std::wstring systemExe(const wchar_t* name) {
    wchar_t dir[MAX_PATH]{};
    GetSystemDirectoryW(dir,MAX_PATH);
    return L"\"" + std::wstring(dir) + L"\\" + name + L"\"";
}
std::wstring nameOf(const std::wstring& command) {
    bool quoted = command.front() == '"';
    auto exe = command.substr(quoted,command.find(quoted?L'"':L' ',quoted)-quoted);
    return std::filesystem::path(exe).stem().wstring();
}
struct Pane {
    UINT_PTR id;
    Rect box;
    std::wstring label;
    Screen screen;
    std::unique_ptr<Session> session;
    std::optional<Selection> selection;

    Pane(HWND hwnd,UINT_PTR key,const std::wstring& command,int width,int height,int limit)
        : id(key), label(nameOf(command)), screen(width,height,limit),
          session(std::make_unique<Session>(hwnd,id,command,width,height)) {}
    const std::wstring& title() const { return screen.title.empty() ? label : screen.title; }
    void send(std::string bytes) {
        if (!session) return;
        screen.scrollView(-screen.offset());
        selection.reset();
        session->send(std::move(bytes));
    }
};
struct Node {
    std::unique_ptr<Pane> pane;
    std::unique_ptr<Node> first, second;
    bool stacked = false;
    explicit Node(std::unique_ptr<Pane> p) : pane(std::move(p)) {}
    Node(std::unique_ptr<Node> a,std::unique_ptr<Node> b,bool vertical)
        : first(std::move(a)),second(std::move(b)),stacked(vertical) {}
    void leaves(std::vector<Pane*>& list) const {
        if (pane) list.push_back(pane.get());
        else { first->leaves(list); second->leaves(list); }
    }
};
using Tree = std::unique_ptr<Node>;
Tree* locate(Tree& root,Pane* pane) {
    if (root->pane) return root->pane.get()==pane ? &root : nullptr;
    if (auto match = locate(root->first,pane)) return match;
    return locate(root->second,pane);
}
bool removeLeaf(Tree& root,Pane* pane) {
    if (root->pane) {
        if (root->pane.get()!=pane) return false;
        root.reset();
        return true;
    }
    if (!removeLeaf(root->first,pane) && !removeLeaf(root->second,pane)) return false;
    if (!root->first || !root->second) {
        auto sibling = std::move(root->first ? root->first : root->second);
        root = std::move(sibling);
    }
    return true;
}
struct Tab {
    Tree root;
    Pane* focus;
    std::vector<Pane*> panes() const {
        std::vector<Pane*> out;
        root->leaves(out);
        return out;
    }
};
constexpr wchar_t ClassName[] = L"MyCmdWindow";
bool pressed(int key) { return (GetKeyState(key)&0x8000)!=0; }

class Window {
    Settings settings;
    Renderer renderer;
    HWND hwnd = nullptr;
    std::vector<Tab> tabs;
    size_t current=0;
    UINT_PTR counter=0;
    Rect client, content;
    float tabWidth=0;
    size_t firstVisible=0, visible=0;
    int initialSize;
    wchar_t high=0;
    bool selecting=false, mouseDown=false;
    int wheel=0;
    Pane& active() { return *tabs[current].focus; }
    int cols(Rect r) const { return std::max(2,int((r.w-2*renderer.gutter)/renderer.cell)); }
    int rows(Rect r) const { return std::max(1,int((r.h-2*renderer.gutter)/renderer.line)); }
    void redraw() { InvalidateRect(hwnd,nullptr,FALSE); }
    void positionIme() {
        if (tabs.empty()) return;
        auto& p=active();
        auto [x,y]=p.screen.cursor();
        HIMC ctx=ImmGetContext(hwnd);
        if (!ctx) return;
        COMPOSITIONFORM form{};
        form.dwStyle=CFS_POINT;
        form.ptCurrentPos={LONG(p.box.x+renderer.gutter+x*renderer.cell),
                           LONG(p.box.y+renderer.gutter+y*renderer.line)};
        ImmSetCompositionWindow(ctx,&form);
        CANDIDATEFORM cand{};
        cand.dwStyle=CFS_CANDIDATEPOS;
        cand.ptCurrentPos={form.ptCurrentPos.x,form.ptCurrentPos.y+LONG(renderer.line)};
        ImmSetCandidateWindow(ctx,&cand);
        ImmReleaseContext(hwnd,ctx);
    }
    void caption() {
        if (tabs.empty()) return;
        std::wstring s=active().title()+L"  —  My Cmd";
        if (tabs.size()>1) s+=L"  ["+std::to_wstring(current+1)+L"/"+std::to_wstring(tabs.size())+L"]";
        auto count=tabs[current].panes().size();
        if (count>1) s+=L"  ("+std::to_wstring(count)+L")";
        SetWindowTextW(hwnd,s.c_str());
    }
    void place(Node& tree,Rect area) {
        if (tree.pane) {
            Pane& p=*tree.pane;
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
        if (tree.stacked) {
            a.h=b.h=std::max(0.f,(area.h-2)/2);
            b.y+=a.h+2;
        } else {
            a.w=b.w=std::max(0.f,(area.w-2)/2);
            b.x+=a.w+2;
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
        content={0,bar,client.w,std::max(1.f,client.h-bar)};
        if (tabs.empty()) return;
        float space=std::max(1.f,client.w-2*bar);
        visible=std::min(tabs.size(),std::max<size_t>(1,size_t(space/(105*renderer.scale))));
        firstVisible=std::min(firstVisible,tabs.size()-visible);
        if (current<firstVisible) firstVisible=current;
        if (current>=firstVisible+visible) firstVisible=current-visible+1;
        tabWidth=std::min(212*renderer.scale,space/visible);
        place(*tabs[current].root,content);
        caption();
        positionIme();
        redraw();
    }
    void focus(size_t index,Pane* p=nullptr) {
        if (GetCapture()==hwnd) ReleaseCapture();
        selecting=mouseDown=false;
        high=0;
        current=index;
        if (p) tabs[index].focus=p;
        layout();
    }
    Tree createPane(std::wstring command,Rect area) {
        if (command.empty()) command=settings.shell;
        if (command.empty()) command=systemExe(L"cmd.exe");
        auto pane=std::make_unique<Pane>(hwnd,++counter,command,cols(area),rows(area),settings.history);
        return std::make_unique<Node>(std::move(pane));
    }
    void newTab(const std::wstring& command={}) {
        auto tree=createPane(command,content);
        auto pane=tree->pane.get();
        tabs.push_back({std::move(tree),pane});
        focus(tabs.size()-1);
    }
    void openRemote(const Remote& remote) {
        auto tools=appDirectory()/L"tools";
        if (!std::filesystem::is_regular_file(tools/(remote.sftp?L"psftp.exe":L"plink.exe")))
            throw std::runtime_error("缺少便携包中的 tools 目录，请解压完整压缩包。");
        newTab(remote.command(tools));
        active().label=remote.label();
        caption();
    }
    void split(bool stacked) {
        Rect area=active().box;
        if (tabs[current].panes().size()>=16 || (stacked ? rows(area)<8 : cols(area)<28)) {
            MessageBeep(MB_ICONINFORMATION);
            return;
        }
        if (stacked) area.h=(area.h-2)/2;
        else area.w=(area.w-2)/2;
        auto child=createPane({},area);
        auto pane=child->pane.get();
        auto slot=locate(tabs[current].root,&active());
        *slot=std::make_unique<Node>(std::move(*slot),std::move(child),stacked);
        focus(current,pane);
    }
    void closeTab(size_t index) {
        tabs.erase(tabs.begin()+index);
        if (tabs.empty()) { DestroyWindow(hwnd); return; }
        if (index<current || current==tabs.size()) --current;
        focus(current);
    }
    void closePane(size_t index,Pane* p) {
        auto& tab=tabs[index];
        if (tab.root->pane) return closeTab(index);
        bool change=tab.focus==p;
        removeLeaf(tab.root,p);
        if (change) tab.focus=tab.panes().front();
        focus(current);
    }
    void output(UINT_PTR id) {
        for (size_t i=0;i<tabs.size();++i) {
            for (auto* pane:tabs[i].panes()) {
                if (pane->id!=id || !pane->session) continue;
                auto data=pane->session->read();
                auto& screen=pane->screen;
                auto old=screen.title;
                pane->session->send(screen.feed(data.bytes));
                if (data.exitCode) {
                    if (*data.exitCode==0) return closePane(i,pane);
                    pane->session.reset();
                    screen.feed("\r\n\x1b[0m[Process exited: "+std::to_string(*data.exitCode)+
                                ". Press Enter to close.]\r\n");
                }
                if (screen.title!=old) { caption(); redraw(); }
                if (i==current) redraw();
                return;
            }
        }
    }
    void draw() {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd,&ps);
        if (!tabs.empty() && !IsIconic(hwnd)) {
            renderer.begin(hwnd,settings.background);
            float s=renderer.scale,bar=renderer.bar;
            renderer.fill({0,0,client.w,bar},0x0B1019);
            for (size_t t=0;t<visible;++t) {
                size_t i=firstVisible+t;
                float start=tabWidth*t;
                uint32_t ink=i==current?0xEDF3FA:0x97A6BC;
                if (i==current) {
                    renderer.fill({start,0,tabWidth,bar},0x1D2939);
                    renderer.fill({start,bar-2*s,tabWidth,2*s},settings.accent);
                }
                renderer.text(tabs[i].focus->title(),{start+14*s,0,tabWidth-48*s,bar},ink);
                renderer.text(L"×",{start+tabWidth-22*s,0,20*s,bar},ink);
            }
            float x=visible*tabWidth;
            renderer.text(L"＋",{x+12*s,0,22*s,bar},0xD7E0EE);
            renderer.text(L"⌄",{x+bar+12*s,0,20*s,bar},0xD7E0EE);
            auto panes=tabs[current].panes();
            if (panes.size()>1) renderer.fill(content,0x374356);
            for (auto* p:panes) {
                if (p->box.w<=0 || p->box.h<=0) continue;
                renderer.fill(p->box,settings.background);
                if (p==&active() && panes.size()>1)
                    renderer.fill({p->box.x,p->box.y,p->box.w,2*s},settings.accent);
                renderer.paint(p->screen,p->box,settings,p==&active() && GetFocus()==hwnd,p->selection);
            }
            renderer.end(hwnd);
        }
        EndPaint(hwnd,&ps);
    }
    void copy() {
        auto& p=active();
        if (!p.selection) return;
        auto text=p.screen.selection(p.selection->start,p.selection->end);
        if (text.empty() || !OpenClipboard(hwnd)) return;
        auto n=(text.size()+1)*sizeof(wchar_t);
        auto block=GlobalAlloc(GMEM_MOVEABLE,n);
        if (auto dest=GlobalLock(block)) {
            std::memcpy(dest,text.c_str(),n);
            GlobalUnlock(block);
            EmptyClipboard();
            if (SetClipboardData(CF_UNICODETEXT,block)) block=nullptr;
        }
        if (block) GlobalFree(block);
        CloseClipboard();
        p.selection.reset();
        redraw();
    }
    void paste() {
        if (!OpenClipboard(hwnd)) return;
        auto block=GetClipboardData(CF_UNICODETEXT);
        std::wstring text;
        if (auto ptr=static_cast<const wchar_t*>(GlobalLock(block))) {
            auto count=GlobalSize(block)/sizeof(wchar_t);
            text.assign(ptr,std::find(ptr,ptr+count,L'\0'));
            GlobalUnlock(block);
        }
        CloseClipboard();
        if (text.empty()) return;
        if (text.find_first_of(L"\r\n")!=text.npos && MessageBoxW(hwnd,
            L"粘贴内容包含换行，可能立即执行多条命令。继续粘贴？",L"My Cmd",
            MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        if (!tabs.empty()) active().send(pasteSequence(utf8(text),active().screen.bracketed));
        redraw();
    }
    void action(unsigned id) {
        if (tabs.empty()) return;
        try {
            if (id>=ProfileBase && id-ProfileBase<settings.profiles.size())
                return openRemote(settings.profiles[id-ProfileBase]);
            switch (id) {
            case Ssh: case Sftp:
                if (auto remote=connectDialog(hwnd,settings.profiles,id==Sftp); remote && IsWindow(hwnd))
                    openRemote(*remote);
                break;
            case NewTab: newTab(); break;
            case Cmd: newTab(systemExe(L"cmd.exe")); break;
            case PowerShell: newTab(systemExe(L"WindowsPowerShell\\v1.0\\powershell.exe")+L" -NoLogo"); break;
            case Pwsh: newTab(L"pwsh.exe -NoLogo"); break;
            case Wsl: newTab(systemExe(L"wsl.exe")); break;
            case Right: split(false); break;
            case Below: split(true); break;
            case NextPane: {
                auto panes=tabs[current].panes();
                size_t i=std::find(panes.begin(),panes.end(),&active())-panes.begin();
                focus(current,panes[(i+1)%panes.size()]);
                break;
            }
            case ClosePane: closePane(current,&active()); break;
            case CloseTab: closeTab(current); break;
            case SelectScreen: {
                const auto& screen=active().screen;
                active().selection=Selection{{0,0},{screen.columns()-1,screen.lines()-1}};
                redraw();
                break;
            }
            case Copy: copy(); break;
            case Paste: paste(); break;
            }
        } catch (const std::exception& ex) {
            MessageBoxW(hwnd,wide(ex.what()).c_str(),L"My Cmd · 无法打开会话",MB_ICONERROR);
        }
    }
    void menu(int x,int y) {
        auto popup=CreatePopupMenu();
        auto add=[&](unsigned id,const wchar_t* name) { AppendMenuW(popup,MF_STRING,id,name); };
        add(Cmd,L"命令提示符");
        add(PowerShell,L"Windows PowerShell");
        add(Pwsh,L"PowerShell 7 (pwsh)");
        add(Wsl,L"WSL");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(Ssh,L"SSH 连接…\tCtrl+Shift+S");
        add(Sftp,L"SFTP 连接…");
        for (size_t i=0;i<settings.profiles.size();++i)
            add(ProfileBase+unsigned(i),settings.profiles[i].label().c_str());
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(NewTab,L"新建标签页\tCtrl+Shift+T");
        add(Right,L"向右分屏\tCtrl+Shift+D");
        add(Below,L"向下分屏\tCtrl+Shift+E");
        add(NextPane,L"切换窗格\tCtrl+Shift+P");
        add(ClosePane,L"关闭窗格\tCtrl+Shift+W");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(SelectScreen,L"选择当前屏幕\tCtrl+Shift+A");
        add(Copy,L"复制\tCtrl+Shift+C");
        add(Paste,L"粘贴\tCtrl+Shift+V");
        POINT pt{x,y};
        ClientToScreen(hwnd,&pt);
        auto id=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,nullptr);
        DestroyMenu(popup);
        if (id) action(id);
    }
    void zoom(int delta) {
        settings.size=delta ? std::clamp(settings.size+delta,10,40) : initialSize;
        renderer.configure(settings,GetDpiForWindow(hwnd));
        layout();
    }
    bool key(unsigned vk) {
        if (tabs.empty() || vk==VK_PROCESSKEY || vk==VK_PACKET) return false;
        bool ctrl=pressed(VK_CONTROL), shift=pressed(VK_SHIFT), alt=pressed(VK_MENU);
        if (ctrl && !alt) {
            if (vk==VK_TAB) {
                focus((current+(shift?tabs.size()-1:1))%tabs.size());
                return true;
            }
            if (vk==VK_OEM_PLUS || vk==VK_ADD) { zoom(1); return true; }
            if (vk==VK_OEM_MINUS || vk==VK_SUBTRACT) { zoom(-1); return true; }
            if (vk=='0') { zoom(0); return true; }
            if (shift) {
                switch (vk) {
                case 'S': action(Ssh); return true;
                case 'T': action(NewTab); return true;
                case 'D': action(Right); return true;
                case 'E': action(Below); return true;
                case 'P': action(NextPane); return true;
                case 'W': action(ClosePane); return true;
                case 'A': action(SelectScreen); return true;
                case 'C': action(Copy); return true;
                case 'V': action(Paste); return true;
                }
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
        active().send((alt ? "\x1b" : "")+utf8(str));
        redraw();
    }
    Point point(Pane& p,int x,int y) const {
        return {std::clamp(int((x-p.box.x-renderer.gutter)/renderer.cell),0,p.screen.columns()-1),
                std::clamp(int((y-p.box.y-renderer.gutter)/renderer.line),0,p.screen.lines()-1)};
    }
    void mouse(UINT msg,int x,int y,WPARAM flags) {
        bool left=msg==WM_LBUTTONDOWN, right=msg==WM_RBUTTONDOWN;
        if (left || right || msg==WM_MBUTTONDOWN) {
            if (y<renderer.bar) {
                if (right) return menu(x,y);
                if (x>=0 && x<visible*tabWidth) {
                    size_t slot=size_t(x/tabWidth);
                    if (msg==WM_MBUTTONDOWN || x>(slot+1)*tabWidth-30*renderer.scale)
                        closeTab(firstVisible+slot);
                    else focus(firstVisible+slot);
                } else if (x<visible*tabWidth+renderer.bar) action(NewTab);
                else menu(x,y);
                return;
            }
            for (Pane* p:tabs[current].panes()) if (p->box.contains(float(x),float(y))) {
                if (p!=&active()) focus(current,p);
                break;
            }
        }
        auto& p=active();
        if (!selecting && !mouseDown && msg==WM_MOUSEMOVE && !p.box.contains(float(x),float(y))) return;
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
        if (right) { if (p.selection) copy(); else paste(); return; }
        if (left) {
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
                else if (settings.copyOnSelect) copy();
            }
            redraw();
        }
    }
    void scroll(WPARAM wp,LPARAM lp) {
        wheel+=GET_WHEEL_DELTA_WPARAM(wp);
        int steps=wheel/WHEEL_DELTA;
        wheel%=WHEEL_DELTA;
        if (!steps) return;
        if (wp&MK_CONTROL) return zoom(steps);
        auto& p=active();
        if (p.screen.mouseMode && !(wp&MK_SHIFT)) {
            POINT pos{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd,&pos);
            auto [x,y]=point(p,pos.x,pos.y);
            for (int i=0;i<std::abs(steps);++i)
                p.send(mouseSequence(steps>0?64:65,x,y,false,p.screen.mouseSgr));
        } else {
            p.selection.reset();
            p.screen.scrollView(steps*3);
            redraw();
        }
    }
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_PAINT: draw(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: if (wp!=SIZE_MINIMIZED) layout(); return 0;
        case WM_DPICHANGED: {
            auto rc=*reinterpret_cast<RECT*>(lp);
            renderer.configure(settings,HIWORD(wp));
            SetWindowPos(hwnd,nullptr,rc.left,rc.top,rc.right-rc.left,rc.bottom-rc.top,SWP_NOZORDER|SWP_NOACTIVATE);
            layout();
            return 0;
        }
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={350,220}; return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS: redraw(); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp)==HTCLIENT) {
                POINT pos{};
                GetCursorPos(&pos);
                ScreenToClient(hwnd,&pos);
                SetCursor(LoadCursorW(nullptr,pos.y<renderer.bar?IDC_ARROW:IDC_IBEAM));
                return TRUE;
            }
            break;
        case WM_IME_STARTCOMPOSITION: positionIme(); break;
        case WM_CAPTURECHANGED: selecting=mouseDown=false; return 0;
        case WM_DESTROY: tabs.clear(); PostQuitMessage(0); return 0;
        case OutputReady: output(wp); return 0;
        }
        if (!tabs.empty()) {
            switch (msg) {
            case WM_COMMAND: action(LOWORD(wp)); return 0;
            case WM_CHAR: case WM_SYSCHAR: character(wchar_t(wp),msg==WM_SYSCHAR); return 0;
            case WM_MOUSEWHEEL: scroll(wp,lp); return 0;
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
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
    int run(HINSTANCE instance,int show,std::wstring command) {
        WNDCLASSEXW wc{sizeof(wc)};
        wc.hInstance=instance;
        wc.lpfnWndProc=procedure;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
        wc.lpszClassName=ClassName;
        if (!RegisterClassExW(&wc)) throw std::runtime_error("Could not register window");
        UINT dpi=GetDpiForSystem();
        if (!CreateWindowExW(0,ClassName,L"My Cmd",WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT,CW_USEDEFAULT,std::min(MulDiv(1050,dpi,96),GetSystemMetrics(SM_CXSCREEN)),
            std::min(MulDiv(690,dpi,96),GetSystemMetrics(SM_CYSCREEN)),nullptr,nullptr,instance,this))
            throw std::runtime_error("Could not create window");
        BOOL dark=TRUE;
        DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
        renderer.configure(settings,GetDpiForWindow(hwnd));
        layout();
        if (command.starts_with(L"--ssh ") || command.starts_with(L"--sftp ")) {
            bool sftp=command.starts_with(L"--sftp ");
            auto target=command.substr(sftp?7:6);
            if (target.size()>=2 && target.front()==L'"' && target.back()==L'"') target=target.substr(1,target.size()-2);
            openRemote(parseRemote(target,sftp,settings.profiles));
        } else {
            if (command.starts_with(L"-- ")) command.erase(0,3);
            newTab(command==L"--ssh" || command==L"--sftp"?L"":command);
            if (command==L"--ssh" || command==L"--sftp") PostMessageW(hwnd,WM_COMMAND,command==L"--ssh"?Ssh:Sftp,0);
        }
        ShowWindow(hwnd,show);
        UpdateWindow(hwnd);
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) {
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
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        exposeBundledTools();
        auto config=loadSettings(appDirectory()/L"settings.toml");
        return Window(std::move(config)).run(instance,show,command);
    } catch (const std::exception& ex) {
        MessageBoxW(nullptr,wide(ex.what()).c_str(),L"My Cmd · 启动失败",MB_ICONERROR);
        return 1;
    }
}
