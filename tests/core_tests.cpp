#include "screen.hpp"
#include "keys.hpp"
#include "settings.hpp"
#include "resources.hpp"
#include <windows.h>
#include <iostream>
#include <fstream>
#include <stdexcept>
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } while (false)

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
static void history() {
    Screen s(4,2,2);
    s.feed("12345\r\n67\r\n8\r\n9");
    CHECK(s.historySize()==2);
    s.scrollView(10);
    CHECK(s.offset()==2 && s.selection({0,0},{3,1})==L"5\r\n67");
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
static void input() {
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
        connections(path);
        parser();
        history();
        wrapAndSearch();
        input();
        std::cout<<"Parser, scrollback, keyboard, clipboard formatting and TOML tests passed\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
