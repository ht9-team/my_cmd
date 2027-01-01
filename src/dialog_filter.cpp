#include "dialog_filter.hpp"
#include <algorithm>
#include <stdexcept>

namespace {
constexpr wchar_t property[]=L"MyCmd.DialogFilter";
bool navigation(WPARAM key) {
    return key==VK_UP || key==VK_DOWN || key==VK_PRIOR || key==VK_NEXT;
}
}
void DialogFilter::attach(HWND dlg,int field,int list,int editSelection) {
    results=list;
    editor=editSelection;
    auto edit=GetDlgItem(dlg,field);
    if (!SetPropW(edit,property,this)) throw std::runtime_error("无法初始化搜索输入框");
    original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(handle)));
    if (!original) {
        RemovePropW(edit,property);
        throw std::runtime_error("无法初始化搜索键盘操作");
    }
}
void DialogFilter::move(HWND dlg,WPARAM key) const {
    auto list=GetDlgItem(dlg,results);
    int count=int(SendMessageW(list,LB_GETCOUNT,0,0));
    if (count<=0) return;
    int i=int(SendMessageW(list,LB_GETCURSEL,0,0));
    if (key==VK_UP || key==VK_DOWN) i=(i+count+(key==VK_DOWN?1:-1))%count;
    else {
        RECT area{};
        GetClientRect(list,&area);
        int height=std::max(1,int(SendMessageW(list,LB_GETITEMHEIGHT,0,0)));
        int page=std::max(1,int(area.bottom)/height);
        i=std::clamp(i+(key==VK_NEXT?page:-page),0,count-1);
    }
    SendMessageW(list,LB_SETCURSEL,i,0);
    // LB_SETCURSEL does not notify the parent about programmatic changes.
    SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(results,LBN_SELCHANGE),reinterpret_cast<LPARAM>(list));
}
LRESULT CALLBACK DialogFilter::handle(HWND edit,UINT msg,WPARAM wp,LPARAM lp) {
    auto self=static_cast<DialogFilter*>(GetPropW(edit,property));
    if (!self) return DefWindowProcW(edit,msg,wp,lp);
    auto original=self->original;
    if (msg==WM_NCDESTROY) {
        SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
        RemovePropW(edit,property);
        return CallWindowProcW(original,edit,msg,wp,lp);
    }
    if (msg==WM_IME_STARTCOMPOSITION) self->composing=true;
    if (msg==WM_IME_ENDCOMPOSITION) self->composing=false;
    bool all=wp=='A' && (GetKeyState(VK_CONTROL)&0x8000);
    if (msg==WM_GETDLGCODE && (navigation(wp) || wp==VK_RETURN || all)) return DLGC_WANTMESSAGE;
    if (self->composing) return CallWindowProcW(original,edit,msg,wp,lp);
    if (msg==WM_KEYDOWN && all) { SendMessageW(edit,EM_SETSEL,0,-1); return 0; }
    if (msg==WM_CHAR && (wp==VK_RETURN || wp==1)) return 0;
    if (msg==WM_KEYDOWN && wp==VK_RETURN) {
        auto dlg=GetParent(edit);
        if (!self->editor) PostMessageW(dlg,WM_COMMAND,IDOK,0);
        else if (auto combo=GetDlgItem(dlg,self->editor);IsWindowEnabled(combo)) SetFocus(combo);
        return 0;
    }
    if (msg==WM_KEYDOWN && navigation(wp)) {
        self->move(GetParent(edit),wp);
        return 0;
    }
    return CallWindowProcW(original,edit,msg,wp,lp);
}
