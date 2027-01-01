#pragma once
#include "dialog_style.hpp"
#include "dialog_filter.hpp"
#include "shortcuts.hpp"

class KeyEditor {
    HWND dialog=nullptr,list=nullptr;
    Shortcuts draft;
    DialogFilter input;
    size_t selected() const;
    void details(std::wstring_view note={}) const;
    void refresh(size_t preferred,std::wstring_view note={}) const;
    void assign(wchar_t letter);
public:
    explicit KeyEditor(const Shortcuts& initial):draft(initial) {}
    void init(HWND dlg);
    void show() const;
    bool command(int id,int code);
    void paint(const DRAWITEMSTRUCT& item,const DialogStyle& style) const;
    const Shortcuts& value() const { return draft; }
};
