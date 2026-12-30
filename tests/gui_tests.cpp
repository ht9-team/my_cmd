#include <windows.h>
#include "actions.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

struct App {
    PROCESS_INFORMATION pi{};
    HWND window=nullptr;
    ~App() {
        if (!pi.hProcess) return;
        if (window) PostMessageW(window,WM_CLOSE,0,0);
        if (WaitForSingleObject(pi.hProcess,2000)==WAIT_TIMEOUT) TerminateProcess(pi.hProcess,1);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    template<class Condition> void wait(Condition ready,const char* description) {
        for (int i=0;i<160;++i) {
            if (ready()) { std::cout<<description<<" OK"<<std::endl; return; }
            if (WaitForSingleObject(pi.hProcess,50)==WAIT_OBJECT_0) break;
        }
        throw std::runtime_error(description);
    }
    void launch(const wchar_t* exe,const std::wstring& args=L"cmd.exe /D /Q") {
        std::wstring command=L"\""+std::wstring(exe)+L"\" "+args;
        STARTUPINFOW si{sizeof(si)};
        if (!CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))
            throw std::runtime_error("CreateProcess");
        wait([&] {
            EnumWindows([](HWND w,LPARAM context)->BOOL {
                auto& app=*reinterpret_cast<App*>(context);
                DWORD id=0;
                GetWindowThreadProcessId(w,&id);
                if (id!=app.pi.dwProcessId || !IsWindowVisible(w)) return TRUE;
                wchar_t name[80]{};
                GetClassNameW(w,name,80);
                if (std::wstring(name)==L"MyCmdWindow") { app.window=w; return FALSE; }
                return TRUE;
            },reinterpret_cast<LPARAM>(this));
            return window!=nullptr;
        },"Win32 window");
    }
    void send(UINT msg,WPARAM wp) {
        DWORD_PTR result=0;
        if (!SendMessageTimeoutW(window,msg,wp,0,SMTO_ABORTIFHUNG,3500,&result))
            throw std::runtime_error("Window is not responding");
    }
    void type(const std::wstring& command) {
        for (wchar_t c:command) send(WM_CHAR,c);
        PostMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        PostMessageW(window,WM_KEYUP,VK_RETURN,1);
    }
    std::wstring caption() {
        wchar_t text[1024]{};
        GetWindowTextW(window,text,1024);
        return text;
    }
};
// Launched inside the packaged terminal to exercise the real UTF-16/UTF-8 boundary.
// Checking both the console input and selected screen text catches errors in either direction.
static int probe() {
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE),output=GetStdHandle(STD_OUTPUT_HANDLE);
    if (!SetConsoleTitleW(L"PROBE_READY")) return 11;
    wchar_t line[128]{};
    DWORD n=0;
    if (!ReadConsoleW(input,line,127,&n,nullptr) || !std::wstring(line,n).starts_with(L"中文输入")) return 12;
    constexpr wchar_t response[]=L"\r\n回显成功 ABC-42\r\n";
    if (!WriteConsoleW(output,response,DWORD(std::size(response)-1),&n,nullptr)) return 13;
    if (!SetConsoleTitleW(L"中文回显成功")) return 14;
    return ReadConsoleW(input,line,127,&n,nullptr) ? 0 : 15;
}
static bool checkClipboard() {
    if (!OpenClipboard(nullptr)) return false;
    HANDLE h=GetClipboardData(CF_UNICODETEXT);
    auto text=static_cast<const wchar_t*>(GlobalLock(h));
    bool ok=text && std::wstring(text).find(L"回显成功 ABC-42")!=std::wstring::npos;
    if (text) GlobalUnlock(h);
    CloseClipboard();
    return ok;
}
static void checkPackage(App& app,const wchar_t* exe) {
    wchar_t testExe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,testExe,MAX_PATH);
    app.launch(exe,L"\""+std::wstring(testExe)+L"\" --probe");
    app.wait([&]{return app.caption().find(L"PROBE_READY")!=std::wstring::npos;},"Packaged GUI with settings.toml");
    app.type(L"中文输入");
    app.wait([&]{return app.caption().find(L"中文回显成功")!=std::wstring::npos;},"UTF-16 to ConPTY and back");
    app.wait([&]{
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard();
    },"Chinese screen selection copied as Unicode");
    app.type(L"done");
    if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Probe shutdown");
    DWORD code=1;
    if (!GetExitCodeProcess(app.pi.hProcess,&code) || code!=0) throw std::runtime_error("Probe exit status");
}
int wmain(int argc,wchar_t** argv) {
    if (argc==2 && std::wstring(argv[1])==L"--probe") return probe();
    if (argc!=2 && argc!=3) return 2;
    App app;
    try {
        if (argc==3 && std::wstring(argv[2])==L"--package") {
            checkPackage(app,argv[1]);
            return 0;
        }
        app.launch(argv[1]);
        auto file=std::filesystem::temp_directory_path()/("test_my_cmd_"+std::to_string(app.pi.dwProcessId)+".txt");
        std::filesystem::remove(file);
        app.type(L"echo mycmd-interactive>\""+file.wstring()+L"\"");
        app.wait([&] {
            std::ifstream in(file);
            std::string text;
            return (in>>text) && text=="mycmd-interactive";
        },"Interactive shell via ConPTY");
        std::filesystem::remove(file);
        app.type(L"title MYCMD_OUTPUT_OK");
        app.wait([&]{return app.caption().find(L"MYCMD_OUTPUT_OK")!=std::wstring::npos;},"Shell output via OSC");
        MoveWindow(app.window,20,20,880,540,TRUE);
        app.send(WM_COMMAND,NewTab);
        app.wait([&]{return app.caption().find(L"[2/2]")!=std::wstring::npos;},"New tab");
        app.send(WM_COMMAND,Right);
        app.wait([&]{return app.caption().find(L"(2)")!=std::wstring::npos;},"Split");
        app.send(WM_COMMAND,ClosePane);
        app.send(WM_COMMAND,ClosePane);
        app.wait([&]{return app.caption().find(L"MYCMD_OUTPUT_OK")!=std::wstring::npos;},"Original session preserved");
        app.type(L"exit 0");
        if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Shell shutdown");
        DWORD code=1;
        GetExitCodeProcess(app.pi.hProcess,&code);
        if (code!=0) throw std::runtime_error("Unexpected exit code");
        std::cout<<"Normal exit OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"Failed: "<<e.what()<<", Win32 error "<<GetLastError()<<"\n";
        std::wcerr<<L"Last caption: "<<app.caption()<<L"\n";
        return 1;
    }
}
