#pragma once
#include <windows.h>
#include <string>
#include <stdexcept>

struct NativeMenu {
    HMENU handle=CreatePopupMenu();
    NativeMenu() { if (!handle) throw std::runtime_error("无法创建菜单"); }
    ~NativeMenu() { if (handle) DestroyMenu(handle); }
    NativeMenu(const NativeMenu&)=delete;
    NativeMenu& operator=(const NativeMenu&)=delete;
    unsigned show(HWND owner,POINT client) const {
        ClientToScreen(owner,&client);
        return TrackPopupMenu(handle,TPM_RETURNCMD|TPM_RIGHTBUTTON,client.x,client.y,0,owner,nullptr);
    }
    void separator() const { AppendMenuW(handle,MF_SEPARATOR,0,nullptr); }
    void add(unsigned id,const std::wstring& title,bool enabled=true) const {
        AppendMenuW(handle,MF_STRING|(enabled?MF_ENABLED:MF_GRAYED),id,title.c_str());
    }
    void submenu(const wchar_t* title,NativeMenu& child) const {
        if (!AppendMenuW(handle,MF_POPUP,reinterpret_cast<UINT_PTR>(child.handle),title))
            throw std::runtime_error("无法创建子菜单");
        child.handle=nullptr;
    }
};
