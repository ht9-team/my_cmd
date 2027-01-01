#include "dialog_style.hpp"
#include "dialogs.h"
#include <dwmapi.h>
#include <algorithm>

namespace {
COLORREF rgb(uint32_t c) { return RGB(c>>16,(c>>8)&255,c&255); }
struct Canvas {
    HDC dc;
    int saved;
    UINT dpi;
    explicit Canvas(const DRAWITEMSTRUCT& item)
        :dc(item.hDC),saved(SaveDC(dc)),dpi(GetDpiForWindow(item.hwndItem)) { SetBkMode(dc,TRANSPARENT); }
    ~Canvas() { RestoreDC(dc,saved); }
    int px(int n) const { return MulDiv(n,dpi,96); }
    void fill(RECT box,COLORREF color) const {
        SetDCBrushColor(dc,color);
        FillRect(dc,&box,reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    void text(std::wstring_view value,RECT box,COLORREF color,UINT flags) const {
        if (value.empty() || box.right<=box.left) return;
        SetTextColor(dc,color);
        DrawTextW(dc,value.data(),int(value.size()),&box,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|flags);
    }
    void focus(const DRAWITEMSTRUCT& item) const {
        if ((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
            auto box=item.rcItem;
            InflateRect(&box,-2,-2);
            DrawFocusRect(dc,&box);
        }
    }
};
}
DialogStyle::~DialogStyle() {
    if (background) DeleteObject(background);
    if (input) DeleteObject(input);
}
void DialogStyle::init(HWND dlg,const Theme& theme) {
    HIGHCONTRASTW hc{sizeof(hc)};
    contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON);
    panel=contrast?GetSysColor(COLOR_WINDOW):rgb(theme.background);
    field=contrast?panel:rgb(theme.surface(9));
    ink=contrast?GetSysColor(COLOR_WINDOWTEXT):rgb(theme.foreground);
    muted=contrast?ink:rgb(theme.surface(78));
    selected=contrast?GetSysColor(COLOR_HIGHLIGHT):rgb(theme.surface(16));
    highlight=contrast?GetSysColor(COLOR_HIGHLIGHTTEXT):ink;
    accent=contrast?GetSysColor(COLOR_HIGHLIGHT):rgb(theme.accent);
    onAccent=contrast?highlight:panel;
    background=CreateSolidBrush(panel);
    input=CreateSolidBrush(field);
    if (!contrast) {
        BOOL dark=!theme.light();
        DwmSetWindowAttribute(dlg,20,&dark,sizeof(dark));
        DwmSetWindowAttribute(dlg,35,&panel,sizeof(panel));
    }
}
INT_PTR DialogStyle::control(UINT msg,WPARAM wp,LPARAM lp) const {
    switch (msg) {
        case WM_CTLCOLORDLG: return reinterpret_cast<INT_PTR>(background);
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            auto dc=reinterpret_cast<HDC>(wp);
            auto id=GetDlgCtrlID(reinterpret_cast<HWND>(lp));
            bool edit=msg==WM_CTLCOLOREDIT || (msg==WM_CTLCOLORLISTBOX && id!=IDC_RESULTS && id!=IDC_BINDING);
            SetBkColor(dc,edit?field:panel);
            SetTextColor(dc,id==IDC_PICK_HINT || id==IDC_OPTIONS_INFO || id==IDC_KEYINFO?muted:ink);
            return reinterpret_cast<INT_PTR>(edit?input:background);
        }
        case WM_DRAWITEM: {
            auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            if (item.CtlType!=ODT_BUTTON) return FALSE;
            button(item);
            return TRUE;
        }
        default: return FALSE;
    }
}
void DialogStyle::button(const DRAWITEMSTRUCT& item,bool tab,bool current) const {
    Canvas c(item);
    bool disabled=(item.itemState&ODS_DISABLED)!=0;
    bool down=(item.itemState&ODS_SELECTED)!=0;
    bool primary=item.CtlID==IDOK && !disabled;
    auto box=item.rcItem;
    c.fill(box,down || current?selected:primary?accent:tab?panel:field);
    if (current) c.fill({box.left,box.bottom-c.px(2),box.right,box.bottom},accent);
    wchar_t title[96]{};
    GetWindowTextW(item.hwndItem,title,96);
    c.text(title,box,down || current?highlight:primary?onAccent:disabled?muted:ink,DT_CENTER);
    c.focus(item);
}
void DialogStyle::row(const DRAWITEMSTRUCT& item,std::wstring_view title,std::wstring_view group,
                      std::wstring_view detail) const {
    Canvas c(item);
    auto rect=item.rcItem;
    bool active=(item.itemState&ODS_SELECTED)!=0;
    c.fill(rect,active?selected:panel);
    if (active) c.fill({rect.left,rect.top+c.px(5),rect.left+c.px(3),rect.bottom-c.px(5)},accent);
    rect.left+=c.px(12);
    rect.right-=c.px(12);
    if (!group.empty()) {
        auto tag=rect;
        tag.right=rect.left+c.px(68);
        c.text(group,tag,active?highlight:muted,DT_END_ELLIPSIS);
        rect.left=tag.right+c.px(6);
    }
    if (!detail.empty()) {
        auto side=rect;
        SIZE size{};
        GetTextExtentPoint32W(item.hDC,detail.data(),int(detail.size()),&size);
        side.left=side.right-std::min(size.cx+c.px(2),(rect.right-rect.left)/2);
        c.text(detail,side,active?highlight:muted,DT_RIGHT|DT_PATH_ELLIPSIS|DT_END_ELLIPSIS);
        rect.right=side.left-c.px(12);
    }
    c.text(title,rect,active?highlight:ink,DT_END_ELLIPSIS);
    c.focus(item);
}
std::wstring dialogText(HWND dlg,int id) {
    std::wstring value(GetWindowTextLengthW(GetDlgItem(dlg,id))+1,L'\0');
    value.resize(GetDlgItemTextW(dlg,id,value.data(),int(value.size())));
    return value;
}
void fitListRows(HWND dlg,int id,int count) {
    auto list=GetDlgItem(dlg,id);
    RECT client{},box{};
    GetClientRect(list,&client);
    GetWindowRect(list,&box);
    int height=std::max(1,int(client.bottom)/count);
    SendMessageW(list,LB_SETITEMHEIGHT,0,height);
    SetWindowPos(list,nullptr,0,0,box.right-box.left,box.bottom-box.top-client.bottom+count*height,
                 SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}
