#pragma once
#include <array>
#include <cstdint>
#include <string_view>

struct Theme {
    const wchar_t* name;
    uint32_t background, foreground, accent;
    std::array<uint32_t,16> ansi;
    bool light() const;
    uint32_t surface(int percent) const;
    uint32_t resolve(uint32_t value,uint32_t fallback) const;
};
inline constexpr int themeCount=25;
extern const std::array<Theme,themeCount> themes;
const Theme& findTheme(std::wstring_view name);
