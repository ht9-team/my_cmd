#include "settings.hpp"
#include "local_state.hpp"
#include "resources.hpp"
#include "dialogs.h"
#include <windows.h>
#include <algorithm>
#include <toml++/toml.hpp>
#include <charconv>
#include <fstream>
#include <stdexcept>
#include <sstream>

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
static Settings parseSettings(const toml::table& config,const std::filesystem::path& path,bool importing=false) {
    Settings result;
    bool recognized=false;
    auto read = [&]<class T>(const char* key, T& value) {
        if (!config.contains(key)) return;
        recognized=true;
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
    for (size_t i=0;i<std::size(bindings);++i) {
        std::string name=std::string("key_")+bindings[i].key;
        if (!config.contains(name)) continue;
        std::string value;
        read(name.c_str(),value);
        if (value.size()>1) throw std::runtime_error("快捷键必须为单个字母或空字符串");
        if (!value.empty() && value[0]>='a' && value[0]<='z') value[0]-='a'-'A';
        result.keys.letters[i]=value.empty()?0:wchar_t(value[0]);
    }
    result.keys.validate();
    read("shell", shell);
    read("font", font);
    result.shell = wide(shell);
    result.font = wide(font);
    read("copy_on_select",result.copyOnSelect);
    read("right_click_menu",result.rightClickMenu);
    read("remember_browser_layout",result.rememberLayout);
    read("inherit_directory",result.inheritDirectory);
    read("ctrl_o_preview",result.ctrlOPreview);
    read("ctrl_v_paste",result.ctrlVPaste);
    read("restore_sessions",result.restoreSessions);
    read("cursor_blink",result.cursorBlink);
    read("color_emoji",result.colorEmoji);
    std::string shape="bar";
    read("cursor_shape",shape);
    auto cursor=wide(shape);
    auto choice=std::find(std::begin(cursorNames),std::end(cursorNames),cursor);
    if (choice==std::end(cursorNames)) throw std::runtime_error("cursor_shape 必须为 bar、block 或 underline");
    result.cursorShape=CursorShape(choice-std::begin(cursorNames));
    std::string workspace;
    read("default_workspace",workspace);
    if (!workspace.empty()) result.defaultWorkspace=path.parent_path()/wide(workspace);
    if (config.contains("remote")) {
        recognized=true;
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
    number("line_height",result.lineHeight,100,200);
    number("padding",result.padding,0,40);
    color("background", result.background);
    color("foreground", result.foreground);
    color("accent", result.accent);
    std::string theme;
    read("theme",theme);
    result.custom=result;
    if (!theme.empty()) static_cast<Theme&>(result)=findTheme(wide(theme));
    else if (config.contains("theme") || config.contains("background") || config.contains("foreground") || config.contains("accent"))
        result.name=L"";
    if (importing && (!recognized || config.contains("windows") || config.contains("tabs")))
        throw std::runtime_error("没有识别到 My Cmd 设置，请选择 settings.toml 或其备份");
    return result;
}

Settings loadSettings(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    std::ifstream in(path,std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open settings.toml");
    return parseSettings(toml::parse(in),path);
}

namespace {
std::string readBytes(const std::filesystem::path& path) {
    auto size=std::filesystem::file_size(path);
    if (size>4*1024*1024) throw std::runtime_error("配置文件超过 4 MiB");
    std::string bytes(size_t(size),'\0');
    std::ifstream in(path,std::ios::binary);
    if (!in.read(bytes.data(),std::streamsize(size)) || in.peek()!=EOF || in.bad())
        throw std::runtime_error("配置读取失败或文件正在变化");
    return bytes;
}
std::filesystem::path sibling(std::filesystem::path path,const wchar_t* suffix) { return path+=suffix; }
}
SettingsFile readSettingsFile(const std::filesystem::path& source,const std::filesystem::path& destination) {
    SettingsFile file;
    file.bytes=readBytes(source);
    file.values=parseSettings(toml::parse(file.bytes),destination,true);
    return file;
}
void installSettingsFile(const std::filesystem::path& destination,std::string_view bytes) {
    // Commit exactly the bytes the user reviewed, even if the chosen file was replaced.
    (void)parseSettings(toml::parse(bytes),destination,true);
    LocalWriteLock lock(sibling(destination,L".lock"));
    bool existing=std::filesystem::exists(destination);
    auto previous=existing?readBytes(destination):std::string(resource(IDR_DEFAULT_SETTINGS));
    if (existing && previous==bytes) return;
    writeAtomic(sibling(destination,L".bak"),previous,true,true);
    writeAtomic(destination,bytes,existing,true);
}
void exportSettingsFile(const std::filesystem::path& path,const std::filesystem::path& destination) {
    for (const auto& protectedFile:{path,sibling(path,L".bak")}) {
        if (!_wcsicmp(protectedFile.lexically_normal().c_str(),destination.lexically_normal().c_str()) ||
            (std::filesystem::exists(destination) && std::filesystem::exists(protectedFile) &&
             std::filesystem::equivalent(protectedFile,destination)))
            throw std::runtime_error("请另选位置，避免覆盖现用设置或备份");
    }
    auto bytes=std::filesystem::exists(path)?readBytes(path):std::string(resource(IDR_DEFAULT_SETTINGS));
    (void)parseSettings(toml::parse(bytes),path);
    writeAtomic(destination,bytes,true,true);
}

// Replace only the TOML value. Keep comments, custom colors, connection
// profiles and the original line endings intact, including a UTF-8 BOM.
using Changes=std::vector<std::pair<std::string,std::string>>;
static void saveValues(const std::filesystem::path& path,const Changes& changes) {
    if (changes.empty()) return;
    LocalWriteLock lock(sibling(path,L".lock"));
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
    const size_t bom=source.starts_with("\xef\xbb\xbf")?3:0;
    std::vector<size_t> lines{bom};
    for (size_t i=bom;i<source.size();++i) if (source[i]=='\n') lines.push_back(i+1);
    auto offset=[&](toml::source_position pos) {
        if (!pos.line || pos.line>lines.size()) throw std::runtime_error("Invalid TOML source range");
        size_t i=lines[pos.line-1];
        for (uint32_t n=1;n<pos.column && i<source.size();++n) {
            ++i;
            while (i<source.size() && (source[i]&0xc0)==0x80) ++i;
        }
        return i;
    };
    // All ranges refer to the original UTF-8 document. Apply them backwards
    // so changing a value never shifts any unprocessed byte offsets.
    auto table=toml::parse(source);
    struct Patch { size_t begin,end; std::string_view value; };
    std::vector<Patch> patches;
    std::string additions;
    const char* newline=source.find("\r\n")!=source.npos?"\r\n":"\n";
    for (const auto& [name,literal]:changes) {
        if (auto item=table.get(name)) {
            const auto& range=item->source();
            patches.push_back({offset(range.begin),offset(range.end),literal});
        } else additions+=name+" = "+literal+newline;
    }
    std::sort(patches.begin(),patches.end(),[](auto& a,auto& b){return a.begin>b.begin;});
    size_t limit=source.size();
    for (const auto& patch:patches) {
        if (patch.end>limit || patch.begin>=patch.end) throw std::runtime_error("Invalid TOML patch range");
        source.replace(patch.begin,patch.end-patch.begin,patch.value);
        limit=patch.begin;
    }
    source.insert(bom,additions);
    (void)parseSettings(toml::parse(source),path);
    writeAtomic(path,source,existing,true);
}

static std::string quotedValue(std::wstring_view value) {
    std::ostringstream text;
    text<<toml::value{utf8(value)};
    return text.str();
}
void saveTheme(const std::filesystem::path& path,const Theme& theme) {
    saveValues(path,{{"theme",quotedValue(theme.name)}});
}
void savePreferences(const std::filesystem::path& path,const Settings& before,const Settings& updated) {
    Changes changes;
    auto string=[&](std::string name,const std::wstring& a,const std::wstring& b) {
        if (a!=b) changes.emplace_back(std::move(name),quotedValue(b));
    };
    auto flag=[&](const char* name,bool a,bool b) {
        if (a!=b) changes.emplace_back(name,b?"true":"false");
    };
    if (updated.size!=before.size) changes.emplace_back("font_size",std::to_string(updated.size));
    if (updated.lineHeight!=before.lineHeight) changes.emplace_back("line_height",std::to_string(updated.lineHeight));
    if (updated.padding!=before.padding) changes.emplace_back("padding",std::to_string(updated.padding));
    string("theme",before.name,updated.name);
    if (updated.history!=before.history) changes.emplace_back("scrollback",std::to_string(updated.history));
    string("font",before.font,updated.font);
    string("shell",before.shell,updated.shell);
    string("default_workspace",before.defaultWorkspace.wstring(),updated.defaultWorkspace.wstring());
    flag("restore_sessions",before.restoreSessions,updated.restoreSessions);
    flag("copy_on_select",before.copyOnSelect,updated.copyOnSelect);
    flag("right_click_menu",before.rightClickMenu,updated.rightClickMenu);
    flag("remember_browser_layout",before.rememberLayout,updated.rememberLayout);
    flag("inherit_directory",before.inheritDirectory,updated.inheritDirectory);
    flag("ctrl_o_preview",before.ctrlOPreview,updated.ctrlOPreview);
    flag("ctrl_v_paste",before.ctrlVPaste,updated.ctrlVPaste);
    flag("cursor_blink",before.cursorBlink,updated.cursorBlink);
    flag("color_emoji",before.colorEmoji,updated.colorEmoji);
    if (before.cursorShape!=updated.cursorShape)
        changes.emplace_back("cursor_shape",quotedValue(cursorNames[size_t(updated.cursorShape)]));
    updated.keys.validate();
    for (size_t i=0;i<std::size(bindings);++i) {
        auto c=updated.keys.letters[i];
        if (c!=before.keys.letters[i])
            changes.emplace_back(std::string("key_")+bindings[i].key,quotedValue(c?std::wstring(1,c):L""));
    }
    saveValues(path,changes);
}
