#pragma once
#include "chrome.hpp"
#include "terminal_links.hpp"
#include "gallery.hpp"
#include "browser.hpp"
#include "terminal_edit.hpp"
#include "tab_manager.hpp"
#include "launcher.hpp"
#include "menus.hpp"

namespace mycmd {
inline bool pressed(int key) { return (GetKeyState(key)&0x8000)!=0; }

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
    int initialSize;
    wchar_t high=0;
    UINT_PTR inputPane=0;
    bool hasFocus=false,composing=false,blinkTimer=false,blinkOff=false;
    bool selecting=false, mouseDown=false;
    int tabWheel=0,zoomWheel=0,galleryWheel=0,browserWheel=0;
    Pane& active() { return *model.tabs[model.current].focus; }
    int cols(Rect r) const { return std::max(2,int((r.w-2*renderer.gutter)/renderer.cell)); }
    int rows(Rect r) const { return std::max(1,int((r.h-2*renderer.gutter)/renderer.line)); }
    void notice(std::wstring text);
    void syncInput();
    void redraw();
    POINT imeAnchor();
    void positionIme(bool fontChanged=false);
    void caption();
    void runSearch(int direction=0);
    void showSearch(bool open);
    static COLORREF nativeColor(uint32_t color);
    void syncColors();
    void previewTheme(int index);
    void files(const std::filesystem::path& path,bool prompt=false,unsigned line=0);
    void browserAction(Browser::Result result);
    void showGallery();
    void finishGallery(bool apply);
    void galleryKey(unsigned vk,bool shift);
    void configure();
    void toggleFullscreen();
    void arrow(unsigned vk,bool resize);
    void place(Node& tree,Rect area);
    void layout();
    void focus(size_t index,Pane* p=nullptr);
    bool startTracking();
    bool saveWindow(bool manual=false);
    void saveAll();
    void restoreWindow(const Snapshot& state,int& show);
    PaneLauncher launcher(Rect area);
    void newTab(const std::wstring& command={},const std::filesystem::path& start={});
    void launchLocal(const std::wstring& command={});
    void openRemote(const Remote& remote);
    void split(bool stacked);
    void switchPane();
    void toggleZoom();
    void restoreTab(unsigned actionId);
    void closeTab(size_t index);
    void closePane(size_t index,Pane* p);
    void output(UINT_PTR id);
    void draw(HDC print=nullptr);
    void copy(CopyMode mode=CopyMode::normal);
    void copyImage();
    void paste(bool image=false,bool singleLine=false);
    void action(unsigned id);
    CommandState commandState();
    void menu(int x,int y,Popup kind=Popup::main);
    void zoom(int delta);
    bool key(unsigned vk);
    void character(wchar_t ch,bool alt);
    std::optional<TerminalLink> linkAt(Pane& pane,int x,int y) const;
    void openLink(Pane& pane,const TerminalLink& link);
    Point point(Pane& p,int x,int y) const;
    void mouse(UINT msg,int x,int y,WPARAM flags);
    void scroll(WPARAM wp,LPARAM lp);
    LRESULT message(UINT msg,WPARAM wp,LPARAM lp);
    static LRESULT CALLBACK procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp) noexcept;
public:
    explicit Window(Settings config) : settings(std::move(config)),initialSize(settings.size) {}
    ~Window() {
        if (editFont) DeleteObject(editFont);
        if (editBrush) DeleteObject(editBrush);
    }
    int run(HINSTANCE instance,int show,std::wstring command);
};
} // namespace mycmd
