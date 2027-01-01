#pragma once
#include "commands.hpp"
#include <windows.h>

enum class Popup { main,launch,tab,terminal };
// The caller owns the returned menu and all attached submenus.
HMENU createMenu(Popup kind,const Settings& settings,const CommandState& state);
unsigned showMenu(HWND owner,POINT client,Popup kind,const Settings& settings,const CommandState& state);
