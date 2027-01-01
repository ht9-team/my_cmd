#pragma once
#include "settings.hpp"
#include <windows.h>

inline constexpr wchar_t ClassName[]=L"MyCmdWindow";
inline constexpr UINT SaveWindowMessage=WM_APP+2;
struct Totals { size_t saved=0,failed=0; };
Totals saveOpenWindows();
void captureBundle(const std::filesystem::path& path,bool overwrite);
std::filesystem::path fileArgument(std::wstring name);
bool anotherWindow(HWND current);
std::wstring workspaceAction(HWND owner,unsigned action,const Settings& settings);
std::filesystem::path chooseFavorite(HWND owner,const Theme& theme,const std::filesystem::path& current);
