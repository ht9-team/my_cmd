#include "browser_layout.hpp"
#include "screen.hpp"
#include "terminal_links.hpp"
#include "menus.hpp"
#include "navigation.hpp"
#include "locations.hpp"
#include "file_list.hpp"
#include <set>
#include "renderer.hpp"
#include "thumbnail.hpp"
#include <cmath>
#include <chrono>
#include "workspace.hpp"
#include "keys.hpp"
#include "document.hpp"
#include "settings.hpp"
#include "resources.hpp"
#include <windows.h>
#include <objbase.h>
#include <iostream>
#include <fstream>
#include <stdexcept>
#include <utility>
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } while (false)

static void commandCatalog() {
    Settings settings;
    std::swap(settings.keys.letters[0],settings.keys.letters[1]);
    auto list=commands(settings,{});
    std::set<unsigned> ids;
    int altCount=0;
    for (const auto& c:list) {
        CHECK(ids.insert(c.id).second && !c.title.empty() && !c.group.empty());
        if (c.keys.starts_with(L"Ctrl+Alt+")) {
            CHECK(settings.keys.action(c.keys.back(),true)==c.id);
            ++altCount;
        }
        if (c.id==NewTab) CHECK(c.keys==L"Ctrl+Shift+J");
        if (c.id==ZoomPane || c.id==RecentTabs || c.id==ReopenTab) CHECK(!c.enabled);
        if (c.id==PickPreview) CHECK(c.keys.empty());
    }
    for (auto& b:bindings) CHECK(ids.contains(b.action));
    CHECK(altCount==17 && !settings.keys.action('B',true) && settings.keys.action('H',true)==RecentTabs);
    CHECK(std::size(bindings)==31);
    auto index=[](unsigned id) {
        for (size_t i=0;i<std::size(bindings);++i) if (bindings[i].action==id) return i;
        throw std::runtime_error("Missing binding");
    };
    auto& keys=settings.keys;
    CHECK(keys.action('F')==SearchBuffer && keys.action('F',true)==SwitchPane);
    CHECK(keys.assign(index(ZoomPane),L'F')==index(SwitchPane));
    CHECK(keys.action('F')==SearchBuffer && keys.action('F',true)==ZoomPane && keys.action('Z',true)==SwitchPane);
    CHECK(!keys.assign(index(SwitchPane),0) && !keys.action('Z',true) && keys.label(SwitchPane).empty());
    CHECK(keys.assign(index(SwitchPane),L'F')==index(ZoomPane) && keys.label(ZoomPane).empty());
    CHECK(!keys.assign(index(ZoomPane),L'B') && keys.action('B')==Browse);
    keys.validate();
    CommandState state;
    state.pinned=state.zoomed=state.split=state.remote=state.closed=true;
    for (const auto& c:commands(settings,state)) {
        if (c.id==CopyDirectory || c.id==TabHere || c.id==PasteImage) CHECK(!c.enabled);
        if (c.id==ZoomPane) CHECK(c.enabled && c.title==L"还原分屏");
        if (c.id==PinTab) CHECK(c.title==L"取消固定标签");
        if (c.id==RecentTabs || c.id==ReopenTab) CHECK(c.enabled);
    }
    CHECK(matchesTerms(L"新建标签页 new_tab Ctrl+Shift+J",L"  SHIFT+j　新建  "));
    CHECK(matchesTerms(L"目录 🧰 Windows",L"🧰 目录 win"));
    CHECK(matchesTerms(L"",L" "));
    CHECK(!matchesTerms(L"窗口",L"窗口 zzz"));
    auto launch=createMenu(Popup::launch,settings,state);
    CHECK(GetMenuItemID(launch,0)==NewTab && GetMenuState(launch,Cmd,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(launch,Preferences,MF_BYCOMMAND)==UINT(-1));
    wchar_t label[128]{};
    CHECK(GetMenuStringW(launch,NewTab,label,128,MF_BYCOMMAND)>0);
    CHECK(std::wstring_view(label).ends_with(L"Ctrl+Shift+J"));
    DestroyMenu(launch);
    auto popup=createMenu(Popup::main,settings,state);
    CHECK(GetMenuItemCount(popup)<20);
    CHECK(ids.contains(FavoriteFolders) && ids.contains(WorkspaceList));
    CHECK(GetMenuState(popup,FavoriteFolders,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(GetSubMenu(popup,GetMenuItemCount(popup)-1),WorkspaceList,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetSubMenu(popup,3) && GetSubMenu(popup,4) && GetSubMenu(popup,5));
    CHECK((GetMenuState(GetSubMenu(popup,4),CopyDirectory,MF_BYCOMMAND)&MF_GRAYED)!=0);
    CHECK(GetMenuState(GetSubMenu(popup,4),RecentTabs,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuStringW(GetSubMenu(popup,4),ZoomPane,label,128,MF_BYCOMMAND)>0);
    CHECK(std::wstring_view(label).ends_with(L"Ctrl+Alt+B"));
    DestroyMenu(popup);
    auto terminal=createMenu(Popup::terminal,settings,state);
    CHECK(GetMenuItemID(terminal,0)==CopyLine);
    CHECK((GetMenuState(terminal,Paste,MF_BYCOMMAND)&MF_GRAYED)!=0);
    CHECK((GetMenuState(terminal,PasteImage,MF_BYCOMMAND)&MF_GRAYED)!=0);
    CHECK(GetMenuState(terminal,ClosePane,MF_BYCOMMAND)==UINT(-1));
    DestroyMenu(terminal);
    state.remote=false;
    state.canPasteImage=state.canPasteText=state.selection=state.history=state.canScrollDown=true;
    state.moveRight=state.previous=true;
    state.leftCount=2;
    state.rightCount=3;
    terminal=createMenu(Popup::terminal,settings,state);
    CHECK(GetMenuItemID(terminal,0)==Copy && GetMenuState(terminal,PasteLine,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(terminal,PasteImage,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(GetSubMenu(terminal,9),ScrollBottom,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(GetSubMenu(terminal,10),ResetDividers,MF_BYCOMMAND)==MF_ENABLED);
    DestroyMenu(terminal);
    auto group=createMenu(Popup::tab,settings,state);
    CHECK(GetMenuState(group,NextInGroup,MF_BYCOMMAND)&MF_GRAYED);
    auto arrange=GetSubMenu(group,6);
    CHECK(arrange && GetMenuState(arrange,MoveTabRight,MF_BYCOMMAND)==MF_ENABLED);
    CHECK(GetMenuState(arrange,MoveTabLeft,MF_BYCOMMAND)&MF_GRAYED);
    CHECK(GetMenuStringW(arrange,CloseOthers,label,128,MF_BYCOMMAND)>0);
    CHECK(std::wstring_view(label).find(L"(5)")!=std::wstring_view::npos);
    DestroyMenu(group);
    std::cout<<"Terminal context, clipboard capabilities and tab group counts OK\n";
    std::cout<<"Shared command labels, native submenus, remapped keys, visibility and Unicode terms OK\n";
}
static void navigation() {
    FolderTrail trail;
    auto place=[](int n) {
        auto path=std::filesystem::path(L"C:\\logs")/std::to_wstring(n);
        return Visit{path,path/L"中文.md",uintmax_t(n),n%2==0};
    };
    for (int i=0;i<40;++i) trail.commit(place(i),place(i+1).folder,Travel::open);
    CHECK(!trail.target(Travel::forward));
    auto back=trail.target(Travel::back);
    CHECK(back && back->selected==place(39).selected && back->page==39);
    trail.commit(place(40),place(40).folder,Travel::refresh);
    trail.commit(place(40),place(40).folder,Travel::open);
    CHECK(trail.target(Travel::back)->page==39);
    for (int i=40;i>8;--i) {
        CHECK(trail.target(Travel::back) && trail.target(Travel::back)->page==uintmax_t(i-1));
        trail.commit(place(i),place(i-1).folder,Travel::back);
    }
    CHECK(!trail.target(Travel::back));
    CHECK(trail.target(Travel::forward)->page==9);
    trail.commit(place(8),place(9).folder,Travel::forward);
    CHECK(trail.target(Travel::forward)->source);
    trail.commit(place(9),place(55).folder,Travel::open);
    CHECK(!trail.target(Travel::forward) && trail.target(Travel::back)->page==9);
    std::cout<<"Bounded folder trail, refresh, page state and forward branching OK\n";
}
static void linksAndFilters() {
    Screen web(12,5,25);
    web.feed("中文 (https://example.org/a(b)?q=3).");
    auto url=terminalLink(web,{2,1},false);
    CHECK(url && url->web && url->text==L"https://example.org/a(b)?q=3");
    CHECK(url->first.x==6 && url->first.y==0 && url->last.y==2);
    CHECK(!terminalLink(web,{4,0},true));
    web.feed("\r\n\r\n\r\n");
    auto clipped=terminalLink(web,{2,0},false);
    CHECK(clipped && clipped->text==url->text && clipped->first.y==-1);
    web.scrollView(web.historySize());
    CHECK(terminalLink(web,{2,1},false)==url);
    Screen files(80,6,0);
    files.feed("\"C:\\项目 目录\\read me.md\"  src/main.cpp:42:7\r\n..\\src\\win.cpp(18,2): error");
    auto path=terminalLink(files,{5,0},true);
    CHECK(path && !path->web && path->text==L"C:\\项目 目录\\read me.md");
    CHECK(terminalLink(files,{9,0},true)==path && !terminalLink(files,{5,0},false));
    auto relative=terminalLink(files,{27,0},true);
    CHECK(relative && relative->text==L"src/main.cpp" && relative->line==42);
    auto diagnostic=terminalLink(files,{3,1},true);
    CHECK(diagnostic && diagnostic->text==L"..\\src\\win.cpp" && diagnostic->line==18);
    Screen quoted(60,3,0);
    quoted.feed("\"C:\\with spaces\\src.cpp\"(112,2): warning");
    auto warning=terminalLink(quoted,{8,0},true);
    CHECK(warning && warning->line==112 && warning->text==L"C:\\with spaces\\src.cpp");
    for (auto token:{"file:///C:/x.exe","ftp://example.org","https://","http://user@host/",
                    "javascript:hello","\\\\server\\folder\\test.txt","C:drive.txt","abc.txt:stream"}) {
        Screen bad(80,2,0);
        bad.feed(token);
        CHECK(!terminalLink(bad,{2,0},true));
    }
    files.mouseMode=1000;
    CHECK(!terminalLink(files,{5,0},true));
    CHECK(showFile({L"hello.JPG"},FileFilter::picture) && !showFile({L"hello.jpg"},FileFilter::text));
    CHECK(showFile({L"指南.MDOWN"},FileFilter::markdown) && showFile({L"test.LOG"},FileFilter::text));
    CHECK(showFile({L"src.cpp"},FileFilter::code) && showFile({L"settings.TOML"},FileFilter::code));
    CHECK(showFile({L"CMakeLists.txt"},FileFilter::code) && !showFile({L"CMakeLists.txt"},FileFilter::text));
    CHECK(showFile({L"test",true},FileFilter::picture) && !showFile({L"test"},FileFilter::folders));
    std::cout<<"Wrapped URL, wide quoted path, diagnostic locations, remote guard and file filters OK\n";
}

static void configTransfer(const std::filesystem::path& path) {
    namespace fs=std::filesystem;
    auto copy=path; copy+=L".copy";
    auto backup=path; backup+=L".bak";
    std::string original="# 注释\r\nfont_size = 19\r\n";
    std::ofstream(path,std::ios::binary)<<original;
    exportSettingsFile(path,copy);
    auto pending=readSettingsFile(copy,path);
    CHECK(pending.bytes==original && pending.values.size==19);
    std::ofstream(copy,std::ios::binary)<<"shell = 'changed'";
    std::ofstream(path,std::ios::binary)<<"font_size = 22";
    installSettingsFile(path,pending.bytes);
    CHECK(loadSettings(path).size==19 && loadSettings(backup).size==22);
    for (auto invalid:{"font_size = 9","[[windows]]","key_new_tab = 'J'","wrong = 42","theme = ["}) {
        bool rejected=false;
        try { installSettingsFile(path,invalid); } catch (const std::exception&) { rejected=true; }
        CHECK(rejected && loadSettings(path).size==19 && loadSettings(backup).size==22);
    }
    installSettingsFile(path,readSettingsFile(backup,path).bytes);
    CHECK(loadSettings(path).size==22 && readSettingsFile(backup,path).bytes==original);
    bool rejected=false;
    try { exportSettingsFile(path,backup); } catch (const std::exception&) { rejected=true; }
    CHECK(rejected);
    fs::remove(path);
    fs::remove(copy);
    fs::remove(backup);
    std::cout<<"Settings export, import, rejection and backup restore OK\n";
}

static void parser() {
    Screen s(12,4,10);
    std::string input="A中文e\xcc\x81😀\x1b]2;测试\x1b\\";
    for (char c : input) s.feed(std::string(1,c));
    CHECK(s.title==L"测试");
    CHECK(s.row(0)[1].width==2 && s.row(0)[2].width==0);
    CHECK(s.row(0)[5].text==L"e\u0301" && s.cursor().x==8);
    CHECK(s.selection({7,0},{0,0})==L"A中文e\u0301😀");
    s.feed("\x1b[2;3H\x1b[38;2;1;2;3;48;5;196;1mZ");
    auto c=s.row(1)[2];
    CHECK(c.style.bold && c.style.fg==0x010203 && c.style.bg==0xff0000);
    CHECK(s.feed("\x1b[6n")=="\x1b[2;4R");
    s.feed("\x1b[0m\x1b[?1049hALT\x1b[?25l\x1b[?2004h\x1b[?1h");
    CHECK(s.alternate() && !s.cursorVisible && s.bracketed && s.applicationKeys);
    CHECK(s.row(0)[0].text==L"A");
    s.feed("\x1b[?1049l\x1b[?25h");
    CHECK(!s.alternate() && s.cursorVisible && s.row(1)[2].text==L"Z");
    CHECK(s.cursor().x==3 && s.cursor().y==1);
    s.feed("\x1b[1;3H\x1b[X");
    CHECK(s.row(0)[1].text.empty() && s.row(0)[2].width==1);
    s.feed("\x1b[2J\x1b[Habcde\x1b[3D\x1b[2P");
    CHECK(s.selection({0,0},{5,0})==L"abe");
    s.feed("\x1b[@F");
    CHECK(s.selection({0,0},{5,0})==L"abFe");
    s.feed("\x1b[?1002h\x1b[?1006h");
    CHECK(s.mouseMode==1002 && s.mouseSgr);
    s.feed("\x1b[?1002l\x1b[?1006l");
    CHECK(!s.mouseMode && !s.mouseSgr);
}
static void vtExtensions() {
    Screen s(32,5,10);
    s.feed("\x1b[38:2::1:2:3;48:5:196;58:2:9:8:7;3;4:3;53mA"
           "\x1b[23;24;39;49;55;59mB\x1b[4:2;58;5;10mC\x1b[0mD");
    const auto& a=s.row(0)[0].style;
    CHECK(a.italic && a.overline && a.underline==3 && a.underlineColor==0x090807);
    CHECK(a.fg==0x010203 && a.bg==0xff0000 && !a.bold);
    CHECK(s.row(0)[1].style==Style{});
    CHECK(s.row(0)[2].style.underline==2 && s.row(0)[2].style.underlineColor==AnsiBase+10);
    CHECK(s.row(0)[3].style==Style{});
    s.feed("\x1b[38:2::1:2;4:5mE\x1b[0m");
    CHECK(s.row(0)[4].style.underline==5 && s.row(0)[4].style.fg==Default);
    s.feed("\r\n\x1b(0lq\x1b[3bk\x1b(Bq\r\n\x1b)0\x0ex\x0fx");
    CHECK(s.selection({0,1},{6,2})==L"┌────┐q\r\n│x");
    s.feed("\r\n中\x1b[2b");
    CHECK(s.cursorLine()==L"中中中" && s.cursor().x==6);
    s.feed("\r\t\x1b[2I");
    CHECK(s.cursor().x==24);
    s.feed("\x1b[2Z");
    CHECK(s.cursor().x==8);
    s.feed("\x1b[3g\x1b[6G\x1bH\r\t");
    CHECK(s.cursor().x==5);
    s.feed("\x1b[g\r\t");
    CHECK(s.cursor().x==31);
    s.feed("\x1b[?1004h\x1b[3 q\x1b[?12l");
    CHECK(s.focusEvents && s.cursorStyle==3 && s.cursorBlink==false);
    CHECK(s.feed("\x1b[?1004$p\x1b[?2004$p\x1b[?9999$p\x1b[18t")==
          "\x1b[?1004;1$y\x1b[?2004;2$y\x1b[?9999;0$y\x1b[8;5;32t");
    s.feed("\x1b[?1004l\x1b[0 q");
    CHECK(!s.focusEvents && !s.cursorStyle && !s.cursorBlink.has_value());
    std::cout<<"VT line drawing, tab stops, REP, cursor control and SGR groups OK\n";
}
static void clustersAndTranscript(const std::filesystem::path& path) {
    Screen s(16,4,10);
    std::wstring text=L"👩🏽‍💻🇨🇳1️⃣❤️中文";
    for (char c:utf8(text)) s.feed(std::string(1,c));
    CHECK(s.cursor().x==12 && s.transcript()==text);
    CHECK(s.row(0)[0].text==L"👩🏽‍💻" && s.row(0)[2].text==L"🇨🇳");
    CHECK(s.row(0)[4].text==L"1️⃣" && s.row(0)[6].text==L"❤️");
    for (int col=0;col<12;col+=2)
        CHECK(s.row(0)[col].width==2 && s.row(0)[col+1].width==0);
    CHECK(s.selection({1,0},{3,0})==L"👩🏽‍💻🇨🇳");
    s.resize(5,4);
    CHECK(s.transcript()==text && s.find(L"🇨🇳1️⃣",true).size()==1);
    s.resize(24,4);
    CHECK(s.transcript()==text);
    Screen edge(4,3,10);
    edge.feed("abc❤");
    edge.feed("️Z");
    CHECK(edge.transcript()==L"abc❤️Z" && edge.row(1)[0].width==2 && edge.cursor().x==3);
    Screen inserted(10,2,0);
    inserted.feed("abcd\r\x1b[4h❤");
    inserted.feed("\xef\xb8\x8f");
    CHECK(inserted.transcript()==L"❤️abcd" && inserted.cursor().x==2);
    inserted.feed("\x1b[2;1Htail\x1b[1;10H❤️");
    CHECK(inserted.row(1)[0].width==2 && inserted.cursorLine()==L"❤️tail");
    Screen log(100,2,10);
    log.feed("one\r\n\r\n\x1b[31m中文\x1b[0m\r\nlast\r\n");
    log.scrollView(10);
    CHECK(log.historySize()==3 && log.historyCapacity()<100);
    CHECK(log.transcript()==L"one\r\n\r\n中文\r\nlast");
    auto bytes=utf8(log.transcript());
    writeAtomic(path,bytes,false,true);
    bool refused=false;
    try { writeAtomic(path,"replacement",false,true); } catch (const std::exception&) { refused=true; }
    std::ifstream in(path,std::ios::binary);
    std::string saved(std::istreambuf_iterator<char>(in),{});
    CHECK(refused && saved==bytes);
    in.close();
    log.setHistoryLimit(1);
    CHECK(log.historySize()==1 && log.offset()==1 && log.transcript()==L"中文\r\nlast");
    log.feed("\x1b[?1049hALT");
    CHECK(log.transcript()==L"ALT");
    log.feed("\x1b[?1049l");
    log.setHistoryLimit(0);
    CHECK(log.historySize()==0 && log.transcript()==L"last");
    writeAtomic(path,utf8(log.transcript()),true,true);
    CHECK(std::filesystem::file_size(path)==4);
    std::filesystem::remove(path);
    std::cout<<"Split UTF-8 clusters, history trimming and UTF-8 transcript export OK\n";
}
static void history() {
    Screen s(4,2,2);
    s.feed("12345\r\n67\r\n8\r\n9");
    CHECK(s.historySize()==2);
    s.scrollView(10);
    CHECK(s.offset()==2 && s.selection({0,0},{3,1})==L"5\r\n67");
    CHECK(s.cursorLine()==L"9" && s.offset()==2);
    s.resize(8,2);
    CHECK(s.selection({0,0},{7,1})==L"5\r\n67");
    s.scrollView(-10);
    CHECK(s.row(0)[0].text==L"8");
    s.feed("\x1b[?1049h1\r\n2\r\n3\x1b[?1049l");
    CHECK(s.historySize()==2);
    s.feed("\x1b[3J");
    CHECK(s.historySize()==0 && s.offset()==0);
    s.resize(2,1);
    s.feed("\x1b[H中!"); // wrap from the last column
    CHECK(s.row(0)[0].text==L"!");
    s.feed("\x1b[999999999;999999999H\x1b[999999999P\x1b[999999999L");
    CHECK(s.cursor().x==1 && s.cursor().y==0);
    s.feed("\x1b[H\xf0\x28\x8c\x28");
    CHECK(s.row(0)[0].text==L"\ufffd");
}
static void wrapAndSearch() {
    Screen s(6,4,40);
    s.feed("abcd中文ABCD\r\nend");
    CHECK(s.selection({0,0},{5,2})==L"abcd中文ABCD\r\nend");
    CHECK(s.find(L"abcd",false).size()==2);
    CHECK(s.find(L"abcd",true).size()==1);
    CHECK(s.find(L"中文A",true).size()==1);
    CHECK(s.find(L"ABCDend",true).empty());
    s.resize(4,4);
    CHECK(s.selection({0,0},{3,3})==L"abcd中文ABCD\r\nend");
    s.resize(24,4);
    CHECK(s.selection({0,0},{23,1})==L"abcd中文ABCD\r\nend");
    CHECK(s.cursor().y==1 && s.cursor().x==3);
    s.feed("\r\nnew\r\nother\r\nlast");
    auto hits=s.find(L"中文",true);
    CHECK(hits.size()==1 && hits[0].start.y<0);
    auto pick=s.reveal(hits.front());
    CHECK(s.selection(pick.start,pick.end)==L"中文");
    auto word=s.word({5,pick.start.y});
    CHECK(s.selection(word.start,word.end)==L"abcd中文ABCD");
    s.clearHistory();
    CHECK(s.find(L"中文",true).empty() && !s.offset());
    Screen wideEdge(5,3,10);
    wideEdge.feed("abcd中y");
    CHECK(wideEdge.selection({0,0},{4,1})==L"abcd中y");
    wideEdge.resize(7,3);
    CHECK(wideEdge.selection({0,0},{6,0})==L"abcd中y");
    wideEdge.feed("x");
    CHECK(wideEdge.cursor().y==1);
}
static void connections(const std::filesystem::path& path) {
    auto host=parseRemote(L"dev@[::1]:2200",false,{});
    CHECK(host.user==L"dev" && host.host==L"::1" && host.port==2200);
    CHECK(host.command()==L"--plink -ssh -t -P 2200 -l \"dev\" \"::1\"");
    host.identity=L"C:\\my keys\\%name% & test.ppk";
    CHECK(host.command().find(L"-i \"C:\\my keys\\%name% & test.ppk\"")!=std::wstring::npos);
    for (auto target:{L"",L"-pw",L"x:0",L"x:65536",L"name@host -P 21",L"x:22oops",L"host\"x"}) {
        bool rejected=false;
        try { (void)parseRemote(target,false,{}); } catch (const std::exception&) { rejected=true; }
        CHECK(rejected);
    }
    std::ofstream(path)<<"copy_on_select=true\n[[remote]]\nname='Demo'\nhost='example.org'\nport=2222\nuser='dev'\n";
    auto config=loadSettings(path);
    CHECK(config.copyOnSelect && config.profiles.size()==1);
    auto file=parseRemote(L"Demo",true,config.profiles);
    CHECK(file.sftp && file.port==2222 && file.command().starts_with(L"--psftp -P 2222 "));
    std::filesystem::remove(path);
}
static void colorSchemes(const std::filesystem::path& path) {
    Screen screen(18,3,2);
    screen.feed("\x1b[31;104mA\x1b[38;5;9mB\x1b[38;2;40;80;120mC");
    auto a=screen.row(0)[0].style,b=screen.row(0)[1].style,c=screen.row(0)[2].style;
    CHECK(a.fg==AnsiBase+1 && a.bg==AnsiBase+12 && b.fg==AnsiBase+9);
    CHECK(c.fg==0x285078);
    for (auto& t:themes) {
        CHECK(&findTheme(t.name)==&t);
        CHECK(t.resolve(a.fg,0)==t.ansi[1] && t.resolve(a.bg,0)==t.ansi[12]);
        CHECK(t.resolve(b.fg,0)==t.ansi[9] && t.resolve(c.fg,0)==0x285078);
        CHECK(t.resolve(Default,t.foreground)==t.foreground);
        CHECK(t.surface(0)==t.background && t.surface(100)==t.foreground);
    }
    const std::string profile="# 默认主机\r\n[[remote]]\r\nname='Demo'\r\nhost='example.org'\r\n";
    std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf"<<"font_size = 19\r\n"<<profile;
    for (const auto& t:themes) {
        saveTheme(path,t);
        auto config=loadSettings(path);
        CHECK(config.ansi==t.ansi && config.size==19 && config.profiles.size()==1);
    }
    std::ifstream in(path,std::ios::binary);
    std::string actual(std::istreambuf_iterator<char>(in),{});
    CHECK(actual.ends_with(profile));
    in.close();
    std::filesystem::remove(path);
    saveTheme(path,themes[2]);
    CHECK(loadSettings(path).ansi==themes[2].ansi);
    std::filesystem::remove(path);
}
static void preferences(const std::filesystem::path& path) {
    const std::string tail="# 保留连接\r\n[[remote]]\r\nname='Work'\r\nhost='example.org'\r\n";
    std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf"<<"font_size = 17  # size\r\n"<<tail;
    auto before=loadSettings(path);
    CHECK(!before.rightClickMenu && before.rememberLayout);
    CHECK(before.lineHeight==132 && before.padding==13 && !before.inheritDirectory);
    auto updated=before;
    updated.lineHeight=200;
    updated.padding=0;
    updated.inheritDirectory=true;
    updated.rightClickMenu=true;
    updated.rememberLayout=false;
    updated.size=20;
    updated.cursorShape=CursorShape::underline;
    updated.cursorBlink=true;
    updated.colorEmoji=false;
    updated.ctrlOPreview=false;
    updated.copyOnSelect=true;
    updated.font=L"Consolas";
    updated.shell=L"\"C:\\Program Files\\It's me\\pwsh.exe\" -NoLogo";
    updated.defaultWorkspace=L"C:\\开发\\默认.toml";
    std::swap(updated.keys.letters[0],updated.keys.letters[5]);
    updated.keys.letters[1]=0;
    for (size_t i=0;i<std::size(bindings);++i) if (bindings[i].action==ZoomPane)
        CHECK(updated.keys.assign(i,L'F').has_value());
    savePreferences(path,before,updated);
    auto actual=loadSettings(path);
    CHECK(actual.profiles.size()==1 && actual.size==20 && actual.font==updated.font);
    CHECK(actual.shell==updated.shell && actual.defaultWorkspace==updated.defaultWorkspace);
    CHECK(actual.rightClickMenu && !actual.rememberLayout);
    CHECK(actual.copyOnSelect && !actual.ctrlOPreview && actual.inheritDirectory);
    CHECK(actual.lineHeight==200 && actual.padding==0);
    CHECK(actual.keys.action('F',true)==ZoomPane && actual.keys.action('Z',true)==SwitchPane);
    CHECK(actual.cursorShape==CursorShape::underline && actual.cursorBlink && !actual.colorEmoji);
    CHECK(actual.keys.action('P')==CommandPalette && actual.keys.action('J')==NextPane && !actual.keys.action('T'));
    std::ifstream in(path,std::ios::binary);
    std::string text(std::istreambuf_iterator<char>(in),{});
    CHECK(text.starts_with("\xef\xbb\xbf") && text.ends_with(tail) && text.find("20  # size")!=text.npos);
    in.close();
    updated.keys.letters[1]=L'P';
    bool rejected=false;
    try { savePreferences(path,actual,updated); } catch (const std::exception&) { rejected=true; }
    CHECK(rejected && !loadSettings(path).keys.action('T'));
    std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf"<<"theme = 'My Cmd' # 主题\r\n"
        "background = '#123456'\r\nfont = '中文字体' # 保留\r\nline_height = 100\r\npadding = 40\r\n"
        "key_zoom_pane = 'b'\r\nkey_switch_pane = ''\r\n"<<tail;
    before=loadSettings(path);
    CHECK(before.background==themes.front().background && before.custom.background==0x123456);
    CHECK(before.lineHeight==100 && before.padding==40 && before.keys.action('B',true)==ZoomPane);
    CHECK(!before.keys.action('F',true));
    updated=before;
    updated.name=L"";
    updated.font=L"Consolas";
    updated.keys=Shortcuts{};
    updated.lineHeight=155;
    updated.padding=9;
    savePreferences(path,before,updated);
    actual=loadSettings(path);
    CHECK(!*actual.name && actual.background==0x123456 && actual.font==updated.font);
    CHECK(actual.keys.action('Z',true)==ZoomPane && actual.keys.action('F',true)==SwitchPane);
    CHECK(actual.lineHeight==155 && actual.padding==9 && actual.profiles.size()==1);
    std::ifstream input(path,std::ios::binary);
    std::string edited(std::istreambuf_iterator<char>(input),{});
    CHECK(edited.ends_with(tail) && edited.find("# 保留\r\n")!=edited.npos && edited.find("# 主题\r\n")!=edited.npos);
    input.close();
    saveTheme(path,themes.back());
    auto light=loadSettings(path);
    CHECK(light.background==themes.back().background && light.custom.background==0x123456);
    for (auto bad:{"line_height = 99","line_height = 201","padding = -1","padding = 41",
                  "inherit_directory = 'yes'","key_zoom_pane = 'n'","key_zoom_pane = '12'"}) {
        std::ofstream(path,std::ios::binary)<<bad;
        bool invalid=false;
        try { (void)loadSettings(path); } catch (const std::exception&) { invalid=true; }
        CHECK(invalid);
    }
    std::cout<<"Grouped shortcuts, layout bounds, theme fallback and batch TOML edits OK\n";
    std::filesystem::remove(path);
}
static void documents(const std::filesystem::path& path) {
    std::ofstream(path,std::ios::binary)<<"\xef\xbb\xbf# 中文标题\n\n**Hello** ~~gone~~\n\n- [x] done\n\n"
        "| Name | Value |\n| --- | --- |\n| x | 42 |\n\n~~~cpp\nint main();\n~~~\n";
    auto d=Document::read(path,true);
    CHECK(d.markdown && d.blocks.size()==6);
    CHECK(d.blocks[0].kind==Block::heading && d.blocks[0].cells[0].text==L"中文标题");
    CHECK(d.blocks[1].cells[0].spans.size()==2 && d.blocks[2].marker==L"☑");
    CHECK(d.blocks[3].header && d.blocks[4].cells[1].text==L"42");
    CHECK(d.blocks[5].kind==Block::code && d.blocks[5].cells[0].text==L"int main();");
    CHECK(d.blocks[5].cells[0].spans.at(0).style==Span::keyword);
    auto match=d.findText(L"VALUE",false);
    CHECK(match.size()==1 && match.front().block==3 && match.front().cell==1 && !match.front().start);
    CHECK(d.findText(L"VALUE",true).empty() && d.findText(L"",false).empty());
    CHECK(d.findText(L"Hello gone",true).size()==1 && d.findText(L"**",true).empty());
    d.format(false);
    CHECK(d.blocks[0].cells[0].text==L"# 中文标题");
    CHECK(d.findText(L"**",true).size()==2);
    Document repeated;
    repeated.source=L"🚀中文 中文\n"+std::wstring(30000,L'x');
    repeated.format(false);
    auto hits=repeated.findText(L"中文",true);
    CHECK(hits.size()==2 && hits[0].start==2 && hits[1].start==5);
    CHECK(repeated.findText(L"x",false).size()==10000);
    // GitHub-style bare URLs are resolved after emphasis. All three marks
    // must remain traversable in the UTF-16 build.
    for (auto [mark,style]:{std::pair{L"**",Span::bold},std::pair{L"_",Span::italic},
                            std::pair{L"~~",Span::strike}}) {
        Document nested;
        nested.source=std::wstring(mark)+L"链接 https://example.org/page 结束"+mark;
        nested.format(true);
        const auto& cell=nested.blocks.at(0).cells.at(0);
        CHECK(cell.text==L"链接 https://example.org/page 结束");
        CHECK(cell.spans.size()==2 && cell.spans[0].style==Span::link && cell.spans[1].style==style);
        CHECK(cell.text.substr(cell.spans[0].start,cell.spans[0].length)==L"https://example.org/page");
        CHECK(cell.spans[1].start==0 && cell.spans[1].length==cell.text.size());
    }
    std::ofstream(path,std::ios::binary).write("\xff\xfe\x41\x00\x2d\x4e",6);
    auto plain=Document::read(path,false);
    CHECK(plain.source==L"A中");
    std::ofstream(path,std::ios::binary).write("MZ\0\1",4);
    bool rejected=false;
    try { (void)Document::read(path,false); } catch (...) { rejected=true; }
    CHECK(rejected);
    std::filesystem::remove(path);
}
static void paging(const std::filesystem::path& path) {
    auto verify=[&](const std::wstring& expected) {
        auto first=Document::read(path,true);
        CHECK(first.pages>1 && !first.markdown);
        std::wstring joined;
        for (uintmax_t i=0;i<first.pages;++i) {
            auto page=Document::read(path,true,i);
            CHECK(page.page==i && page.pages==first.pages && page.source.size()<=27000);
            joined+=page.source;
        }
        CHECK(joined==expected);
        CHECK(Document::read(path,true,first.pages+1).page==first.pages-1);
    };
    std::wstring text=L"首";
    for (int i=0;i<45000;++i) text+=L"工作目录 📝 hello world!\r\n";
    std::ofstream(path,std::ios::binary)<<utf8(text);
    verify(text);
    text=std::wstring(24575,L'x')+L"😀"+std::wstring(1100000,L'中');
    std::ofstream(path,std::ios::binary)<<utf8(text);
    verify(text);
    text=std::wstring(12286,L'x')+L"😀"+std::wstring(600000,L'界');
    std::ofstream(path,std::ios::binary).write("\xff\xfe",2).write(
        reinterpret_cast<const char*>(text.data()),std::streamsize(text.size()*2));
    verify(text);
    text=std::wstring(32000,L'\n');
    std::ofstream(path,std::ios::binary)<<utf8(text);
    verify(text);
    std::ofstream(path,std::ios::binary)<<"port = 123 # local\nname = 'test'\n";
    auto code=Document::read(path,false);
    CHECK(code.blocks.at(0).cells.at(0).spans.at(0).style==Span::property);
    CHECK(code.blocks.at(0).cells.at(0).spans.at(1).style==Span::number);
    CHECK(code.blocks.at(0).cells.at(0).spans.at(2).style==Span::comment);
    CHECK(code.blocks.at(1).cells.at(0).spans.at(1).style==Span::literal);
    std::filesystem::remove(path);
}
static void directoryViews(const std::filesystem::path& root) {
    namespace fs=std::filesystem;
    auto dir=root/L"浏览 目录";
    fs::create_directories(dir/L"src");
    auto a=dir/L"alpha.txt",b=dir/L"beta.txt",c=dir/L"README.md";
    std::ofstream(a,std::ios::binary)<<"abcd";
    std::ofstream(b,std::ios::binary)<<"123456789";
    std::ofstream(c,std::ios::binary)<<"1234";
    std::atomic_size_t epoch=4;
    auto listing=listFolder(dir/L"",{},FileOrder::name,epoch,4);
    CHECK(listing.folder==dir);
    auto& items=listing.items;
    CHECK(items.size()==4 && items.front().directory && listing.index==3 && !listing.truncated);
    CHECK(items[1].path==a && items[1].bytes==4 && items[1].modified!=0 && !modifiedText(items[1].modified).empty());
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    auto stamp=(uint64_t(now.dwHighDateTime)<<32)|now.dwLowDateTime;
    CHECK(modifiedText(stamp,true).find(L':')!=std::wstring::npos);
    CHECK(modifiedText(stamp-400ull*24*60*60*10000000,true).size()==7);
    CHECK(listFolder(dir,{},FileOrder::name,epoch,3).items.empty());
    CHECK(listFolder(dir/L"src",{},FileOrder::name,epoch,4).index==-1);
    auto chosen=listFolder(a,{},FileOrder::reverseName,epoch,4);
    CHECK(chosen.index==3 && chosen.items[3].path==a);
    CHECK(orderFiles(items,FileOrder::largest,c)==3 && items[1].path==b && items[2].path==a);
    CHECK(orderFiles(items,FileOrder::smallest,b)==3 && items[1].path==a);
    items[1].modified=700;
    items[2].modified=800;
    items[3].modified=600;
    CHECK(orderFiles(items,FileOrder::newest,b)==3 && items[1].path==c && items.front().directory);
    CHECK(orderFiles(items,FileOrder::oldest,c)==3 && items[1].path==b && items.front().directory);
    CHECK(orderFiles(items,FileOrder::name,dir/L"BETA.txt")==2);
    CHECK(orderFiles(items,FileOrder::name,dir/L"gone")==-1);
    CHECK(fileSizeText(0)==L"0 B" && fileSizeText(1024)==L"1.0 KiB" && fileSizeText(1ull<<40)==L"1.0 TiB");
    CHECK(modifiedText(0).empty());

    CHECK(favoriteFolders().empty());
    setFavorite(dir/L"src",true);
    setFavorite(dir/L"SRC",true);
    setFavorite(dir/L"src"/L"..",true);
    auto folders=favoriteFolders();
    CHECK(folders.size()==2 && folders[0]==dir && folders[1]==dir/L"src");
    CHECK(containsLocation(folders,dir/L"sRc"/L""));
    CHECK(normalizedLocation(dir/L"src"/L".")==dir/L"src");
    CHECK(normalizedLocation(dir.root_path())==dir.root_path());
    HANDLE busy=CreateFileW((localRoot()/L"Favorites.lock").c_str(),GENERIC_WRITE,0,nullptr,
                            CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    CHECK(busy!=INVALID_HANDLE_VALUE);
    bool failed=false;
    try { setFavorite(dir,false); } catch (const std::exception&) { failed=true; }
    CloseHandle(busy);
    CHECK(failed && favoriteFolders()==folders);
    fs::remove(dir/L"src");
    setFavorite(dir/L"src",false);
    setFavorite(dir/L"src",false);
    CHECK(favoriteFolders()==Locations{dir} && fs::exists(a));
    setFavorite(dir,false);
    CHECK(favoriteFolders().empty() && fs::is_directory(dir));
    auto file=localRoot()/L"Favorites.toml";
    std::ofstream(file,std::ios::binary)<<"version = 1\nfolders = ['relative']\n";
    auto before=fs::file_size(file);
    failed=false;
    try { setFavorite(dir,true); } catch (const std::exception&) { failed=true; }
    CHECK(failed && fs::file_size(file)==before);
    fs::remove(file);
    auto managed=workspaceFolder();
    std::ofstream(managed/L"example.TOML")<<"test";
    std::ofstream(managed/L"ignore.txt")<<"test";
    auto paths=namedWorkspaces(managed/L"example.TOML");
    CHECK(paths.size()==1 && paths.front()==managed/L"example.TOML");
    paths=namedWorkspaces(root/L"external.toml");
    CHECK(paths.size()==2 && paths.front()==root/L"external.toml" && paths.back()==managed/L"example.TOML");
    std::cout<<"Directory metadata, six sort orders, favorites locking and workspace discovery OK\n";
}
static void layouts() {
    namespace fs=std::filesystem;
    auto file=localRoot()/L"FileBrowser.toml";
    CHECK(readBrowserLayout()==BrowserLayout{} && !fs::exists(file));
    auto a=readBrowserLayout(),b=a;
    a.width=337;
    b.order=FileOrder::largest;
    b.hidden=true;
    writeBrowserLayout({},a);
    writeBrowserLayout({},b);
    auto actual=readBrowserLayout();
    CHECK(actual.width==337 && actual.hidden && actual.order==FileOrder::largest);
    for (size_t i=0;i<std::size(orderNames);++i) {
        auto next=actual;
        next.order=FileOrder(i);
        writeBrowserLayout(actual,next);
        CHECK(readBrowserLayout()==next);
        actual=next;
    }
    HANDLE lock=CreateFileW((localRoot()/L"FileBrowser.lock").c_str(),GENERIC_WRITE,0,nullptr,
                            CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    CHECK(lock!=INVALID_HANDLE_VALUE);
    bool rejected=false;
    try { writeBrowserLayout(actual,{},true); } catch (const std::exception&) { rejected=true; }
    CloseHandle(lock);
    CHECK(rejected && readBrowserLayout()==actual);
    writeBrowserLayout(actual,{},true);
    CHECK(readBrowserLayout()==BrowserLayout{});
    for (const auto& bad:{"version=1\nwidth=-1\nhidden=false\norder='name'\n",
                         "version=1\nwidth=1000\nhidden=false\norder='newest'\n",
                         "version=1\nwidth=0\nhidden=true\norder='unknown'\n",
                         "version=2\nwidth=240\nhidden=false\norder='name'\n","bad = ["}) {
        std::ofstream(file,std::ios::binary)<<bad;
        rejected=false;
        try { writeBrowserLayout({},a); } catch (const std::exception&) { rejected=true; }
        std::ifstream in(file,std::ios::binary);
        std::string bytes(std::istreambuf_iterator<char>(in),{});
        CHECK(rejected && bytes==bad);
    }
    fs::remove(file);
    std::cout<<"Browser layout merge, six orders, reset, contention and invalid files OK\n";
}
static void snapshots(const std::filesystem::path& root) {
    namespace fs=std::filesystem;
    CHECK(fs::create_directory(root));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str()));
    directoryViews(root);
    layouts();
    Snapshot state;
    {
        Workspace ws;
        CHECK(ws.begin(false,{},state));
        auto& tab=state.tabs.emplace_back();
        tab.nodes.emplace_back().directory=root;
        tab.options={L"开发 \"一\" 🚀",true,false,L"集成测试",4};
        CHECK(cleanTabName(L"  调试\r\n窗口  ")==L"调试窗口");
        CHECK(cleanTabName(std::wstring(MaxTabName-1,L'x')+L"🚀").size()==MaxTabName-1);
        CHECK(cleanTabName(L"   ").empty());
        ws.save(state);
        auto bundle=workspaceFolder()/L"开发.toml";
        exportBundle(bundle,1,false);
        auto saved=readBundle(bundle);
        CHECK(saved.size()==1 && saved[0].tabs.at(0).nodes.at(0).directory==root);
        CHECK(saved[0].tabs[0].options.name==tab.options.name && saved[0].tabs[0].options.pinned);
        CHECK(saved[0].tabs[0].options.group==L"集成测试" && saved[0].tabs[0].options.color==4);
        // No new keys are required for older session records. Normalize a
        // hand-edited order without moving focus to an unrelated tab.
        auto mixed=[&](int current) {
            std::ofstream out(bundle,std::ios::binary);
            out<<"workspace_version=1\n[[windows]]\nversion=1\ncurrent="<<current<<"\n"
               <<"[[windows.tabs]]\nnodes=[{split=0}]\n"
               <<"[[windows.tabs]]\nname='  置顶  '\npinned=true\nzoomed=true\n"
               <<"nodes=[{split=1,ratio=0.4},{split=0},{split=0,focus=true}]\n"
               <<"[[windows.tabs]]\nname='solo'\nzoomed=true\nnodes=[{split=0}]\n";
            out.close();
            return readBundle(bundle).at(0);
        };
        auto migrated=mixed(0);
        CHECK(migrated.current==1 && migrated.tabs[1].options.name.empty() && !migrated.tabs[1].options.pinned);
        CHECK(migrated.tabs[0].options.name==L"置顶" && migrated.tabs[0].options.zoomed);
        CHECK(migrated.tabs[0].nodes[2].focused && !migrated.tabs[2].options.zoomed);
        CHECK(mixed(1).current==0 && mixed(2).current==2);
        std::cout<<"Legacy tabs, Unicode names, pin order, active pane and zoom persistence OK\n";
        std::ofstream(bundle)<<"workspace_version = 1\nwindows = []\n";
        bool badBundle=false;
        try { (void)readBundle(bundle); } catch (const std::exception&) { badBundle=true; }
        CHECK(badBundle);
        auto invalid=state;
        invalid.tabs.resize(MaxTabs+1,state.tabs[0]);
        bool rejected=false;
        try { ws.save(invalid); } catch (const std::exception&) { rejected=true; }
        CHECK(rejected);
        auto path=root/L"MyCmd"/L"Sessions";
        fs::path file;
        for (auto& e:fs::directory_iterator(path)) if (e.path().extension()==L".toml") file=e.path();
        CHECK(!file.empty());
        auto temp=file;
        temp+=L".tmp";
        CHECK(fs::create_directory(temp));
        state.maximized=true;
        rejected=false;
        try { ws.save(state); } catch (const std::exception&) { rejected=true; }
        CHECK(rejected);
        fs::remove(temp);
        ws.save(state);
    }
    {
        Workspace ws;
        Snapshot restored;
        CHECK(ws.begin(true,{},restored));
        CHECK(restored.tabs.size()==1 && restored.maximized && !restored.recovered);
        CHECK(restored.tabs[0].options.pinned && restored.tabs[0].options.name==state.tabs[0].options.name);
        ws.discard();
    }
    CHECK(fs::is_empty(root/L"MyCmd"/L"Sessions"));
    fs::remove_all(root);
}
static void checkThumbnailPixels(const Screen& screen) {
    // Use the production DC render path. A fractional split origin exposes
    // antialiasing seams even on hosts with integral default font metrics.
    constexpr SIZE size{160,128};
    struct Dib {
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP bitmap=nullptr;
        HGDIOBJ old=nullptr;
        ~Dib() {
            if (old) SelectObject(dc,old);
            if (bitmap) DeleteObject(bitmap);
            if (dc) DeleteDC(dc);
        }
    } dib;
    BITMAPINFO info{};
    auto& header=info.bmiHeader;
    header.biSize=sizeof(header);
    header.biWidth=size.cx;
    header.biHeight=-size.cy;
    header.biPlanes=1;
    header.biBitCount=32;
    void* bits=nullptr;
    CHECK(dib.dc);
    dib.bitmap=CreateDIBSection(dib.dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    CHECK(dib.bitmap && bits);
    dib.old=SelectObject(dib.dc,dib.bitmap);
    CHECK(dib.old);
    Renderer renderer;
    Settings settings;
    Rect area{0.25f,0.25f,float(size.cx),float(size.cy)};
    for (UINT dpi:{96,120,144,168,192}) {
        Settings custom;
        custom.font=L"My Cmd Missing Font For Test";
        custom.lineHeight=200;
        custom.padding=7;
        renderer.configure(custom,dpi);
        CHECK(renderer.fontFallback && renderer.line>=32*dpi/96.f && renderer.gutter==std::ceil(7*dpi/96.f));
        renderer.configure(settings,dpi);
        CHECK(renderer.gutter==std::ceil(13*dpi/96.f));
        renderer.begin(nullptr,settings.background,dib.dc,&size);
        renderer.paint(screen,area,settings,false,std::nullopt,true);
        renderer.end(nullptr);
        GdiFlush();
        auto edge=[&](int column){return std::lround(area.x+renderer.gutter+renderer.cell*column);};
        int top=std::lround(area.y+renderer.gutter),height=int(renderer.line);
        CHECK(edge(2)<=size.cx && top+height<=size.cy);
        for (int y=0;y<height;++y) for (int x=edge(0);x<edge(2);++x) {
            auto& style=screen.row(0)[x<edge(1)?0:1].style;
            auto expected=y<(height+1)/2?style.fg:style.bg;
            CHECK((static_cast<const DWORD*>(bits)[(top+y)*size.cx+x]&0xffffff)==expected);
        }
        auto pixel=[&](int x,int y) { return static_cast<const DWORD*>(bits)[y*size.cx+x]&0xffffff; };
        auto paint=[&](const Screen& sample,bool hidden=false) {
            renderer.begin(nullptr,settings.background,dib.dc,&size);
            renderer.paint(sample,area,settings,true,std::nullopt,false,hidden);
            renderer.end(nullptr);
            GdiFlush();
        };
        Screen sample(6,2,0);
        sample.feed("\x1b[38;2;240;120;64m\x1b(0qqq\x1b(B\x1b[0m\x1b[4 q");
        paint(sample);
        CHECK(edge(4)<size.cx);
        int middle=top+(height-int(std::round(renderer.scale)))/2;
        for (int x=edge(0);x<edge(3);++x) CHECK(pixel(x,middle)==0xf07840);
        CHECK(pixel(edge(3),top)==settings.background && pixel(edge(3),top+height-1)==settings.accent);
        sample.feed("\x1b[5 q");
        paint(sample);
        CHECK(pixel(edge(3),top)==settings.accent && pixel(edge(4)-1,top)==settings.background);
        paint(sample,true);
        CHECK(pixel(edge(3),top)==settings.background);
        sample.feed("\x1b[2 q");
        paint(sample);
        CHECK(pixel(edge(3)+1,top+1)!=settings.background);
        sample.feed("\r\x1b[?25l\x1b[58:2::8:200:64;4:2m  ");
        paint(sample);
        int thickness=int(std::round(renderer.scale));
        CHECK(pixel(edge(1),top+height-2*thickness)==0x08c840);
        CHECK(pixel(edge(1),top+height-4*thickness)==0x08c840);
    }
    std::cout<<"Thumbnail pixels, box lines, cursor and underline at 100%, 125%, 150%, 175% and 200% OK\n";
}
static void inlineImages() {
    CHECK(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)));
    // 2 x 2 BMP with red/green above blue/white. Exercise both OSC terminators.
    const std::string bmp="Qk1GAAAAAAAAADYAAAAoAAAAAgAAAAIAAAABABgAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAAA/wAA////AAAAAP8A/wAAAA==";
    Screen s(20,4,8);
    for (auto c:"\x1b]1337;File=width=2;inline=1:"+bmp+"\x1b\\") s.feed(std::string(1,c));
    CHECK(s.row(0)[0].text==L"▀" && s.row(0)[0].style.fg==0xff0000 && s.row(0)[0].style.bg==0x0000ff);
    CHECK(s.row(0)[1].style.fg==0x00ff00 && s.row(0)[1].style.bg==0xffffff);
    checkThumbnailPixels(s);
    s.feed("\x1b]1337;File=inline=0:"+bmp+"\a");
    s.feed("\x1b]1337;File=inline=1:====\a");
    s.feed("\x1b]1337;File=inline=1:"+std::string(MaxInlineSequence,'A')+"\aX");
    CHECK(s.row(0)[2].text==L"X" && s.row(0)[2].style==Style{});
    s.feed("\r\n\x1b]1337;File=inline=1:"+bmp+"\a");
    CHECK(s.row(1)[1].text==L"▀");
    CoUninitialize();
}
static void benchmark() {
    using clock=std::chrono::steady_clock;
    Screen screen(100,30,20000);
    std::string batch;
    for (int i=0;i<20000;++i) batch+="log-"+std::to_string(i)+" 路径 \x1b[32mMATCH\x1b[0m\r\n";
    auto begin=clock::now();
    screen.feed(batch);
    auto parsed=clock::now();
    auto matches=screen.find(L"match",false);
    auto searched=clock::now();
    CHECK(matches.size()==20000);
    CHECK(screen.historyCapacity()<size_t(screen.columns())*screen.historySize()/2);
    auto cached=clock::now();
    for (int i=0;i<1000;++i) screen.reveal(matches[size_t(i)*19]);
    auto end=clock::now();
    auto ms=[](auto elapsed){return std::chrono::duration<double,std::milli>(elapsed).count();};
    std::cout<<"20k rows: feed_ms="<<ms(parsed-begin)<<" scan_ms="<<ms(searched-parsed)
             <<" 1000_cached_reveals_ms="<<ms(end-cached)<<" history_cells="<<screen.historyCapacity()
             <<" full_grid_cells="<<screen.columns()*screen.historySize()<<std::endl;
}
static void input() {
    CHECK(flattenPaste(L"一行\r\n   二行\n\n三行\r\n")==L"一行 二行 三行");
    CHECK(flattenPaste(L"\nhello\tworld\r\n")==L"hello\tworld");
    CHECK(keySequence(VK_UP,false,false,false,true)=="\x1bOA");
    CHECK(keySequence(VK_LEFT,false,true,false,false)=="\x1b[1;5D");
    CHECK(keySequence('C',false,true,false,false)=="\x03");
    CHECK(keySequence(VK_F12,false,false,false,false)=="\x1b[24~");
    CHECK(pasteSequence("a\r\nb\nc",true)=="\x1b[200~a\rb\rc\x1b[201~");
    CHECK(pasteSequence("中\tA\003\033\177B",false)=="中\tAB");
    CHECK(mouseSequence(0,2,9,true,true)=="\x1b[<0;3;10m");
    CHECK(wide(utf8(L"终端 🎨"))==L"终端 🎨");
}
int wmain(int argc,wchar_t** argv) {
    try {
        CHECK(argc==2);
        if (std::wstring_view(argv[1])==L"--benchmark") { benchmark(); return 0; }
        auto settings=loadSettings(argv[1]);
        CHECK(settings.size==16 && settings.history==5000 && settings.accent==0x62D6C2);
        auto path=std::filesystem::temp_directory_path()/("my_cmd_test_"+std::to_string(GetCurrentProcessId())+".toml");
        CHECK(!std::filesystem::exists(path));
        createSettingsIfMissing(path);
        CHECK(std::filesystem::file_size(path)==std::filesystem::file_size(argv[1]));
        CHECK(loadSettings(path).font==settings.font);
        std::ofstream(path)<<"font_size=24\n";
        createSettingsIfMissing(path);
        CHECK(loadSettings(path).size==24);
        std::ofstream(path)<<"font_size=9\n";
        bool rejected=false;
        try { (void)loadSettings(path); } catch(const std::exception&) { rejected=true; }
        std::filesystem::remove(path);
        CHECK(rejected);
        commandCatalog();
        configTransfer(path);
        linksAndFilters();
        navigation();
        connections(path);
        colorSchemes(path);
        preferences(path);
        documents(path);
        parser();
        vtExtensions();
        clustersAndTranscript(path);
        history();
        wrapAndSearch();
        input();
        inlineImages();
        paging(path);
        snapshots(path);
        std::cout<<"Parser, scrollback, keyboard, clipboard formatting and TOML tests passed\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
