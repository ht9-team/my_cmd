#include <windows.h>
#include "actions.hpp"
#include <filesystem>
#include <cwchar>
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
            if (WaitForSingleObject(pi.hProcess,50)==WAIT_OBJECT_0) {
                DWORD status=0;
                GetExitCodeProcess(pi.hProcess,&status);
                std::cerr<<"Unexpected GUI exit 0x"<<std::hex<<status<<std::dec<<std::endl;
                break;
            }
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
static int probe(const wchar_t* eventName) {
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE),output=GetStdHandle(STD_OUTPUT_HANDLE);
    if (!SetConsoleTitleW(L"PROBE_READY")) return 11;
    wchar_t line[128]{};
    DWORD n=0;
    if (!ReadConsoleW(input,line,127,&n,nullptr) || !std::wstring(line,n).starts_with(L"中文输入")) return 12;
    constexpr wchar_t response[]=L"\r\n回显成功 ABC-42\r\n";
    if (!WriteConsoleW(output,response,DWORD(std::size(response)-1),&n,nullptr)) return 13;
    if (!SetConsoleTitleW(L"中文回显成功")) return 14;
    HANDLE gate=OpenEventW(SYNCHRONIZE,FALSE,eventName);
    if (!gate) return 15;
    auto status=WaitForSingleObject(gate,20000);
    CloseHandle(gate);
    return status==WAIT_OBJECT_0 ? 0 : 16;
}
static bool checkClipboard(HWND expectedOwner,const wchar_t* expected=L"回显成功 ABC-42") {
    if (GetClipboardOwner()!=expectedOwner) return false;
    if (!OpenClipboard(nullptr)) return false;
    HANDLE h=GetClipboardData(CF_UNICODETEXT);
    auto text=h ? static_cast<const wchar_t*>(GlobalLock(h)) : nullptr;
    bool ok=text && std::wstring(text).find(expected)!=std::wstring::npos;
    if (text) {
        static bool reported=false;
        auto value=std::wstring(text);
        auto marker=value.find(L"SSH-OK");
        if (marker!=std::wstring::npos && !ok && !reported && std::wstring(expected).starts_with(L"SSH-OK")) {
            reported=true;
            std::cerr<<"SSH response UTF-16:";
            for (wchar_t ch:value.substr(marker,19)) std::cerr<<" "<<std::hex<<int(ch);
            std::cerr<<std::dec<<std::endl;
        }
        GlobalUnlock(h);
    }
    CloseClipboard();
    return ok;
}
static void checkPackage(App& app,const wchar_t* exe) {
    wchar_t testExe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,testExe,MAX_PATH);
    std::wstring name=L"Local\\MyCmdTest_"+std::to_wstring(GetCurrentProcessId());
    HANDLE gate=CreateEventW(nullptr,TRUE,FALSE,name.c_str());
    if (!gate) throw std::runtime_error("Could not create probe completion event");
    app.launch(exe,L"\""+std::wstring(testExe)+L"\" --probe "+name);
    app.wait([&]{return app.caption().find(L"PROBE_READY")!=std::wstring::npos;},"Packaged GUI with settings.toml");
    app.type(L"中文输入");
    app.wait([&]{return app.caption().find(L"中文回显成功")!=std::wstring::npos;},"UTF-16 to ConPTY and back");
    app.wait([&]{
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard(app.window);
    },"Chinese screen selection copied as Unicode");
    SetEvent(gate);
    if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Probe shutdown");
    CloseHandle(gate);
    DWORD code=1;
    if (!GetExitCodeProcess(app.pi.hProcess,&code) || code!=0) throw std::runtime_error("Probe exit status");
}
static void checkRemote(App& app,const wchar_t* exe) {
    app.launch(exe,L"--ssh Loop");
    bool confirmed=false;
    auto waitText=[&](const wchar_t* marker,const char* description) {
        app.wait([&] {
            app.send(WM_COMMAND,SelectScreen);
            app.send(WM_COMMAND,Copy);
            if (!confirmed && checkClipboard(app.window,L"Press Return")) {
                confirmed=true;
                app.type(L"");
            }
            return checkClipboard(app.window,marker);
        },description);
    };
    waitText(L"REMOTE-READY","SSH shell requested a PTY");
    app.type(L"test-input");
    waitText(L"SSH-OK 中文回显","Interactive SSH and UTF-8 output");
    MoveWindow(app.window,15,15,650,390,TRUE);
    waitText(L"SIZE-UPDATED","Remote PTY resize");
    app.type(L"finish");
    if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Remote shutdown");
}
int wmain(int argc,wchar_t** argv) {
    if (argc==3 && std::wstring(argv[1])==L"--probe") return probe(argv[2]);
    if (argc!=2 && argc!=3) return 2;
    App app;
    try {
        if (argc==3 && std::wstring(argv[2])==L"--remote") {
            checkRemote(app,argv[1]);
            return 0;
        }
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
