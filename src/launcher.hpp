#pragma once
#include "panes.hpp"

std::wstring systemExe(const wchar_t* name);
std::wstring defaultCmd();
std::wstring powerShell(bool modern,std::wstring exe={},bool noProfile=false);

// Construct a fresh session or reconstruct a saved split tree. The counter is
// owned by the window and is never rolled back, even if a launch fails.
struct PaneLauncher {
    HWND owner;
    UINT_PTR& counter;
    const Settings& settings;
    int width,height;
    Tree create(std::wstring command={},std::filesystem::path start={}) const;
    Tab restore(const SavedTab& saved,bool& fallback) const;
private:
    Tree rebuild(const std::vector<SavedNode>& nodes,size_t& i,Pane*& selected,bool& fallback) const;
};
