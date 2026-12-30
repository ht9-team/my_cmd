#include "session.hpp"
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
struct Handle {
    HANDLE h=nullptr;
    ~Handle() { if (h) CloseHandle(h); }
};
DWORD handles() {
    DWORD count=0;
    if (!GetProcessHandleCount(GetCurrentProcess(),&count)) throw std::runtime_error("handle count");
    return count;
}
void consoleOnly() {
    Handle input,writer,reader,output;
    if (!CreatePipe(&input.h,&writer.h,nullptr,0) || !CreatePipe(&reader.h,&output.h,nullptr,0))
        throw std::runtime_error("create pipes");
    HPCON console=nullptr;
    if (FAILED(CreatePseudoConsole({80,24},input.h,output.h,0,&console)))
        throw std::runtime_error("create pseudoconsole");
    ClosePseudoConsole(console);
}
void processOnly() {
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    wchar_t cmd[]=L"cmd.exe /d /c exit 0";
    if (!CreateProcessW(nullptr,cmd,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))
        throw std::runtime_error("start cmd");
    Handle process{pi.hProcess},thread{pi.hThread};
    if (WaitForSingleObject(process.h,5000)!=WAIT_OBJECT_0) throw std::runtime_error("cmd exit");
}
void waitOnly() {
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    auto wait=CreateThreadpoolWait([](PTP_CALLBACK_INSTANCE,void*,PTP_WAIT,TP_WAIT_RESULT){},nullptr,nullptr);
    if (!event.h || !wait) throw std::runtime_error("threadpool wait");
    SetThreadpoolWait(wait,event.h,nullptr);
    SetThreadpoolWait(wait,nullptr,nullptr);
    WaitForThreadpoolWaitCallbacks(wait,TRUE);
    CloseThreadpoolWait(wait);
}
void shell(bool normalExit) {
    // A message-only window would add GUI handles. Poll the session's
    // output directly and discard notifications on the current thread.
    Session session(nullptr,1,L"cmd.exe /d /q",80,24,L"");
    session.send("echo READY\r");
    bool ready=false;
    std::string output;
    for (int i=0;i<500;++i) {
        auto result=session.read();
        output+=result.bytes;
        if (!ready && output.find("READY")!=output.npos) {
            if (!normalExit) return;
            ready=true;
            session.send("exit 0\r");
        }
        if (result.exitCode) {
            if (!ready || *result.exitCode) throw std::runtime_error("unexpected shell exit");
            return;
        }
        Sleep(10);
    }
    throw std::runtime_error("session did not respond");
}
template<class Action> void measure(const char* label,Action action) {
    action();
    Sleep(200);
    auto before=handles();
    for (int i=0;i<12;++i) action();
    Sleep(400);
    auto after=handles();
    std::cout<<"Session handles "<<label<<" x12: "<<before<<"->"<<after<<" delta="<<int(after)-int(before)<<std::endl;
}
}
int main() try {
    measure("worker",[]{std::thread([]{}).join();});
    measure("pool wait",waitOnly);
    measure("process",processOnly);
    measure("ConPTY without child",consoleOnly);
    measure("interactive close",[]{shell(false);});
    measure("normal exit",[]{shell(true);});
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<std::endl;
    return 1;
}
