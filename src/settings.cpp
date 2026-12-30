#include "settings.hpp"
#include <windows.h>
#include <toml++/toml.hpp>
#include <charconv>
#include <fstream>
#include <stdexcept>

std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), n);
    return result;
}
std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), n, nullptr, nullptr);
    return result;
}
Settings loadSettings(const std::filesystem::path& path) {
    Settings result;
    if (!std::filesystem::exists(path)) return result;
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open settings.toml");
    auto config = toml::parse(in);
    auto read = [&]<class T>(const char* key, T& value) {
        if (!config.contains(key)) return;
        auto parsed = config[key].value_exact<T>();
        if (!parsed) throw std::runtime_error(std::string("Wrong type for ") + key);
        value = *parsed;
    };
    auto number = [&](const char* key, int& value, int min, int max) {
        int64_t n = value;
        read(key, n);
        if (n < min || n > max) throw std::runtime_error(std::string("Out of range: ") + key);
        value = int(n);
    };
    auto color = [&](const char* key, uint32_t& target) {
        if (!config.contains(key)) return;
        std::string s;
        read(key, s);
        if (s.size() == 7 && s.front() == '#') {
            auto end = s.data() + s.size();
            auto [ptr, ec] = std::from_chars(s.data()+1, end, target, 16);
            if (ec == std::errc{} && ptr == end) return;
        }
        throw std::runtime_error(std::string("Expected #RRGGBB for ") + key);
    };
    std::string shell, font = utf8(result.font);
    read("shell", shell);
    read("font", font);
    result.shell = wide(shell);
    result.font = wide(font);
    number("font_size", result.size, 10, 40);
    number("scrollback", result.history, 0, 20000);
    color("background", result.background);
    color("foreground", result.foreground);
    color("accent", result.accent);
    return result;
}
