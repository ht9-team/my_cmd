#pragma once
#include "settings.hpp"
#include <windows.h>
#include <functional>
#include <optional>
#include <utility>
#include <vector>
using PickerRows=std::vector<std::pair<unsigned,std::wstring>>;
using PickerFilter=std::function<PickerRows(std::wstring_view,bool)>;
unsigned showPicker(HWND parent,const wchar_t* title,const wchar_t* prompt,const PickerFilter& choices,
                    std::wstring_view seed={},bool* matchCase=nullptr);
bool showPreferences(HWND parent,const Settings& current);
unsigned showCommands(HWND parent,const Shortcuts& keys);
std::optional<std::wstring> editTabName(HWND parent,std::wstring initial);
