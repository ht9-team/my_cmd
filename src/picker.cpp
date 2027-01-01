#include "picker.hpp"
#include "dialogs.h"
#include "dialog_style.hpp"
#include <algorithm>
#include <stdexcept>

namespace {
struct Picker {
    const PickerFilter& choices;
    const wchar_t *title,*prompt,*confirm;
    std::wstring_view seed;
    bool* matchCase;
    Theme theme;
    unsigned limit;
    WNDPROC original=nullptr;
    bool composing=false;
    PickerRows rows;
    DialogStyle style;
    void layout(HWND dlg) const {
        fitListRows(dlg,IDC_RESULTS,10);
        auto margin=MulDiv(10,GetDpiForWindow(dlg),96);
        SendDlgItemMessageW(dlg,IDC_QUERY,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(margin,margin));
    }
    RECT fieldBox(HWND dlg) const {
        RECT box{};
        GetWindowRect(GetDlgItem(dlg,IDC_QUERY),&box);
        MapWindowPoints(nullptr,dlg,reinterpret_cast<POINT*>(&box),2);
        InflateRect(&box,0,MulDiv(9,GetDpiForWindow(dlg),96));
        return box;
    }
    void paintBackground(HWND dlg,HDC dc) const {
        RECT client{};
        GetClientRect(dlg,&client);
        FillRect(dc,&client,style.background);
        auto box=fieldBox(dlg);
        FillRect(dc,&box,style.input);
        if (GetFocus()==GetDlgItem(dlg,IDC_QUERY)) {
            box.top=box.bottom-MulDiv(2,GetDpiForWindow(dlg),96);
            auto old=SetDCBrushColor(dc,style.accent);
            FillRect(dc,&box,reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SetDCBrushColor(dc,old);
        }
    }
    void filter(HWND dlg) {
        auto list=GetDlgItem(dlg,IDC_RESULTS);
        auto query=dialogText(dlg,IDC_QUERY);
        auto next=choices(query,matchCase && IsDlgButtonChecked(dlg,IDC_FIND_CASE)==BST_CHECKED);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        rows=std::move(next);
        for (auto& row:rows) {
            // Keep complete names in the native list for assistive technology.
            auto text=row.group+L"  "+row.title+L"  "+row.detail;
            auto i=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
            if (i<0 || SendMessageW(list,LB_SETITEMDATA,WPARAM(i),row.id)==LB_ERR)
                throw std::runtime_error("无法显示结果");
        }
        if (!rows.empty()) SendMessageW(list,LB_SETCURSEL,0,0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        ShowWindow(list,rows.empty()?SW_HIDE:SW_SHOWNA);
        InvalidateRect(list,nullptr,TRUE);
        SetDlgItemTextW(dlg,IDC_PICK_COUNT,(std::to_wstring(rows.size())+L" 项").c_str());
        SetDlgItemTextW(dlg,IDC_PICK_EMPTY,query.empty()?L"输入文字开始查找":L"没有匹配结果，试试更短的关键词");
        ShowWindow(GetDlgItem(dlg,IDC_PICK_EMPTY),rows.empty()?SW_SHOWNA:SW_HIDE);
        EnableWindow(GetDlgItem(dlg,IDOK),!rows.empty());
    }
};

bool navigation(WPARAM key) {
    return key==VK_UP || key==VK_DOWN || key==VK_PRIOR || key==VK_NEXT;
}
LRESULT CALLBACK queryProc(HWND edit,UINT msg,WPARAM wp,LPARAM lp) {
    auto dlg=GetParent(edit);
    auto form=reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (msg==WM_IME_STARTCOMPOSITION) form->composing=true;
    if (msg==WM_IME_ENDCOMPOSITION) form->composing=false;
    bool all=wp=='A' && (GetKeyState(VK_CONTROL)&0x8000);
    if (msg==WM_GETDLGCODE && (navigation(wp) || wp==VK_RETURN || all)) return DLGC_WANTMESSAGE;
    if (form->composing) return CallWindowProcW(form->original,edit,msg,wp,lp);
    if (msg==WM_KEYDOWN && all) { SendMessageW(edit,EM_SETSEL,0,-1); return 0; }
    if (msg==WM_CHAR && (wp==VK_RETURN || wp==1)) return 0;
    if (msg==WM_KEYDOWN && wp==VK_RETURN) { PostMessageW(dlg,WM_COMMAND,IDOK,0); return 0; }
    if (msg==WM_KEYDOWN && navigation(wp)) {
        auto list=GetDlgItem(dlg,IDC_RESULTS);
        int count=int(SendMessageW(list,LB_GETCOUNT,0,0));
        if (count>0) {
            int i=int(SendMessageW(list,LB_GETCURSEL,0,0));
            if (wp==VK_UP || wp==VK_DOWN) i=(i+count+(wp==VK_DOWN?1:-1))%count;
            else {
                RECT area{};
                GetClientRect(list,&area);
                int page=std::max(1,int(area.bottom)/std::max(1,int(SendMessageW(list,LB_GETITEMHEIGHT,0,0))));
                i=std::clamp(i+(wp==VK_NEXT?page:-page),0,count-1);
            }
            SendMessageW(list,LB_SETCURSEL,i,0);
        }
        return 0;
    }
    return CallWindowProcW(form->original,edit,msg,wp,lp);
}

INT_PTR CALLBACK pickerProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        auto form=reinterpret_cast<Picker*>(lp);
        form->style.init(dlg,form->theme);
        SetWindowTextW(dlg,(std::wstring(L"My Cmd · ")+form->title).c_str());
        SetDlgItemTextW(dlg,IDC_PICK_TITLE,form->prompt);
        SetDlgItemTextW(dlg,IDOK,form->confirm);
        ShowWindow(GetDlgItem(dlg,IDC_FIND_CASE),form->matchCase?SW_SHOW:SW_HIDE);
        if (form->matchCase) CheckDlgButton(dlg,IDC_FIND_CASE,*form->matchCase);
        form->layout(dlg);
        auto edit=GetDlgItem(dlg,IDC_QUERY);
        SendMessageW(edit,EM_SETLIMITTEXT,form->limit,0);
        form->original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(queryProc)));
        if (form->seed.empty()) form->filter(dlg);
        else {
            SetWindowTextW(edit,std::wstring(form->seed).c_str());
            SendMessageW(edit,EM_SETSEL,0,-1);
        }
        return TRUE;
    }
    auto form=reinterpret_cast<Picker*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!form) return FALSE;
    switch (msg) {
        case WM_DPICHANGED:
            // Let the dialog manager scale the controls first.
            PostMessageW(dlg,WM_APP+1,0,0);
            return FALSE;
        case WM_APP+1: form->layout(dlg); return TRUE;
        case WM_ERASEBKGND: form->paintBackground(dlg,reinterpret_cast<HDC>(wp)); return TRUE;
        case WM_LBUTTONDOWN: {
            auto box=form->fieldBox(dlg);
            if (!PtInRect(&box,{short(LOWORD(lp)),short(HIWORD(lp))})) return FALSE;
            SetFocus(GetDlgItem(dlg,IDC_QUERY));
            return TRUE;
        }
        case WM_DRAWITEM: {
            const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            if (item.CtlID!=IDC_RESULTS) return form->style.control(msg,wp,lp);
            if (item.itemID<form->rows.size()) {
                const auto& row=form->rows[item.itemID];
                form->style.row(item,row.title,row.group,row.detail);
            }
            return TRUE;
        }
        case WM_DESTROY:
            if (form->original)
                SetWindowLongPtrW(GetDlgItem(dlg,IDC_QUERY),GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(form->original));
            return FALSE;
        case WM_COMMAND: break;
        default: return form->style.control(msg,wp,lp);
    }
    auto id=LOWORD(wp);
    if (id==IDC_QUERY && (HIWORD(wp)==EN_SETFOCUS || HIWORD(wp)==EN_KILLFOCUS)) {
        auto box=form->fieldBox(dlg);
        InvalidateRect(dlg,&box,TRUE);
        return TRUE;
    }
    if ((id==IDC_QUERY && HIWORD(wp)==EN_CHANGE) || (id==IDC_FIND_CASE && HIWORD(wp)==BN_CLICKED)) {
        form->filter(dlg);
        return TRUE;
    }
    if (id==IDCANCEL) { EndDialog(dlg,0); return TRUE; }
    if (id==IDOK || (id==IDC_RESULTS && HIWORD(wp)==LBN_DBLCLK)) {
        auto i=SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCURSEL,0,0);
        if (i>=0 && size_t(i)<form->rows.size()) {
            if (form->matchCase) *form->matchCase=IsDlgButtonChecked(dlg,IDC_FIND_CASE)==BST_CHECKED;
            EndDialog(dlg,form->rows[size_t(i)].id);
        }
        return TRUE;
    }
    return FALSE;
} catch (const std::exception&) { EndDialog(dlg,0); return TRUE; }
}

unsigned showPicker(HWND parent,const Theme& theme,const wchar_t* title,const wchar_t* prompt,
                    const PickerFilter& choices,std::wstring_view seed,bool* matchCase,const wchar_t* confirm,unsigned limit) {
    Picker form{choices,title,prompt,confirm,seed,matchCase,theme,limit};
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_COMMANDS),parent,pickerProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("无法打开筛选窗口");
    return unsigned(result);
}
unsigned showCommands(HWND parent,const Settings& settings,const CommandState& state) {
    const auto catalog=commands(settings,state);
    return showPicker(parent,settings,L"命令面板",L"按名称、分类或快捷键搜索命令",
        [&](std::wstring_view query,bool) {
            PickerRows rows;
            for (auto& c:catalog) {
                if (!c.enabled || c.id==CommandPalette) continue;
                if (matchesTerms(c.title+L" "+c.group+L" "+c.keys+L" "+c.aliases,query))
                    rows.push_back({c.id,c.title,c.group,c.keys});
            }
            return rows;
        },{},nullptr,L"执行");
}
