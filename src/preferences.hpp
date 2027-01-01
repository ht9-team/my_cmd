#pragma once
#include "settings.hpp"
#include <windows.h>
#include <optional>
bool showPreferences(HWND parent,const Settings& current);
std::optional<std::wstring> editTabName(HWND parent,const Theme& theme,std::wstring initial);
