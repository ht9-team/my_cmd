#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>

// Serialize read/modify/replace across independent My Cmd processes. Windows
// drops the lock when the handle closes, including on abnormal process exit.
class LocalWriteLock {
    HANDLE handle;
public:
    explicit LocalWriteLock(const std::filesystem::path& path)
        :handle(CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,OPEN_ALWAYS,FILE_FLAG_DELETE_ON_CLOSE,nullptr)) {
        if (handle==INVALID_HANDLE_VALUE) throw std::runtime_error("无法锁定本地文件，请稍后重试");
    }
    LocalWriteLock(const LocalWriteLock&)=delete;
    LocalWriteLock& operator=(const LocalWriteLock&)=delete;
    ~LocalWriteLock() { CloseHandle(handle); }
};
