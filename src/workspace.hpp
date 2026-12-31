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
inline constexpr size_t MaxTabs=128,MaxPanes=256,MaxPerTab=16;
inline constexpr size_t MaxTabName=64;
std::wstring cleanTabName(std::wstring text);
struct TabOptions {
    std::wstring name;
    bool pinned=false,zoomed=false;
};
struct SavedTab {
    std::vector<SavedNode> nodes;
    TabOptions options;
};
struct Snapshot {
    int current=0;
    RECT normal{};
    bool maximized=false,recovered=false;
    std::vector<SavedTab> tabs;
};
class Workspace {
    std::filesystem::path root,file;
    HANDLE lock=INVALID_HANDLE_VALUE;
    std::string previous;
    bool repair=false;
    bool claim(const std::wstring& id);
    std::vector<std::wstring> inactive(bool onlyIfFirst) const;
public:
    Workspace()=default;
    Workspace(const Workspace&)=delete;
    ~Workspace();
    bool enabled() const { return lock!=INVALID_HANDLE_VALUE; }
    bool begin(bool resume,const std::wstring& id,Snapshot& saved,bool explicitRestore=false);
    int reopen() const;
    void save(const Snapshot& state);
    void discard();
};
void setIntegration(bool install);
enum class Integration { absent, partial, installed };
Integration integrationStatus();

std::filesystem::path workspaceFolder();
std::vector<Snapshot> readBundle(const std::filesystem::path& path);
void exportBundle(const std::filesystem::path& path,size_t expected,bool overwrite);
void launchBundle(const std::filesystem::path& path,size_t begin,size_t end);
