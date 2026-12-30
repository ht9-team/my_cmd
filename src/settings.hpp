#pragma once
#include "remote.hpp"
#include "themes.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

struct Settings : Theme {
    Settings() : Theme(themes.front()) {}
    std::wstring shell, font = L"Cascadia Mono";
    std::filesystem::path defaultWorkspace;
    std::vector<Remote> profiles;
    bool copyOnSelect=false;
    int size = 16, history = 5000;
    bool ctrlOPreview=true,ctrlVPaste=true,restoreSessions=true;
};
void saveTheme(const std::filesystem::path& path,const Theme& theme);
Settings loadSettings(const std::filesystem::path& path);
std::wstring wide(std::string_view text);
std::string utf8(std::wstring_view text);
