#pragma once
#include "commands.hpp"
#include <windows.h>
#include <functional>

struct PickerRow {
    unsigned id;
    std::wstring title,group,detail;
};
using PickerRows=std::vector<PickerRow>;
using PickerFilter=std::function<PickerRows(std::wstring_view,bool)>;
unsigned showPicker(HWND parent,const Theme& theme,const wchar_t* title,const wchar_t* prompt,
                    const PickerFilter& choices,std::wstring_view seed={},bool* matchCase=nullptr,
                    const wchar_t* confirm=L"定位",unsigned limit=256,unsigned preferred=0);
unsigned showCommands(HWND parent,const Settings& settings,const CommandState& state);
