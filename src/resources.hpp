#pragma once
#include <filesystem>
#include <string_view>

std::string_view resource(int id);
void createSettingsIfMissing(const std::filesystem::path& path);
void writeAtomic(const std::filesystem::path& file,std::string_view text,bool overwrite=true,bool external=false);
