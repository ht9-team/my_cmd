#include "session.hpp"
#include <array>
#include <winternl.h>
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <cwchar>

namespace {
struct Handle {
    HANDLE h = nullptr;
    ~Handle() { reset(); }
    void reset() { if (h) CloseHandle(std::exchange(h,nullptr)); }
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
void checked(BOOL ok, const char* operation) {
    if (!ok) throw std::system_error(int(GetLastError()),std::system_category(),operation);
}
// Pass profile arguments as data in a per-session environment. The shell
// sees only a fixed command, even for paths containing %, & or spaces.
std::wstring remoteEnvironment(const std::wstring& command) {
    auto block=GetEnvironmentStringsW();
    checked(block!=nullptr,"GetEnvironmentStrings");
    std::unique_ptr<wchar_t,decltype(&FreeEnvironmentStringsW)> owner(block,FreeEnvironmentStringsW);
    std::wstring entry=L"MY_CMD_REQUEST="+command, result;
    bool inserted=false;
    for (auto p=block; *p; p+=wcslen(p)+1) {
        if (!_wcsnicmp(p,L"MY_CMD_REQUEST=",15)) continue;
        if (!inserted && _wcsicmp(p,entry.c_str())>0) {
            result.append(entry).push_back(L'\0');
            inserted=true;
        }
        result.append(p).push_back(L'\0');
    }
    if (!inserted) result.append(entry).push_back(L'\0');
    return result; // std::wstring supplies the second terminating NUL.
}
struct Attributes {
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~Attributes() {
        if (list) {
            DeleteProcThreadAttributeList(list);
            HeapFree(GetProcessHeap(),0,list);
        }
    }
    void init(HPCON console) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr,1,0,&size);
        auto memory = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(),0,size));
        if (!memory) throw std::bad_alloc{};
        if (!InitializeProcThreadAttributeList(memory,1,0,&size)) {
            DWORD error = GetLastError();
            HeapFree(GetProcessHeap(),0,memory);
            throw std::system_error(int(error),std::system_category(),"InitializeProcThreadAttributeList");
        }
        list = memory;
        checked(UpdateProcThreadAttribute(list,0,PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
            console,sizeof(HPCON),nullptr,nullptr),"Attach ConPTY");
    }
};
}
struct Session::Impl {
    HWND window;
    UINT_PTR id;
    HPCON console = nullptr;
    Handle input, output, process, job;
    std::mutex mutex;
    std::condition_variable changed;
    std::string writes;
    Output pending;
    std::optional<COORD> dimensions;
    bool stopping = false, abandoned = false, notified = false;

    Impl(HWND hwnd, UINT_PTR key) : window(hwnd), id(key) {}
    ~Impl() { if (console) ClosePseudoConsole(console); }
    void launch(const std::wstring& command, COORD size,const std::wstring& directory) {
        Handle childIn, childOut, thread;
        checked(CreatePipe(&childIn.h,&input.h,nullptr,0),"Input pipe");
        checked(CreatePipe(&output.h,&childOut.h,nullptr,0),"Output pipe");
        HRESULT hr = CreatePseudoConsole(size,childIn.h,childOut.h,0,&console);
        if (FAILED(hr)) throw std::system_error(int(hr),std::system_category(),"CreatePseudoConsole");
        childIn.reset();
        childOut.reset();
        Attributes attributes;
        attributes.init(console);
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.lpAttributeList = attributes.list;
        PROCESS_INFORMATION pi{};
        std::wstring line = command, environment;
        if (command.starts_with(L"--plink ") || command.starts_with(L"--psftp ")) {
            // A GUI-subsystem binary needs a console owner to attach to.
            // START /B /WAIT keeps cmd in the ConPTY for the tool's lifetime.
            wchar_t system[MAX_PATH]{};
            UINT n=GetSystemDirectoryW(system,MAX_PATH);
            checked(n && n<MAX_PATH,"GetSystemDirectory");
            line=L"\""+std::wstring(system)+LR"(\cmd.exe" /D /V:OFF /C start "" /B /WAIT "%MY_CMD_EXE%" --remote-session)";
            environment=remoteEnvironment(command);
        }
        checked(CreateProcessW(nullptr,line.data(),nullptr,nullptr,FALSE,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT,
            environment.empty()?nullptr:environment.data(),directory.empty()?nullptr:directory.c_str(),&startup.StartupInfo,&pi),"CreateProcessW");
        process.h = pi.hProcess;
        thread.h = pi.hThread;
        job.h = CreateJobObjectW(nullptr,nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job.h && (!SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&info,sizeof(info))
                || !AssignProcessToJobObject(job.h,process.h))) job.reset();
        if (ResumeThread(thread.h) == DWORD(-1)) {
            DWORD error = GetLastError();
            TerminateProcess(process.h,1);
            throw std::system_error(int(error),std::system_category(),"ResumeThread");
        }
    }
    void notify() {
        if (!abandoned && !notified) notified = PostMessageW(window,OutputReady,id,0) != 0;
    }
    void drain() {
        std::array<char,32768> data;
        DWORD n;
        while (ReadFile(output.h,data.data(),DWORD(data.size()),&n,nullptr) && n) {
            std::unique_lock lock(mutex);
            changed.wait(lock,[&] { return abandoned || pending.bytes.size() < 1024*1024; });
            if (!abandoned) {
                pending.bytes.append(data.data(),n);
                notify();
            }
        }
        std::unique_lock lock(mutex);
        if (!abandoned) {
            DWORD status = 1;
            GetExitCodeProcess(process.h,&status);
            pending.exitCode = status;
            notify();
        }
    }
    void pump() {
        for (;;) {
            std::unique_lock lock(mutex);
            changed.wait(lock,[&] { return stopping || dimensions || !writes.empty(); });
            if (stopping) break;
            auto size = std::exchange(dimensions,std::nullopt);
            auto bytes = std::exchange(writes,{});
            lock.unlock();
            if (size) ResizePseudoConsole(console,*size);
            for (size_t pos=0;pos<bytes.size();) {
                DWORD n;
                if (!WriteFile(input.h,bytes.data()+pos,DWORD(std::min<size_t>(bytes.size()-pos,16384)),
                               &n,nullptr) || n == 0) break;
                pos += n;
            }
        }
        // On Windows 10 closing a pseudoconsole can wait for its output pipe to drain.
        // The reader stays alive and consumes the last frame while this worker closes it.
        input.reset();
        ClosePseudoConsole(std::exchange(console,nullptr));
    }
    void stop(bool detach) {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            abandoned |= detach;
        }
        changed.notify_all();
        if (detach) {
            if (job.h) TerminateJobObject(job.h,1);
            else TerminateProcess(process.h,1);
        }
    }
};
Session::Session(HWND window, UINT_PTR id, const std::wstring& command, int columns, int rows, const std::wstring& directory)
    : io(std::make_shared<Impl>(window,id)) {
    io->launch(command,{SHORT(columns),SHORT(rows)},directory);
    try {
        std::thread([state=io]{state->pump();}).detach();
        std::thread([state=io]{state->drain();}).detach();
        processWait=CreateThreadpoolWait([](PTP_CALLBACK_INSTANCE,void* state,PTP_WAIT,TP_WAIT_RESULT) {
            static_cast<Impl*>(state)->stop(false);
        },io.get(),nullptr);
        checked(processWait!=nullptr,"CreateThreadpoolWait");
        SetThreadpoolWait(processWait,io->process.h,nullptr);
    } catch (...) {
        io->stop(true);
        throw;
    }
}
Session::~Session() {
    // Stop further callbacks before releasing the shared owner of their context.
    SetThreadpoolWait(processWait,nullptr,nullptr);
    WaitForThreadpoolWaitCallbacks(processWait,TRUE);
    CloseThreadpoolWait(processWait);
    io->stop(true);
}
void Session::send(std::string bytes) {
    if (bytes.empty()) return;
    std::lock_guard lock(io->mutex);
    if (!io->stopping) {
        io->writes += bytes;
        io->changed.notify_all();
    }
}
void Session::resize(int columns, int rows) {
    std::lock_guard lock(io->mutex);
    io->dimensions = COORD{SHORT(columns),SHORT(rows)};
    io->changed.notify_all();
}
Output Session::read() {
    std::lock_guard lock(io->mutex);
    io->notified = false;
    io->changed.notify_all();
    return std::exchange(io->pending,{});
}

// GetCurrentDirectoryW only reports the calling process. Query just the directory
// field of the x64 shell we created, using its existing handle. Older or
// incompatible process layouts fall back to the pane's last known directory.
std::wstring Session::workingDirectory() const {
    auto child=io->process.h;
    BOOL wow=FALSE;
    if (!child || !IsWow64Process(child,&wow) || wow) return {};
    using Query=NTSTATUS(NTAPI*)(HANDLE,PROCESSINFOCLASS,PVOID,ULONG,PULONG);
    static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationProcess"));
    PROCESS_BASIC_INFORMATION info{};
    if (!query || query(child,ProcessBasicInformation,&info,sizeof(info),nullptr)<0 || !info.PebBaseAddress) return {};
    PRTL_USER_PROCESS_PARAMETERS parameters=nullptr;
    if (!ReadProcessMemory(child,&info.PebBaseAddress->ProcessParameters,&parameters,sizeof(parameters),nullptr)
        || !parameters) return {};
    // The SDK exposes the fields before ImagePathName as reserved.
    static_assert(offsetof(RTL_USER_PROCESS_PARAMETERS,ImagePathName)==0x60);
    auto cwd=reinterpret_cast<const BYTE*>(parameters)+0x38;
    UNICODE_STRING name{};
    if (!ReadProcessMemory(child,cwd,&name,sizeof(name),nullptr) || !name.Buffer ||
        !name.Length || name.Length>name.MaximumLength || name.Length%sizeof(wchar_t)) return {};
    std::wstring result(name.Length/sizeof(wchar_t),L'\0');
    if (!ReadProcessMemory(child,name.Buffer,result.data(),name.Length,nullptr) ||
        result.find(L'\0')!=result.npos) return {};
    return result;
}
