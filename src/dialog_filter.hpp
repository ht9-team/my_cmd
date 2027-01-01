#pragma once
#include <windows.h>

// The owning dialog keeps this object alive until its child edit is destroyed.
class DialogFilter {
    WNDPROC original=nullptr;
    int results=0,editor=0;
    bool composing=false;
    static LRESULT CALLBACK handle(HWND edit,UINT msg,WPARAM wp,LPARAM lp);
    void move(HWND dlg,WPARAM key) const;
public:
    void attach(HWND dlg,int field,int list,int editSelection=0);
};
