#pragma once
#include <windows.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include "actions.hpp"
#include "dialogs.h"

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
    template<class Condition> void wait(Condition ready,const char* description,bool quiet=false,DWORD timeout=8000) {
        auto deadline=GetTickCount64()+timeout;
        while (GetTickCount64()<deadline) {
            if (ready()) {
                if (!quiet) std::cout<<description<<" OK"<<std::endl;
                return;
            }
            if (!pi.hProcess) { Sleep(50); continue; }
            if (WaitForSingleObject(pi.hProcess,50)==WAIT_OBJECT_0) {
                DWORD status=0;
                GetExitCodeProcess(pi.hProcess,&status);
                std::cerr<<"Unexpected GUI exit 0x"<<std::hex<<status<<std::dec<<std::endl;
                break;
            }
        }
        if (window) std::wcerr<<L"Timed out in window "<<pi.dwProcessId<<L": "<<caption()<<std::endl;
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
    void send(UINT msg,WPARAM wp,LPARAM lp=0) {
        DWORD_PTR result=0;
        if (!SendMessageTimeoutW(window,msg,wp,lp,SMTO_ABORTIFHUNG,3500,&result))
            throw std::runtime_error("Window is not responding");
    }
    void type(const std::wstring& command,bool keyboard=false) {
        for (wchar_t c:command) send(WM_CHAR,c);
        // Keep synthetic characters and CR in the same queue for multi-command scenarios.
        if (!keyboard) return send(WM_CHAR,L'\r');
        PostMessageW(window,WM_KEYDOWN,VK_RETURN,1);
        PostMessageW(window,WM_KEYUP,VK_RETURN,1);
    }
    std::wstring caption() {
        wchar_t text[1024]{};
        GetWindowTextW(window,text,1024);
        return text;
    }
};
bool checkClipboard(HWND owner,const wchar_t* expected=L"回显成功 ABC-42");
int capture(HWND window,const char* name,int px=-1,int py=-1);
void nameTab(App& app,const wchar_t* name);
HWND filterPanes(App& app,const wchar_t* query,int expected);
void checkContextMenu(App& app,UINT msg,WPARAM wp,LPARAM lp);
void checkTabManagement(const wchar_t* exe);
