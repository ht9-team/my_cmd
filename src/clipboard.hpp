#pragma once
#include "renderer.hpp"
struct IWICBitmapSource;

namespace clipboard {
bool writeText(HWND owner,const std::wstring& text);
std::wstring readText(HWND owner);
bool hasImage();
void copyBitmap(HWND owner,IWICBitmapSource* bitmap);
SIZE copyImage(HWND owner,Renderer& renderer,const Screen& screen,const Settings& settings,
               const std::optional<Selection>& selection);
std::filesystem::path saveImage(HWND owner);
}
