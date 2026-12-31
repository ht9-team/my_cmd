#include "actions.hpp"
#include "connect.hpp"
#include "preferences.hpp"
#include "chrome.hpp"
#include "gallery.hpp"
#include "browser.hpp"
#include "clipboard.hpp"
#include "dialogs.h"
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <deque>
#include <objbase.h>
#include "keys.hpp"
#include "renderer.hpp"
#include "session.hpp"
#include "workspace.hpp"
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
std::wstring systemExe(const wchar_t* name) {
    wchar_t dir[MAX_PATH]{};
    GetSystemDirectoryW(dir,MAX_PATH);
    return L"\"" + std::wstring(dir) + L"\\" + name + L"\"";
}
std::wstring defaultCmd() {
    return systemExe(L"cmd.exe")+LR"( /D /K start "" /B /WAIT "%MY_CMD_EXE%" --init-cmd)";
}
std::wstring nameOf(const std::wstring& command) {
    bool quoted = command.front() == '"';
    auto exe = command.substr(quoted,command.find(quoted?L'"':L' ',quoted)-quoted);
    return std::filesystem::path(exe).stem().wstring();
}
constexpr UINT SaveWindowMessage=WM_APP+2;
std::wstring powerShell(bool modern,std::wstring exe={},bool noProfile=false) {
    // FileSystem provider locations in PowerShell do not normally update the Win32 working directory.
    if (exe.empty()) exe=modern?L"pwsh.exe":systemExe(L"WindowsPowerShell\\v1.0\\powershell.exe");
    if (noProfile) exe+=L" -NoProfile";
    return exe+LR"ps( -NoLogo -NoExit -Command "$global:MyCmdPrompt = $function:prompt; function global:prompt { if ($PWD.Provider.Name -eq 'FileSystem') { [Environment]::CurrentDirectory = $PWD.ProviderPath }; & $global:MyCmdPrompt }")ps";
}
ShellKind shellKind(const std::wstring& name) {
    if (!_wcsicmp(name.c_str(),L"cmd")) return ShellKind::cmd;
    if (!_wcsicmp(name.c_str(),L"powershell")) return ShellKind::powershell;
    if (!_wcsicmp(name.c_str(),L"pwsh")) return ShellKind::pwsh;
    if (!_wcsicmp(name.c_str(),L"wsl")) return ShellKind::wsl;
    return ShellKind::fallback;
}

std::wstring interactiveShell(const std::wstring& command) {
    int count=0;
    auto args=CommandLineToArgvW(command.c_str(),&count);
    if (!args) return command;
    struct Args { LPWSTR* data; ~Args() { LocalFree(data); } } cleanup{args};
    if (!count) return command;
    std::filesystem::path path(args[0]);
    auto kind=shellKind(path.stem().wstring());
    if ((kind!=ShellKind::powershell && kind!=ShellKind::pwsh) ||
        (path.has_extension() && _wcsicmp(path.extension().c_str(),L".exe"))) return command;
    bool clean=false;
    for (int i=1;i<count;++i) {
        if (!_wcsicmp(args[i],L"-NoProfile")) clean=true;
        else if (_wcsicmp(args[i],L"-NoLogo") && _wcsicmp(args[i],L"-NoExit")) return command;
    }
    // Only interactive switches are eligible. Never rewrite scripts or -Command.
    return powerShell(kind==ShellKind::pwsh,path.has_parent_path()?L"\""+path.wstring()+L"\"":L"",clean);
}

struct Pane {
    UINT_PTR id;
    Rect box;
    std::wstring label;
    Screen screen;
    std::unique_ptr<Session> session;
    std::optional<Selection> selection;
    bool remote=false;
    ShellKind kind;
    std::filesystem::path directory,pendingDirectory;
    const std::filesystem::path& cwd() {
        if (!remote && session && kind!=ShellKind::fallback && kind!=ShellKind::wsl) {
            auto live=session->workingDirectory();
            if (!live.empty() && std::filesystem::path(live).is_absolute()) directory=live;
        }
        return directory;
    }

    Pane(HWND hwnd,UINT_PTR key,const std::wstring& command,int width,int height,int limit,const std::filesystem::path& start)
        : id(key), label(nameOf(command)), screen(width,height,limit),
          session(std::make_unique<Session>(hwnd,id,command,width,height,start.wstring())),
          kind(shellKind(label)),directory(start) {}
    const std::wstring& title() const { return screen.title.empty() ? label : screen.title; }
    std::wstring_view tabTitle() const {
        if (remote || screen.title.empty()) return label;
        std::wstring_view value=screen.title;
        for (std::wstring_view prefix:{L"Administrator: ",L"管理员: ",L"管理员： "})
            if (value.starts_with(prefix)) { value.remove_prefix(prefix.size()); break; }
        if (value.size()>3 && value[1]==L':' && value.ends_with(L".exe")) return label;
        return value;
    }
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
    float ratio=0.5f;
    Rect bounds,divider;
    Pane* findPane(UINT_PTR key) const {
        if (pane) return pane->id==key?pane.get():nullptr;
        if (auto match=first->findPane(key)) return match;
        return second->findPane(key);
    }
    Node* barAt(float x,float y) {
        if (pane || !bounds.contains(x,y)) return nullptr;
        if (divider.contains(x,y)) return this;
        if (auto node=first->barAt(x,y)) return node;
        return second->barAt(x,y);
    }
    Node* ancestor(Pane* child,bool vertical) {
        if (pane) return nullptr;
        std::vector<Pane*> list;
        first->leaves(list);
        auto& branch=std::find(list.begin(),list.end(),child)!=list.end()?first:second;
        if (auto node=branch->ancestor(child,vertical)) return node;
        return stacked==vertical?this:nullptr;
    }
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
    TabOptions options;
    bool unread=false;
    std::wstring_view title() const {
        return options.name.empty()?focus->tabTitle():std::wstring_view(options.name);
    }
    Node* dividerAt(float x,float y) const {
        return options.zoomed?nullptr:root->barAt(x,y);
    }
    std::vector<Pane*> panes() const {
        std::vector<Pane*> out;
        root->leaves(out);
        return out;
    }
};
constexpr wchar_t ClassName[] = L"MyCmdWindow";
bool pressed(int key) { return (GetKeyState(key)&0x8000)!=0; }

struct Totals { size_t saved=0,failed=0; };
Totals saveOpenWindows() {
    Totals totals;
    EnumWindows([](HWND window,LPARAM data)->BOOL {
        wchar_t name[80]{};
        if (GetClassNameW(window,name,80) && std::wstring_view(name)==ClassName) {
            auto& results=*reinterpret_cast<Totals*>(data);
            DWORD_PTR value=0;
            if (SendMessageTimeoutW(window,SaveWindowMessage,0,0,SMTO_ABORTIFHUNG,2000,&value) && value)
                ++results.saved;
            else ++results.failed;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&totals));
    return totals;
}
void captureBundle(const std::filesystem::path& path,bool overwrite) {
    auto totals=saveOpenWindows();
    if (totals.failed) throw std::runtime_error("部分窗口未保存，请重试");
    exportBundle(std::filesystem::absolute(path),totals.saved,overwrite);
}
std::filesystem::path fileArgument(std::wstring name) {
    if (name.size()>=2 && name.front()==L'"' && name.back()==L'"') name=name.substr(1,name.size()-2);
    if (name.empty() || name.find(L'"')!=name.npos) throw std::runtime_error("请选择工作区文件");
    return std::filesystem::absolute(name);
}
bool anotherWindow(HWND current) {
    HWND other=nullptr;
    while ((other=FindWindowExW(nullptr,other,ClassName,nullptr))!=nullptr)
        if (other!=current) return true;
    return false;
}

class Window {
    Settings settings;
    Renderer renderer;
    HWND hwnd = nullptr;
    std::vector<Tab> tabs;
    std::deque<SavedTab> closedTabs;
    size_t current=0;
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
    unsigned clickCount=0;
    DWORD lastClick=0;
    Point lastPoint;
    void notice(std::wstring text) {
        feedback=std::move(text);
        SetTimer(hwnd,1,1900,nullptr);
        redraw();
    }
    int initialSize;
    wchar_t high=0;
    UINT_PTR inputPane=0;
    bool hasFocus=false,composing=false,blinkTimer=false,blinkOff=false;
    bool selecting=false, mouseDown=false;
    int wheel=0;
    Pane& active() { return *tabs[current].focus; }
    int cols(Rect r) const { return std::max(2,int((r.w-2*renderer.gutter)/renderer.cell)); }
    int rows(Rect r) const { return std::max(1,int((r.h-2*renderer.gutter)/renderer.line)); }
    void syncInput() {
        auto next=hasFocus && !tabs.empty() && !browser.open && !gallery.open && !finding &&
            !IsIconic(hwnd)?active().id:UINT_PTR{};
        if (next!=inputPane) {
            if (inputPane) for (auto& tab:tabs) {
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
        if (tabs.empty() || browser.open || gallery.open || finding) return;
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
        if (tabs.empty()) return;
        std::wstring s=(browser.open?browser.title():active().title())+L"  —  My Cmd";
        auto& options=tabs[current].options;
        if (!browser.open && !options.name.empty()) s=options.name+L"  ·  "+s;
        if (tabs.size()>1) s+=L"  ["+std::to_wstring(current+1)+L"/"+std::to_wstring(tabs.size())+L"]";
        auto count=tabs[current].panes().size();
        if (count>1) s+=L"  ("+std::to_wstring(count)+L")";
        if (options.zoomed && !browser.open) s+=L"  ·  窗格已放大";
        SetWindowTextW(hwnd,s.c_str());
    }
    void runSearch(int direction=0) {
        if (!finding || tabs.empty()) return;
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
        if (!searchEdit || tabs.empty()) return;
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
        browser.attach(hwnd);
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
            notice(std::wstring(L"Theme    ")+settings.name);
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
            if (tabs[current].options.zoomed) return notice(L"请先按 Ctrl+Alt+Z 还原分屏");
            if (auto parent=tabs[current].root->ancestor(&active(),vertical)) {
                parent->ratio=std::clamp(parent->ratio+sign*0.05f,0.1f,0.9f);
                layout();
            }
            return;
        }
        auto center=[&](Pane& pane) {
            // Use the split tree geometry even while a pane fills the window.
            auto a=(*locate(tabs[current].root,&pane))->bounds;
            return std::pair{a.x+a.w/2,a.y+a.h/2};
        };
        auto [x,y]=center(active());
        Pane* best=nullptr;
        float distance=1e9f;
        for (auto p:tabs[current].panes()) {
            auto [px,py]=center(*p);
            float delta=(vertical?py-y:px-x)*sign;
            float off=std::abs(vertical?px-x:py-y);
            if (delta>0 && delta+off*2<distance) { distance=delta+off*2; best=p; }
        }
        if (best) focus(current,best);
    }
    void place(Node& tree,Rect area) {
        tree.bounds=area;
        if (tree.pane) {
            Pane& p=*tree.pane;
            if (tabs[current].options.zoomed) {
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
        if (tabs.empty()) return;
        chrome.layout(renderer,client.w,current,tabs.size(),finding);
        if (gallery.open) gallery.layout(renderer,client);
        if (finding) {
            auto e=chrome.editor;
            MoveWindow(searchEdit,int(e.x),int(e.y+renderer.scale),int(e.w),int(e.h),TRUE);
        }
        place(*tabs[current].root,content);
        if (finding) runSearch();
        caption();
        positionIme();
        redraw();
    }
    void focus(size_t index,Pane* p=nullptr) {
        if (GetCapture()==hwnd) ReleaseCapture();
        selecting=mouseDown=false;
        high=0;
        current=index;
        tabs[index].unread=false;
        if (p) tabs[index].focus=p;
        layout();
    }
    void snapshotNode(const Node& node,Pane* selected,std::vector<SavedNode>& out) {
        auto& entry=out.emplace_back();
        if (node.pane) {
            entry.focused=node.pane.get()==selected;
            entry.shell=node.pane->remote?ShellKind::remote:node.pane->kind;
            const auto& live=node.pane->cwd();
            auto& pending=node.pane->pendingDirectory;
            if (!pending.empty() && !_wcsicmp(live.c_str(),pending.c_str())) pending.clear();
            entry.directory=pending.empty()?live:pending;
        } else {
            entry.split=node.stacked?2:1;
            entry.ratio=node.ratio;
            snapshotNode(*node.first,selected,out);
            snapshotNode(*node.second,selected,out);
        }
    }
    SavedTab snapshotTab(const Tab& tab) {
        SavedTab result;
        result.options=tab.options;
        snapshotNode(*tab.root,tab.focus,result.nodes);
        return result;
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
        if (endingSession || !workspace.enabled() || tabs.empty()) return false;
        Snapshot saved;
        saved.current=int(current);
        WINDOWPLACEMENT state{sizeof(state)};
        if (fullscreen) state=placement;
        else GetWindowPlacement(hwnd,&state);
        saved.normal=state.rcNormalPosition;
        saved.maximized=state.showCmd==SW_SHOWMAXIMIZED;
        for (auto& tab:tabs) saved.tabs.push_back(snapshotTab(tab));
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
    void workspaceDialog(bool save) {
        auto folder=workspaceFolder();
        std::wstring name(32768,0);
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd;
        dialog.lpstrFile=name.data();
        dialog.nMaxFile=DWORD(name.size());
        dialog.lpstrFilter=L"My Cmd 工作区 (*.toml)\0*.toml\0";
        dialog.lpstrDefExt=L"toml";
        dialog.lpstrInitialDir=folder.c_str();
        dialog.lpstrTitle=save?L"将全部窗口另存为工作区":L"在新窗口中打开工作区";
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|
            (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return;
        if (save) {
            captureBundle(name.c_str(),true);
            notice(L"已将全部窗口保存到工作区");
        } else {
            auto windows=readBundle(name.c_str());
            launchBundle(name.c_str(),0,windows.size());
            notice(L"正在打开工作区，共 "+std::to_wstring(windows.size())+L" 个窗口");
        }
    }
    Tree rebuild(const std::vector<SavedNode>& nodes,size_t& i,Pane*& selected,bool& fallback) {
        const auto& item=nodes.at(i++);
        if (item.split) {
            auto first=rebuild(nodes,i,selected,fallback);
            auto second=rebuild(nodes,i,selected,fallback);
            auto root=std::make_unique<Node>(std::move(first),std::move(second),item.split==2);
            root->ratio=item.ratio;
            return root;
        }
        auto directory=item.directory;
        std::error_code ec;
        if (directory.native().find(L'\0')!=std::wstring::npos || !directory.is_absolute() || !std::filesystem::is_directory(directory,ec)) {
            directory=std::filesystem::current_path();
            fallback=true;
        }
        std::wstring command=defaultCmd();
        if (item.shell==ShellKind::powershell) command=powerShell(false);
        else if (item.shell==ShellKind::pwsh) command=powerShell(true);
        else if (item.shell==ShellKind::wsl) command=systemExe(L"wsl.exe");
        else if (item.shell==ShellKind::remote || item.shell==ShellKind::fallback) fallback=true;
        Tree tree;
        try { tree=createPane(command,content,directory); }
        catch (const std::exception&) {
            fallback=true;
            try { tree=createPane(defaultCmd(),content,directory); }
            catch (const std::exception&) { tree=createPane(defaultCmd(),content); }
        }
        if (tree->pane->directory!=item.directory && item.directory.is_absolute() &&
            item.directory.native().find(L'\0')==std::wstring::npos)
            tree->pane->pendingDirectory=item.directory;
        if (item.focused || !selected) selected=tree->pane.get();
        return tree;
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
        for (auto& saved:state.tabs) {
            size_t i=0;
            Pane* selected=nullptr;
            auto tree=rebuild(saved.nodes,i,selected,fallback);
            tabs.push_back({std::move(tree),selected,saved.options});
        }
        focus(size_t(state.current));
        notice(state.recovered?L"已从备份恢复窗口":fallback?L"已恢复布局，部分目录或程序已回退至本地终端":L"已恢复窗口和工作目录");
    }
    Tree createPane(std::wstring command,Rect area,std::filesystem::path start={}) {
        if (start.empty()) start=std::filesystem::current_path();
        if (command.empty()) command=settings.shell;
        if (command.empty()) command=defaultCmd();
        command=interactiveShell(command);
        auto pane=std::make_unique<Pane>(hwnd,++counter,command,cols(area),rows(area),settings.history,start);
        return std::make_unique<Node>(std::move(pane));
    }
    size_t paneCount() const {
        size_t count=0;
        for (auto& tab:tabs) count+=tab.panes().size();
        return count;
    }
    void newTab(const std::wstring& command={},const std::filesystem::path& start={}) {
        if (tabs.size()>=MaxTabs || paneCount()>=MaxPanes)
            throw std::runtime_error("此窗口的标签或窗格数已达上限，请新建窗口");
        auto tree=createPane(command,content,start);
        auto pane=tree->pane.get();
        tabs.push_back({std::move(tree),pane,{}});
        focus(tabs.size()-1);
    }
    void openRemote(const Remote& remote) {
        newTab(remote.command());
        active().label=remote.label();
        active().remote=true;
        caption();
    }
    void split(bool stacked) {
        auto slot=locate(tabs[current].root,&active());
        Rect area=(*slot)->bounds;
        if (paneCount()>=MaxPanes || tabs[current].panes().size()>=MaxPerTab || (stacked ? rows(area)<8 : cols(area)<28)) {
            MessageBeep(MB_ICONINFORMATION);
            return;
        }
        if (stacked) area.h=(area.h-2)/2;
        else area.w=(area.w-2)/2;
        auto child=createPane({},area,active().cwd());
        auto pane=child->pane.get();
        *slot=std::make_unique<Node>(std::move(*slot),std::move(child),stacked);
        tabs[current].options.zoomed=false;
        focus(current,pane);
    }
    size_t pinnedCount() const {
        return size_t(std::count_if(tabs.begin(),tabs.end(),[](const Tab& t){return t.options.pinned;}));
    }
    void moveCurrent(size_t to) {
        auto begin=tabs.begin();
        if (current<to) std::rotate(begin+current,begin+current+1,begin+to+1);
        else if (current>to) std::rotate(begin+to,begin+current,begin+current+1);
        current=to;
        layout();
    }
    void togglePinned() {
        if (GetCapture()==hwnd) ReleaseCapture();
        auto boundary=pinnedCount();
        auto& options=tabs[current].options;
        bool pin=!options.pinned;
        options.pinned=pin;
        moveCurrent(pin?boundary:boundary-1);
        notice(pin?L"标签已固定到左侧":L"标签已取消固定");
    }
    void renameTab() {
        auto paneId=active().id;
        auto name=editTabName(hwnd,tabs[current].options.name);
        if (!name || !IsWindow(hwnd)) return;
        for (auto& tab:tabs) if (tab.root->findPane(paneId)) {
            tab.options.name=std::move(*name);
            caption();
            redraw();
            return;
        }
    }
    void switchPane() {
        // Snapshot labels before entering the modal loop. A shell may exit
        // while the picker is open, so never keep a live Pane* in the list.
        struct Choice { UINT_PTR key; std::wstring label,search; };
        std::vector<Choice> choices;
        for (size_t i=0;i<tabs.size();++i) {
            auto& tab=tabs[i];
            auto panes=tab.panes();
            for (size_t j=0;j<panes.size();++j) {
                auto& pane=*panes[j];
                std::wstring label=(&pane==&active())?L"●  ":L"    ";
                label+=std::to_wstring(i+1);
                if (panes.size()>1) label+=L"."+std::to_wstring(j+1);
                if (tab.options.pinned) label+=L"  [固定]";
                if (!tab.options.name.empty()) label+=L"  "+tab.options.name;
                label+=L"  "+std::wstring(pane.tabTitle());
                auto path=pane.remote?std::wstring{}:pane.cwd().wstring();
                if (!path.empty()) {
                    auto shortPath=path;
                    if (shortPath.size()>42) {
                        auto start=shortPath.size()-41;
                        if (shortPath[start]>=0xdc00 && shortPath[start]<=0xdfff) ++start;
                        shortPath=L"…"+shortPath.substr(start);
                    }
                    label+=L"    "+shortPath;
                }
                choices.push_back({pane.id,label,label+L" "+pane.label+L" "+path});
            }
        }
        auto which=showPicker(hwnd,L"My Cmd · 标签和窗格",L"按标签名、标题或目录筛选，↑ ↓ 选择",
            [&](std::wstring_view query,bool) {
                PickerRows filtered;
                for (size_t i=0;i<choices.size();++i) {
                    const auto& choice=choices[i];
                    if (query.empty() || FindStringOrdinal(FIND_FROMSTART,choice.search.data(),int(choice.search.size()),
                                                            query.data(),int(query.size()),TRUE)>=0)
                        filtered.emplace_back(unsigned(i+1),choice.label);
                }
                return filtered;
            });
        if (!IsWindow(hwnd) || !which || which>choices.size()) return;
        auto paneId=choices[which-1].key;
        for (size_t i=0;i<tabs.size();++i)
            if (auto pane=tabs[i].root->findPane(paneId)) return focus(i,pane);
        notice(L"该窗格已关闭");
    }
    void toggleZoom() {
        auto& tab=tabs[current];
        if (tab.root->pane) return notice(L"当前标签只有一个窗格");
        if (GetCapture()==hwnd) ReleaseCapture();
        tab.options.zoomed=!tab.options.zoomed;
        layout();
    }
    void restoreTab(bool duplicate) {
        if (!duplicate && closedTabs.empty()) return notice(L"没有可恢复的标签");
        auto saved=duplicate?snapshotTab(tabs[current]):closedTabs.back();
        if (tabs.size()>=MaxTabs || paneCount()+(saved.nodes.size()+1)/2>MaxPanes)
            return notice(L"标签或分屏数量已达上限");
        if (duplicate) {
            saved.options.pinned=false;
            if (!saved.options.name.empty() && saved.options.name.size()+5<=MaxTabName)
                saved.options.name+=L" · 副本";
        }
        size_t pos=0;
        bool fallback=false;
        Pane* selected=nullptr;
        auto tree=rebuild(saved.nodes,pos,selected,fallback);
        auto index=saved.options.pinned?pinnedCount():tabs.size();
        tabs.insert(tabs.begin()+index,Tab{std::move(tree),selected,std::move(saved.options)});
        if (!duplicate) closedTabs.pop_back();
        focus(index);
        notice(fallback?L"部分目录或程序已回退至本地终端":duplicate?L"已在新会话中复制标签布局":L"已重新打开标签");
    }
    void closeTab(size_t index) {
        if (tabs.size()>1 && !endingSession) {
            closedTabs.push_back(snapshotTab(tabs[index]));
            if (closedTabs.size()>10) closedTabs.pop_front();
        }
        dragging=nullptr;
        movingTab.reset();
        tabs.erase(tabs.begin()+index);
        if (tabs.empty()) { if (!endingSession) workspace.discard(); DestroyWindow(hwnd); return; }
        if (index<current || current==tabs.size()) --current;
        focus(current);
    }
    void closePane(size_t index,Pane* p) {
        auto& tab=tabs[index];
        if (tab.root->pane) return closeTab(index);
        bool change=tab.focus==p;
        dragging=nullptr;
        removeLeaf(tab.root,p);
        if (tab.root->pane) tab.options.zoomed=false;
        if (change) tab.focus=tab.panes().front();
        focus(current);
    }
    void output(UINT_PTR id) {
        for (size_t i=0;i<tabs.size();++i) {
            if (auto pane=tabs[i].root->findPane(id);pane && pane->session) {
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
                if (i!=current && !tabs[i].unread && !data.bytes.empty()) {
                    tabs[i].unread=true;
                    redraw();
                }
                if (finding && pane==&active()) {
                    searchOutdated=true;
                    if (!searchScheduled) searchScheduled=SetTimer(hwnd,2,180,nullptr)!=0;
                }
                if (screen.title!=old && tabs[i].focus==pane) { caption(); redraw(); }
                if (composing && pane==&active()) positionIme();
                if (i==current && !browser.open && (!tabs[i].options.zoomed || pane==&active())) redraw();
                return;
            }
        }
    }
    void draw(HDC print=nullptr) {
        PAINTSTRUCT ps{};
        if (!print) BeginPaint(hwnd,&ps);
        if (!tabs.empty() && (!IsIconic(hwnd) || print)) {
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
                auto& tab=tabs[i];
                chrome.tab(renderer,settings,slot,tab.title(),i==current,tab.focus->remote,tab.unread,tab.options.pinned);
            }
            std::wstring matchCount;
            if (finding) matchCount=std::to_wstring(hitIndex+1)+L" / "+std::to_wstring(hits.size());
            chrome.draw(renderer,settings,caseMatch,matchCount);
            auto panes=tabs[current].panes();
            bool zoomed=tabs[current].options.zoomed;
            if (panes.size()>1 && !zoomed) renderer.fill(content,settings.background==themes[0].background?0x374356:settings.surface(26));
            for (auto* p:panes) {
                if (p->box.w<=0 || p->box.h<=0) continue;
                renderer.fill(p->box,settings.background);
                if (p==&active() && panes.size()>1 && !zoomed)
                    renderer.fill({p->box.x,p->box.y,p->box.w,2*s},settings.accent);
                renderer.paint(p->screen,p->box,settings,p->id==inputPane,p->selection,false,blinkOff && !print);
            }
            if (auto divider=dragging?dragging:tabs[current].dividerAt(chrome.pointerX,chrome.pointerY))
                renderer.fill(divider->divider,settings.accent,0.72f);
            auto& p=active();
            float bottom=client.h-renderer.status;
            renderer.fill({0,bottom,client.w,renderer.status},settings.surface(5));
            renderer.fill({0,bottom,client.w,1},settings.surface(14));
            float start=26*s;
            renderer.dot(15*s,bottom+renderer.status/2,3.5f*s,p.session?settings.accent:0xFA9177);
            if (elevated) {
                renderer.text(L"Admin",{start,bottom,50*s,renderer.status},settings.light()?0x8B5000:0xF5C882);
                start+=51*s;
            }
            std::wstring status=feedback.empty()?saveError:feedback;
            if (status.empty() && !p.pendingDirectory.empty()) status=L"待重试目录 · "+p.pendingDirectory.wstring();
            if (status.empty()) {
                if (auto b=chrome.hit(chrome.pointerX,chrome.pointerY)) status=b->hint+settings.keys.label(b->action,L"    ");
                else if (dragging) status=L"Resize pane";
                else if (!p.session) status=L"Exited    Enter to close";
                else if (p.screen.offset()) status=L"Scrollback    "+std::to_wstring(p.screen.offset())+L" / "+std::to_wstring(p.screen.historySize());
                else if (p.selection) status=L"Selection"+settings.keys.label(Copy,L"    ");
                else if (zoomed) status=L"窗格已放大    Ctrl+Alt+Z 还原分屏";
                else if (p.remote) status=p.label;
                else status=L"Local    /    "+p.label;
            }
            bool roomy=client.w>=490*s;
            float right=client.w-(roomy?218:105)*s;
            renderer.text(status,{start,bottom,right-start-8*s,renderer.status},settings.surface(85));
            if (roomy) renderer.text(L"UTF-8",{right,bottom,58*s,renderer.status},settings.surface(73));
            auto grid=std::to_wstring(p.screen.columns())+L" × "+std::to_wstring(p.screen.lines());
            renderer.text(grid,{client.w-(roomy?150:91)*s,bottom,86*s,renderer.status},settings.surface(85));
            if (roomy) renderer.text(std::to_wstring(MulDiv(settings.size,100,initialSize))+L"%",
                                     {client.w-60*s,bottom,58*s,renderer.status},settings.surface(85));
            if (gallery.open) gallery.draw(renderer,client);
            renderer.end(hwnd);
        }
        if (!print) EndPaint(hwnd,&ps);
    }
    enum class CopyMode { normal, cursorLine, automatic };
    void copy(CopyMode mode=CopyMode::normal) try {
        auto& p=active();
        auto text=mode!=CopyMode::cursorLine && p.selection
            ? p.screen.selection(p.selection->start,p.selection->end) : p.screen.cursorLine();
        if (text.empty()) return notice(L"没有可复制的文字");
        if (!clipboard::writeText(hwnd,text)) return notice(L"未能复制文字");
        notice(L"Copied    "+std::to_wstring(text.size())+L" characters");
        // Retain automatic selections for a subsequent "copy as picture".
        if (mode!=CopyMode::automatic) p.selection.reset();
        redraw();
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
    void transcript(bool save) {
        // Capture before opening the modal picker. While it pumps messages
        // another tab may become active or the emitting process may exit.
        auto text=active().screen.transcript();
        if (text.empty()) return notice(L"当前窗格没有可导出的文字");
        if (!save) {
            if (!clipboard::writeText(hwnd,text)) throw std::runtime_error("无法复制输出");
            return notice(L"已复制全部输出");
        }
        std::wstring path(32768,L'\0');
        path.replace(0,10,L"my_cmd.txt");
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd;
        dialog.lpstrFilter=L"UTF-8 文本\0*.txt\0日志文件\0*.log\0所有文件\0*.*\0";
        dialog.lpstrTitle=L"导出当前窗格的终端输出";
        dialog.lpstrDefExt=L"txt";
        dialog.lpstrFile=path.data();
        dialog.nMaxFile=DWORD(path.size());
        dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameW(&dialog)) {
            if (CommDlgExtendedError()) throw std::runtime_error("无法选择输出文件");
            return;
        }
        writeAtomic(path.c_str(),utf8(text),true,true);
        notice(L"已保存 UTF-8 文本");
    }
    void copyImage() try {
        auto& pane=active();
        auto size=clipboard::copyImage(hwnd,renderer,pane.screen,settings,pane.selection);
        notice(L"已复制图片    "+std::to_wstring(size.cx)+L" × "+std::to_wstring(size.cy));
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
    void paste(bool image=false,bool singleLine=false) try {
        if (!active().session) return notice(L"当前会话已结束");
        auto text=image?std::wstring{}:clipboard::readText(hwnd);
        if (text.empty() && !singleLine && (image || clipboard::hasImage())) {
            if (active().remote) return notice(L"远程窗格不粘贴本机图片路径，请用 SFTP 传输");
            auto path=clipboard::saveImage(hwnd);
            auto quoted=L"\""+path.wstring()+L"\"";
            active().selection.reset();
            active().send(pasteSequence(utf8(quoted),active().screen.bracketed));
            return notice(L"已粘贴本地 PNG 路径    "+path.filename().wstring());
        }
        if (text.empty()) return notice(L"剪贴板中没有文字");
        if (singleLine) text=flattenPaste(text);
        UINT_PTR destination=active().id;
        if (text.size()>5120 || text.find_first_of(L"\r\n")!=text.npos) {
            auto preview=text.substr(0,300);
            if (text.size()>preview.size()) preview+=L"…";
            auto prompt=L"将粘贴 "+std::to_wstring(text.size())+
                L" 个字符。换行可能立即执行命令，请确认以下内容。\r\n\r\n"+preview;
            if (MessageBoxW(hwnd,prompt.c_str(),L"My Cmd · 确认粘贴",
                            MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
        }
        if (tabs.empty() || active().id!=destination) return;
        active().selection.reset();
        active().send(pasteSequence(utf8(text),active().screen.bracketed));
        notice(L"Pasted    "+std::to_wstring(text.size())+L" characters");
        redraw();
    } catch (const std::exception& ex) { notice(wide(ex.what())); }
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
            case ClearHistory:
                active().screen.clearHistory();
                active().selection.reset();
                if (finding) runSearch();
                notice(L"Scrollback cleared");
                break;
            case CopyHistory: transcript(false); break;
            case SaveHistory: transcript(true); break;
            case CommandPalette: {
                auto chosen=showCommands(hwnd,settings.keys);
                if (chosen && IsWindow(hwnd)) action(chosen);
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
                if (updated.history!=settings.history) for (auto& tab:tabs) for (auto* pane:tab.panes()) {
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
                notice(L"Settings reloaded");
                break;
            }
            case Browse: files(active().cwd()); break;
            case PickPreview: files(active().cwd(),true); break;
            case BrowseHere: browserAction(Browser::Result::terminal); break;
            case SaveAll: saveAll(); break;
            case SaveWorkspace: workspaceDialog(true); break;
            case OpenWorkspace: workspaceDialog(false); break;
            case ReopenTab: restoreTab(false); break;
            case DuplicateTab: restoreTab(true); break;
            case RenameTab: renameTab(); break;
            case PinTab: togglePinned(); break;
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
            case NewTab: newTab(); break;
            case Cmd: newTab(defaultCmd()); break;
            case PowerShell: newTab(powerShell(false)); break;
            case Pwsh: newTab(powerShell(true)); break;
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
    HMENU tabCommands() {
        auto popup=CreatePopupMenu();
        auto& tab=tabs[current];
        AppendMenuW(popup,MF_STRING,SwitchPane,L"查找标签和窗格…\tCtrl+Alt+F");
        AppendMenuW(popup,MF_STRING,RenameTab,L"重命名标签…\tCtrl+Alt+N");
        AppendMenuW(popup,MF_STRING,PinTab,tab.options.pinned?L"取消固定标签\tCtrl+Alt+P":L"固定到左侧\tCtrl+Alt+P");
        AppendMenuW(popup,MF_STRING,DuplicateTab,L"复制标签布局\tCtrl+Alt+D");
        AppendMenuW(popup,MF_STRING|(tab.root->pane?MF_GRAYED:0),ZoomPane,
                    tab.options.zoomed?L"还原分屏\tCtrl+Alt+Z":L"放大当前窗格\tCtrl+Alt+Z");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        auto local=MF_STRING|(active().remote?MF_GRAYED:0);
        AppendMenuW(popup,local,TabHere,L"在当前目录新建标签");
        AppendMenuW(popup,local,CopyDirectory,L"复制工作目录\tCtrl+Alt+Y");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING|(closedTabs.empty()?MF_GRAYED:0),ReopenTab,L"恢复关闭的标签\tCtrl+Alt+T");
        AppendMenuW(popup,MF_STRING,CloseTab,L"关闭整个标签");
        return popup;
    }
    void tabMenu(size_t index,int x,int y) {
        if (finding) showSearch(false);
        focus(index);
        auto paneId=active().id;
        HMENU popup=tabCommands();
        POINT pt{x,y};
        ClientToScreen(hwnd,&pt);
        auto id=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,nullptr);
        DestroyMenu(popup);
        if (id && !tabs.empty() && active().id==paneId) action(id);
    }
    void menu(int x,int y) {
        auto paneId=active().id;
        auto popup=CreatePopupMenu();
        auto add=[&](unsigned id,const wchar_t* name) {
            auto label=std::wstring(name)+settings.keys.label(id);
            AppendMenuW(popup,MF_STRING,id,label.c_str());
        };
        add(CommandPalette,L"命令面板…");
        add(Preferences,L"图形设置…\tCtrl+,");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(Cmd,L"命令提示符");
        add(PowerShell,L"Windows PowerShell");
        add(Pwsh,L"PowerShell 7 (pwsh)");
        add(Wsl,L"WSL");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(Ssh,L"SSH 连接…");
        add(Sftp,L"SFTP 连接…");
        for (size_t i=0;i<settings.profiles.size();++i)
            add(ProfileBase+unsigned(i),settings.profiles[i].label().c_str());
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(NewTab,L"新建标签页");
        AppendMenuW(popup,MF_POPUP,reinterpret_cast<UINT_PTR>(tabCommands()),L"标签与窗格");
        add(Right,L"向右分屏");
        add(Below,L"向下分屏");
        add(NextPane,L"切换窗格");
        add(ClosePane,L"关闭窗格");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(Browse,L"浏览当前目录");
        add(PickPreview,settings.ctrlOPreview && !active().remote && !active().screen.alternate()?L"打开文件预览…\tCtrl+O":L"打开文件预览…");
        add(SearchBuffer,L"搜索历史…");
        add(CopyHistory,L"复制全部输出\tCtrl+Alt+A");
        add(SaveHistory,L"导出终端输出…\tCtrl+Alt+E");
        add(ClearHistory,L"清除滚动历史");
        add(SelectScreen,L"选择当前屏幕");
        add(Copy,L"复制文字");
        add(CopyLine,L"复制光标所在行");
        add(Paste,L"粘贴文字或图片");
        add(PasteLine,L"粘贴为单行\tCtrl+Alt+L");
        add(CopyPicture,active().selection?L"复制选区为图片\tCtrl+Alt+C":L"复制窗格为图片\tCtrl+Alt+C");
        add(PasteImage,L"粘贴图片路径\tCtrl+Alt+V");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        add(ToggleFullscreen,fullscreen?L"退出全屏\tF11":L"全屏\tF11");
        add(ShowThemes,L"配色方案…");
        add(OpenSettings,L"编辑 settings.toml\tCtrl+Shift+,");
        add(ReloadSettings,L"重新加载设置");
        HMENU system=CreatePopupMenu();
        AppendMenuW(system,MF_STRING,SaveWorkspace,L"另存全部窗口为工作区…\tCtrl+Alt+W");
        AppendMenuW(system,MF_STRING,OpenWorkspace,L"在新窗口打开工作区…\tCtrl+Alt+O");
        AppendMenuW(system,MF_STRING|(closedTabs.empty()?MF_GRAYED:MF_ENABLED),ReopenTab,L"恢复关闭的标签\tCtrl+Alt+T");
        AppendMenuW(system,MF_SEPARATOR,0,nullptr);
        AppendMenuW(system,MF_STRING,SaveAll,L"保存全部窗口\tCtrl+Alt+S");
        AppendMenuW(system,MF_STRING,RestoreAll,L"恢复已关闭窗口\tCtrl+Alt+R");
        if (!active().pendingDirectory.empty())
            AppendMenuW(system,MF_STRING,RetryDirectory,L"在新标签重试原目录");
        auto registered=integrationStatus();
        AppendMenuW(system,MF_SEPARATOR,0,nullptr);
        AppendMenuW(system,MF_STRING,RegisterShell,registered==Integration::partial?L"修复系统注册":L"注册右键菜单和运行命令");
        AppendMenuW(system,MF_STRING|(registered!=Integration::absent?MF_ENABLED:MF_GRAYED),UnregisterShell,L"取消系统注册");
        AppendMenuW(popup,MF_POPUP,reinterpret_cast<UINT_PTR>(system),L"会话与系统集成");
        POINT pt{x,y};
        ClientToScreen(hwnd,&pt);
        auto id=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,nullptr);
        DestroyMenu(popup);
        if (id && !tabs.empty() && active().id==paneId) action(id);
    }
    void zoom(int delta) {
        settings.size=delta ? std::clamp(settings.size+delta,10,40) : initialSize;
        configure();
        layout();
    }
    bool key(unsigned vk) {
        if (tabs.empty() || vk==VK_PROCESSKEY || vk==VK_PACKET) return false;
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
            browserAction(browser.key(hwnd,vk,ctrl,shift));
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
        if (ctrl && alt && !shift && !pressed(VK_RMENU)) {
            if (vk=='N') { action(RenameTab); return true; }
            if (vk=='P') { action(PinTab); return true; }
            if (vk=='D') { action(DuplicateTab); return true; }
            if (vk=='F') { action(SwitchPane); return true; }
            if (vk=='Z') { action(ZoomPane); return true; }
            if (vk=='Y') { action(CopyDirectory); return true; }
            if (vk=='A') { action(CopyHistory); return true; }
            if (vk=='E') { action(SaveHistory); return true; }
            if (vk=='C') { action(CopyPicture); return true; }
            if (vk=='V') { action(PasteImage); return true; }
            if (vk=='L') { action(PasteLine); return true; }
            if (vk=='S') { action(SaveAll); return true; }
            if (vk=='R') { action(RestoreAll); return true; }
            if (vk=='W') { action(SaveWorkspace); return true; }
            if (vk=='O') { action(OpenWorkspace); return true; }
            if (vk=='T') { action(ReopenTab); return true; }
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
            if (vk>='1' && vk<='9' && vk-'1'<tabs.size()) { focus(vk-'1'); return true; }
            if (vk==VK_TAB) {
                focus((current+(shift?tabs.size()-1:1))%tabs.size());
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
            auto& tab=tabs[current];
            if (chrome.pointerY<renderer.bar || y<renderer.bar || tab.dividerAt(chrome.pointerX,chrome.pointerY)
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
                    if (target!=*movingTab && target<tabs.size() &&
                        tabs[target].options.pinned==tabs[current].options.pinned) {
                        movingTab=target;
                        moveCurrent(target);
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
                if (right && onTab) return tabMenu(chrome.first+size_t(tx/chrome.tabWidth),x,y);
                if (right) return menu(x,y);
                if (auto button=chrome.hit(float(x),float(y))) {
                    if (button->action==ShowMenu) return menu(x,int(renderer.bar));
                    return action(button->action);
                }
                if (onTab) {
                    size_t slot=size_t(tx/chrome.tabWidth);
                    bool pinned=tabs[chrome.first+slot].options.pinned;
                    if (pinned && msg==WM_MBUTTONDOWN) return notice(L"已固定标签，请从右键菜单关闭");
                    if (!pinned && (msg==WM_MBUTTONDOWN || tx>(slot+1)*chrome.tabWidth-32*renderer.scale))
                        closeTab(chrome.first+slot);
                    else {
                        focus(chrome.first+slot);
                        if (msg==WM_LBUTTONDBLCLK) return action(RenameTab);
                        movingTab=current;
                        SetCapture(hwnd);
                    }
                }
                return;
            }
            if (y>=content.y+content.h) return;
            if (finding) showSearch(false);
            SetFocus(hwnd);
            if (left) if (auto node=tabs[current].dividerAt(float(x),float(y))) {
                if (msg==WM_LBUTTONDBLCLK) { node->ratio=0.5f; layout(); }
                else { dragging=node; SetCapture(hwnd); }
                return;
            }
            for (Pane* p:tabs[current].panes()) if (p->box.contains(float(x),float(y))) {
                if (p!=&active()) focus(current,p);
                break;
            }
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
        if (right) { if (p.selection) copy(); else paste(); return; }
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
        wheel+=GET_WHEEL_DELTA_WPARAM(wp);
        int steps=wheel/WHEEL_DELTA;
        wheel%=WHEEL_DELTA;
        if (!steps) return;
        if (browser.open) {
            POINT pos{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd,&pos);
            browser.wheel(float(pos.x),float(pos.y),steps,(wp&MK_CONTROL)!=0);
            caption();
            redraw();
            return;
        }
        if (gallery.open) return previewTheme(gallery.index-steps*gallery.columns);
        if (wp&MK_CONTROL) return zoom(steps);
        POINT where{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&where);
        if (where.y<renderer.bar) {
            focus((current+(steps>0?tabs.size()-1:1))%tabs.size());
            return;
        }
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
                if (browser.open) { SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE; }
                if (gallery.open) {
                    int hit=gallery.hit(float(pos.x),float(pos.y));
                    SetCursor(LoadCursorW(nullptr,hit>=(gallery.preview?themeCount:0)?IDC_HAND:IDC_ARROW));
                    return TRUE;
                }
                auto cursor=pos.y<renderer.bar || pos.y>=content.y+content.h ? IDC_ARROW : IDC_IBEAM;
                if (chrome.hit(float(pos.x),float(pos.y))) cursor=IDC_HAND;
                if (!tabs.empty()) if (auto node=tabs[current].dividerAt(float(pos.x),float(pos.y)))
                    cursor=node->stacked?IDC_SIZENS:IDC_SIZEWE;
                SetCursor(LoadCursorW(nullptr,cursor));
                return TRUE;
            }
            break;
        case WM_INPUTLANGCHANGE: positionIme(true); break;
        case WM_IME_STARTCOMPOSITION:
            composing=true;
            if (!tabs.empty() && !browser.open && !gallery.open && !finding) {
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
            if (wp==IMR_QUERYCHARPOSITION && lp && !tabs.empty() && !browser.open && !gallery.open && !finding) {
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
            if (!tabs.empty() && !gallery.open && !browser.open && wp<=0x10ffff && !(wp>=0xd800 && wp<=0xdfff)) {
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
            if ((tabs.size()>1 || (!tabs.empty() && !tabs.front().root->pane)) &&
                MessageBoxW(hwnd,L"关闭窗口将结束所有标签页和窗格中的会话。继续？",L"My Cmd",
                            MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return 0;
            saveWindow();
            break;
        case WM_DESTROY: tabs.clear(); PostQuitMessage(0); return 0;
        case PreviewReady:
            if (browser.open && !tabs.empty()) { browser.receive(); caption(); redraw(); }
            return 0;
        case OutputReady: output(wp); return 0;
        }
        if (!tabs.empty()) {
            switch (msg) {
            case WM_COMMAND:
                if (lp && reinterpret_cast<HWND>(lp)==searchEdit) {
                    if (HIWORD(wp)==EN_CHANGE && finding) searchScheduled=SetTimer(hwnd,2,80,nullptr)!=0;
                } else action(LOWORD(wp));
                return 0;
            case WM_IME_CHAR: case WM_CHAR: case WM_SYSCHAR:
                if (!gallery.open && !browser.open) character(wchar_t(wp),msg==WM_SYSCHAR && !pressed(VK_RMENU));
                return 0;
            case WM_MOUSEWHEEL: scroll(wp,lp); return 0;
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
                if (msg.wParam=='C' && pressed(VK_MENU) && pressed(VK_CONTROL) && !pressed(VK_RMENU)) {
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
