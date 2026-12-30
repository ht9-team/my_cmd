#pragma once
#include "renderer.hpp"

namespace clipboard {
bool writeText(HWND owner,const std::wstring& text);
std::wstring readText(HWND owner);
bool hasImage();
SIZE copyImage(HWND owner,Renderer& renderer,const Screen& screen,const Settings& settings,
               const std::optional<Selection>& selection);
std::filesystem::path saveImage(HWND owner);
}
