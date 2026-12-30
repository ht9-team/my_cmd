#pragma once
#include <filesystem>
#include <string_view>

std::string_view resource(int id);
void createSettingsIfMissing(const std::filesystem::path& path);
