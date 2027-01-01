#pragma once
#include <filesystem>
#include <vector>

using Locations=std::vector<std::filesystem::path>;
std::filesystem::path localRoot();
std::filesystem::path normalizedLocation(std::filesystem::path path);
bool sameLocation(const std::filesystem::path& a,const std::filesystem::path& b);
bool containsLocation(const Locations& paths,const std::filesystem::path& path);
Locations favoriteFolders();
void setFavorite(const std::filesystem::path& folder,bool saved);
Locations namedWorkspaces(const std::filesystem::path& startup);
