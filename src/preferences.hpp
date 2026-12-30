#pragma once
#include "settings.hpp"
#include <windows.h>
bool showPreferences(HWND parent,const Settings& current);
unsigned showCommands(HWND parent,const Shortcuts& keys);
