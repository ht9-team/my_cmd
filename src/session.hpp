#pragma once
#include <windows.h>
#include <memory>
#include <optional>
#include <string>

constexpr UINT OutputReady = WM_APP + 1;
struct Output {
    std::string bytes;
    std::optional<DWORD> exitCode;
};

// A single ConPTY and shell. The window receives only numeric IDs, never borrowed pointers.
class Session {
public:
    Session(HWND window, UINT_PTR id, const std::wstring& command, int columns, int rows, const std::wstring& directory);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    void resize(int columns, int rows);
    void send(std::string bytes);
    Output read();
    std::wstring workingDirectory() const;
private:
    struct Impl;
    std::shared_ptr<Impl> io;
    PTP_WAIT processWait=nullptr;
};
