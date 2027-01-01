#pragma once
#include "remote.hpp"
#include "themes.hpp"
#include "shortcuts.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

enum class CursorShape { bar,block,underline };
inline constexpr const wchar_t* cursorNames[]={L"bar",L"block",L"underline"};

struct Settings : Theme {
    Settings() : Theme(themes.front()) {}
    Shortcuts keys;
    Theme custom=themes.front();
    std::wstring shell, font = L"Cascadia Mono";
    std::filesystem::path defaultWorkspace;
    std::vector<Remote> profiles;
    bool copyOnSelect=false,inheritDirectory=false;
    bool rightClickMenu=false,rememberLayout=true;
    int size=16,history=5000,lineHeight=132,padding=13;
    bool ctrlOPreview=true,ctrlVPaste=true,restoreSessions=true;
    CursorShape cursorShape=CursorShape::bar;
    bool cursorBlink=false,colorEmoji=true;
};
struct SettingsFile {
    std::string bytes;
    Settings values;
};
SettingsFile readSettingsFile(const std::filesystem::path& source,const std::filesystem::path& destination);
void installSettingsFile(const std::filesystem::path& destination,std::string_view bytes);
void exportSettingsFile(const std::filesystem::path& path,const std::filesystem::path& destination);
void saveTheme(const std::filesystem::path& path,const Theme& theme);
Settings loadSettings(const std::filesystem::path& path);
std::wstring wide(std::string_view text);
std::string utf8(std::wstring_view text);
void savePreferences(const std::filesystem::path& path,const Settings& before,const Settings& updated);
