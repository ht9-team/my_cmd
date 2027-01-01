#pragma once
#include "themes.hpp"
#include <windows.h>
#include <string>

// Per-dialog resources. Native edits, lists and check boxes keep their Win32
// accessibility and keyboard handling, including the system high contrast mode.
struct DialogStyle {
    COLORREF panel=0,field=0,ink=0,muted=0,accent=0,selected=0,highlight=0,onAccent=0;
    HBRUSH background=nullptr,input=nullptr;
    bool contrast=false;
    DialogStyle()=default;
    DialogStyle(const DialogStyle&)=delete;
    DialogStyle& operator=(const DialogStyle&)=delete;
    ~DialogStyle();
    void init(HWND dlg,const Theme& theme);
    INT_PTR control(UINT msg,WPARAM wp,LPARAM lp) const;
    void button(const DRAWITEMSTRUCT& item,bool tab=false,bool current=false) const;
    void row(const DRAWITEMSTRUCT& item,std::wstring_view title,std::wstring_view group,
             std::wstring_view detail) const;
};
std::wstring dialogText(HWND dlg,int id);
void fitListRows(HWND dlg,int id,int count);
