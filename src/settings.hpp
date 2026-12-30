#pragma once
#include "remote.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

struct Settings {
    std::wstring shell, font = L"Cascadia Mono";
    std::vector<Remote> profiles;
    bool copyOnSelect=false;
    int size = 16, history = 5000;
    uint32_t background = 0x10151F, foreground = 0xDAE3EF, accent = 0x62D6C2;
};
Settings loadSettings(const std::filesystem::path& path);
std::wstring wide(std::string_view text);
std::string utf8(std::wstring_view text);
