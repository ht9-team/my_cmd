#pragma once
#include <filesystem>
#include <vector>

using Locations=std::vector<std::filesystem::path>;
std::filesystem::path localRoot();
bool sameLocation(const std::filesystem::path& a,const std::filesystem::path& b);
bool containsLocation(const Locations& paths,const std::filesystem::path& path);
Locations favoriteFolders();
void setFavorite(const std::filesystem::path& folder,bool saved);
Locations namedWorkspaces(const std::filesystem::path& startup);
