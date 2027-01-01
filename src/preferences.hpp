#pragma once
#include "settings.hpp"
#include "workspace.hpp"
#include <windows.h>
#include <optional>
void transferConfig(HWND dlg,int command);
bool showPreferences(HWND parent,const Settings& current);
std::optional<TabOptions> editTabName(HWND parent,const Theme& theme,TabOptions initial,const std::vector<std::wstring>& groups);
