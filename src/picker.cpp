#include "picker.hpp"
#include "dialogs.h"
#include <dwmapi.h>
#include <algorithm>
#include <stdexcept>

namespace {
COLORREF rgb(uint32_t c) { return RGB(c>>16,(c>>8)&255,c&255); }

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
    COLORREF panel=0,field=0,ink=0,muted=0,accent=0,selected=0,highlight=0,onAccent=0;
    HBRUSH background=nullptr,input=nullptr;
    ~Picker() {
        if (background) DeleteObject(background);
        if (input) DeleteObject(input);
    }
    void colors(HWND dlg) {
        HIGHCONTRASTW hc{sizeof(hc)};
        bool system=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON);
        panel=system?GetSysColor(COLOR_WINDOW):rgb(theme.background);
        field=system?panel:rgb(theme.surface(7));
        ink=system?GetSysColor(COLOR_WINDOWTEXT):rgb(theme.foreground);
        muted=system?ink:rgb(theme.surface(78));
        selected=system?GetSysColor(COLOR_HIGHLIGHT):rgb(theme.surface(16));
        highlight=system?GetSysColor(COLOR_HIGHLIGHTTEXT):ink;
        accent=system?GetSysColor(COLOR_HIGHLIGHT):rgb(theme.accent);
        onAccent=system?highlight:panel;
        background=CreateSolidBrush(panel);
        input=CreateSolidBrush(field);
        if (!system) {
            BOOL dark=!theme.light();
            DwmSetWindowAttribute(dlg,20,&dark,sizeof(dark));
            DwmSetWindowAttribute(dlg,35,&panel,sizeof(panel));
        }
    }
    void layout(HWND dlg) const {
        auto list=GetDlgItem(dlg,IDC_RESULTS);
        RECT client{},box{};
        GetClientRect(list,&client);
        GetWindowRect(list,&box);
        // Fit ten complete rows to the actual dialog font and scaling.
        int height=std::max(1,int(client.bottom)/10);
        SendMessageW(list,LB_SETITEMHEIGHT,0,height);
        SetWindowPos(list,nullptr,0,0,box.right-box.left,box.bottom-box.top-client.bottom+10*height,
                     SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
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
        FillRect(dc,&client,background);
        auto box=fieldBox(dlg);
        FillRect(dc,&box,input);
        if (GetFocus()==GetDlgItem(dlg,IDC_QUERY)) {
            box.top=box.bottom-MulDiv(2,GetDpiForWindow(dlg),96);
            auto old=SetDCBrushColor(dc,accent);
            FillRect(dc,&box,reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            SetDCBrushColor(dc,old);
        }
    }
    void filter(HWND dlg) {
        auto edit=GetDlgItem(dlg,IDC_QUERY),list=GetDlgItem(dlg,IDC_RESULTS);
        std::wstring query(GetWindowTextLengthW(edit)+1,L'\0');
        query.resize(GetWindowTextW(edit,query.data(),int(query.size())));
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
    void draw(const DRAWITEMSTRUCT& item) const {
        auto dc=item.hDC;
        auto rect=item.rcItem;
        auto px=[&](int value){return MulDiv(value,GetDpiForWindow(item.hwndItem),96);};
        auto fill=[&](RECT box,COLORREF color) {
            SetDCBrushColor(dc,color);
            FillRect(dc,&box,reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        };
        auto text=[&](const std::wstring& s,RECT box,COLORREF color,UINT flags) {
            SetTextColor(dc,color);
            DrawTextW(dc,s.c_str(),int(s.size()),&box,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|flags);
        };
        int saved=SaveDC(dc);
        SetBkMode(dc,TRANSPARENT);
        if (item.CtlID==IDC_RESULTS) {
            bool active=(item.itemState&ODS_SELECTED)!=0;
            fill(rect,active?selected:panel);
            if (item.itemID<rows.size()) {
                const auto& row=rows[item.itemID];
                if (active) fill({rect.left,rect.top+px(5),rect.left+px(3),rect.bottom-px(5)},accent);
                rect.left+=px(12);
                rect.right-=px(12);
                if (!row.group.empty()) {
                    auto tag=rect;
                    tag.right=rect.left+px(68);
                    text(row.group,tag,active?highlight:muted,DT_END_ELLIPSIS);
                    rect.left=tag.right+px(6);
                }
                if (!row.detail.empty()) {
                    auto side=rect;
                    SIZE size{};
                    GetTextExtentPoint32W(dc,row.detail.data(),int(row.detail.size()),&size);
                    side.left=side.right-std::min(size.cx+px(2),(rect.right-rect.left)/2);
                    text(row.detail,side,active?highlight:muted,DT_RIGHT|DT_PATH_ELLIPSIS|DT_END_ELLIPSIS);
                    rect.right=side.left-px(12);
                }
                text(row.title,rect,active?highlight:ink,DT_END_ELLIPSIS);
            }
        } else {
            bool primary=item.CtlID==IDOK && !(item.itemState&ODS_DISABLED);
            fill(rect,(item.itemState&ODS_SELECTED)?selected:primary?accent:field);
            wchar_t caption[48]{};
            GetWindowTextW(item.hwndItem,caption,48);
            text(caption,rect,(item.itemState&ODS_SELECTED)?highlight:primary?onAccent:
                 (item.itemState&ODS_DISABLED)?muted:ink,DT_CENTER);
        }
        if ((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
            InflateRect(&rect,-2,-2);
            DrawFocusRect(dc,&rect);
        }
        RestoreDC(dc,saved);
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
        form->colors(dlg);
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
        case WM_CTLCOLORDLG: return reinterpret_cast<INT_PTR>(form->background);
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            auto dc=reinterpret_cast<HDC>(wp);
            bool edit=msg==WM_CTLCOLOREDIT;
            SetBkColor(dc,edit?form->field:form->panel);
            SetTextColor(dc,GetDlgCtrlID(reinterpret_cast<HWND>(lp))==IDC_PICK_HINT?form->muted:form->ink);
            return reinterpret_cast<INT_PTR>(edit?form->input:form->background);
        }
        case WM_DRAWITEM: form->draw(*reinterpret_cast<const DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_DESTROY:
            if (form->original)
                SetWindowLongPtrW(GetDlgItem(dlg,IDC_QUERY),GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(form->original));
            return FALSE;
        case WM_COMMAND: break;
        default: return FALSE;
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
