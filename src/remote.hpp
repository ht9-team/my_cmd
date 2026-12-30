#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct Remote {
    std::wstring name, host, user, identity, hostKey;
    int port=22;
    bool sftp=false;
    void validate() const;
    std::wstring command(const std::filesystem::path& tools) const;
    std::wstring label() const;
};
Remote parseRemote(std::wstring_view target,bool sftp,const std::vector<Remote>& profiles);
std::filesystem::path appDirectory();
void exposeBundledTools();
