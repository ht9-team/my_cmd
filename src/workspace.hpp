#pragma once
#include <windows.h>
#include <filesystem>
#include <optional>
#include <vector>
#include <string>

enum class ShellKind { cmd, powershell, pwsh, wsl, fallback, remote };
struct SavedNode {
    int split=0; // Preorder: 0 leaf, 1 side by side, 2 stacked.
    float ratio=0.5f;
    bool focused=false;
    ShellKind shell=ShellKind::cmd;
    std::filesystem::path directory;
};
struct Snapshot {
    int current=0;
    RECT normal{};
    bool maximized=false;
    std::vector<std::vector<SavedNode>> tabs;
};
class Workspace {
    std::filesystem::path root,file;
    HANDLE lock=INVALID_HANDLE_VALUE;
    std::string previous;
    bool claim(const std::wstring& id);
    std::vector<std::wstring> inactive(bool onlyIfFirst) const;
public:
    Workspace()=default;
    Workspace(const Workspace&)=delete;
    ~Workspace();
    bool enabled() const { return lock!=INVALID_HANDLE_VALUE; }
    bool begin(bool resume,const std::wstring& id,Snapshot& saved);
    int reopen() const;
    void save(const Snapshot& state);
    void discard();
};
void setIntegration(bool install);
bool integrationInstalled();
