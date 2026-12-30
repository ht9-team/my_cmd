#include "settings.hpp"
#include "resources.hpp"
#include "dialogs.h"
#include <windows.h>
#include <algorithm>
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
    read("copy_on_select",result.copyOnSelect);
    read("ctrl_o_preview",result.ctrlOPreview);
    read("ctrl_v_paste",result.ctrlVPaste);
    read("restore_sessions",result.restoreSessions);
    std::string workspace;
    read("default_workspace",workspace);
    if (!workspace.empty()) result.defaultWorkspace=path.parent_path()/wide(workspace);
    if (config.contains("remote")) {
        auto entries=config["remote"].as_array();
        if (!entries || entries->size()>100) throw std::runtime_error("Expected up to 100 [[remote]] tables");
        for (const auto& node:*entries) {
            auto entry=node.as_table();
            if (!entry || entry->contains("password")) throw std::runtime_error("Invalid remote profile. Do not store passwords.");
            auto field=[&](const char* key) {
                if (!entry->contains(key)) return std::wstring{};
                auto value=(*entry)[key].value_exact<std::string>();
                if (!value) throw std::runtime_error(std::string("Expected string: ")+key);
                return wide(*value);
            };
            Remote profile;
            profile.name=field("name");
            profile.host=field("host");
            profile.user=field("user");
            profile.hostKey=field("host_key");
            profile.identity=field("identity");
            if (!profile.identity.empty()) profile.identity=(path.parent_path()/profile.identity).wstring();
            if (entry->contains("port")) {
                auto port=(*entry)["port"].value_exact<int64_t>();
                if (!port || *port<1 || *port>65535) throw std::runtime_error("Invalid remote port");
                profile.port=int(*port);
            }
            profile.validate();
            if (profile.name.empty() || profile.name.find_first_of(L"\r\n\t&")!=profile.name.npos ||
                std::any_of(result.profiles.begin(),result.profiles.end(),[&](const Remote& p){return p.name==profile.name;}))
                throw std::runtime_error("Remote profiles need unique names without control characters or &");
            result.profiles.push_back(std::move(profile));
        }
    }
    number("font_size", result.size, 10, 40);
    number("scrollback", result.history, 0, 20000);
    color("background", result.background);
    color("foreground", result.foreground);
    color("accent", result.accent);
    std::string theme;
    read("theme",theme);
    if (!theme.empty()) static_cast<Theme&>(result)=findTheme(wide(theme));
    return result;
}

// Replace only the TOML value. Keep comments, custom colors, connection
// profiles and the original line endings intact, including a UTF-8 BOM.
void saveTheme(const std::filesystem::path& path,const Theme& theme) {
    const bool existing=std::filesystem::exists(path);
    std::string source;
    if (existing) {
        std::ifstream in(path,std::ios::binary);
        if (!in) throw std::runtime_error("Cannot read settings.toml");
        source.assign(std::istreambuf_iterator<char>(in),{});
        if (in.bad()) throw std::runtime_error("Cannot read settings.toml");
    } else {
        source=resource(IDR_DEFAULT_SETTINGS);
    }
    auto table=toml::parse(source);
    auto literal="'"+utf8(theme.name)+"'";
    const size_t bom=source.starts_with("\xef\xbb\xbf")?3:0;
    if (auto item=table.get("theme")) {
        if (!item->is_string()) throw std::runtime_error("Invalid theme setting");
        auto offset=[&](toml::source_position pos) {
            size_t i=bom;
            for (uint32_t n=1;n<pos.line;++n) {
                auto end=source.find('\n',i);
                if (end==source.npos) throw std::runtime_error("Invalid TOML source range");
                i=end+1;
            }
            for (uint32_t n=1;n<pos.column && i<source.size();++n) {
                ++i;
                while (i<source.size() && (source[i]&0xc0)==0x80) ++i;
            }
            return i;
        };
        auto start=offset(item->source().begin),end=offset(item->source().end);
        source.replace(start,end-start,literal);
    } else {
        source.insert(bom,"theme = "+literal+(source.find("\r\n")!=source.npos?"\r\n":"\n"));
    }
    if (toml::parse(source)["theme"].value_or(std::string{})!=utf8(theme.name))
        throw std::runtime_error("Cannot update theme");
    auto temp=path;
    temp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
    HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create settings file");
    DWORD n=0;
    bool ok=source.size()<=MAXDWORD && WriteFile(h,source.data(),DWORD(source.size()),&n,nullptr)
        && n==source.size() && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH|(existing?MOVEFILE_REPLACE_EXISTING:0))) {
        DeleteFileW(temp.c_str());
        throw std::runtime_error("Cannot save settings.toml");
    }
}
