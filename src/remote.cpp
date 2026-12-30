#include "remote.hpp"
#include <windows.h>
#include <algorithm>
#include <cwctype>
#include <stdexcept>

std::filesystem::path appDirectory() {
    std::wstring file(32768,L'\0');
    DWORD n=GetModuleFileNameW(nullptr,file.data(),DWORD(file.size()));
    if (!n || n>=file.size()) throw std::runtime_error("Cannot determine application directory");
    file.resize(n);
    return std::filesystem::path(file).parent_path();
}
void exposeBundledTools() {
    auto tools=appDirectory()/L"tools";
    if (!std::filesystem::is_directory(tools)) return;
    auto path=tools.wstring();
    std::wstring previous(GetEnvironmentVariableW(L"PATH",nullptr,0),L'\0');
    if (!previous.empty()) {
        DWORD n=GetEnvironmentVariableW(L"PATH",previous.data(),DWORD(previous.size()));
        previous.resize(n);
        path+=L";"+previous;
    }
    // Only this process and its descendants see the bundled tool directory.
    SetEnvironmentVariableW(L"PATH",path.c_str());
    SetEnvironmentVariableW(L"MY_CMD_TOOLS",tools.c_str());
    SetEnvironmentVariableW(L"MY_CMD_SESSION",L"1");
}
void Remote::validate() const {
    auto bad=[](const std::wstring& arg) {
        return arg.starts_with(L'-') || arg.find_first_of(L"\"\\\r\n\t ")!=arg.npos ||
            std::any_of(arg.begin(),arg.end(),[](wchar_t ch){return ch<32;});
    };
    if (host.empty() || host.size()>255 || bad(host) ||
        host.find_first_not_of(L"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ:.-_%")!=host.npos)
        throw std::runtime_error("请填写主机名、IPv4 或 IPv6 地址。");
    if (bad(user) || user.find(L'@')!=user.npos) throw std::runtime_error("请检查用户名。");
    if (port<1 || port>65535) throw std::runtime_error("端口应在 1 至 65535 之间。");
    if (!identity.empty() && (identity.find_first_of(L"\"\r\n")!=identity.npos ||
        identity.find(L'\0')!=identity.npos || identity.ends_with(L'\\') || identity.starts_with(L'-')))
        throw std::runtime_error("请检查 PPK 密钥文件路径。");
    if (!hostKey.empty() && (!hostKey.starts_with(L"SHA256:") ||
        hostKey.size()<50 || hostKey.size()>51 ||
        hostKey.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=",7)!=hostKey.npos))
        throw std::runtime_error("主机指纹应为 SHA256 格式。");
}
std::wstring Remote::command(const std::filesystem::path& tools) const {
    validate();
    auto exe=tools/(sftp?L"psftp.exe":L"plink.exe");
    std::wstring cmd=L"\""+exe.wstring()+L"\"";
    if (!sftp) cmd+=L" -ssh -t";
    cmd+=L" -P "+std::to_wstring(port);
    if (!user.empty()) cmd+=L" -l \""+user+L"\"";
    if (!identity.empty()) cmd+=L" -i \""+identity+L"\"";
    if (!hostKey.empty()) cmd+=L" -hostkey \""+hostKey+L"\"";
    return cmd+L" \""+host+L"\"";
}
std::wstring Remote::label() const {
    return std::wstring(sftp?L"SFTP  ":L"SSH  ")+(name.empty()?host:name);
}
Remote parseRemote(std::wstring_view target,bool sftp,const std::vector<Remote>& profiles) {
    for (auto profile:profiles) if (!profile.name.empty() && profile.name==target) {
        profile.sftp=sftp;
        profile.validate();
        return profile;
    }
    Remote result;
    result.sftp=sftp;
    if (auto at=target.find(L'@'); at!=target.npos) {
        if (!at) throw std::runtime_error("Missing username");
        result.user=target.substr(0,at);
        target.remove_prefix(at+1);
    }
    if (target.starts_with(L'[')) {
        auto close=target.find(L']');
        if (close==target.npos) throw std::runtime_error("Expected [IPv6]:port");
        result.host=target.substr(1,close-1);
        target.remove_prefix(close+1);
    } else {
        auto end=target.find(L':');
        if (end!=target.rfind(L':')) end=target.npos;
        result.host=target.substr(0,end);
        target.remove_prefix(result.host.size());
    }
    if (!target.empty()) {
        if (target.front()!=L':' || target.size()<2 || target.size()>6 ||
            target.find_first_not_of(L"0123456789",1)!=target.npos) throw std::runtime_error("Invalid port");
        result.port=std::stoi(std::wstring(target.substr(1)));
    }
    result.validate();
    return result;
}
