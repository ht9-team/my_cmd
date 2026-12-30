#include <windows.h>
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
template<class Action> int measure(const char* label,Action action) {
    action();
    Sleep(200);
    auto before=handles();
    for (int i=0;i<12;++i) action();
    Sleep(400);
    auto after=handles();
    std::cout<<"Session handles "<<label<<" x12: "<<before<<"->"<<after<<" delta="<<int(after)-int(before)<<std::endl;
    return int(after)-int(before);
}
}
unsigned measureSessionHandles(bool compareNative) {
    // Windows Server 2022 build 20348 can retain one kernel handle per
    // CreatePseudoConsole/ClosePseudoConsole pair, even without a shell.
    // Require a repeatable control, independent of the GUI process.
    measure("worker",[]{std::thread([]{}).join();});
    measure("pool wait",waitOnly);
    measure("process",processOnly);
    auto first=measure("ConPTY without child",consoleOnly);
    auto second=measure("ConPTY repeat",consoleOnly);
    if (compareNative && first==12 && second==12) {
        std::cout<<"::warning::Native ConPTY retained one handle per call in both control batches"<<std::endl;
        return 1;
    }
    if (first>2 || second>2) throw std::runtime_error("Unexpected native ConPTY handle growth");
    return 0;
}
