#pragma once
#include "settings.hpp"
#include <windows.h>
#include <optional>
bool showPreferences(HWND parent,const Settings& current);
std::optional<std::wstring> editTabName(HWND parent,std::wstring initial);
