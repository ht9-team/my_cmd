#include "appearance.hpp"
#include "dialog_style.hpp"
#include "dialogs.h"
#include <algorithm>
#include <stdexcept>

namespace {
int CALLBACK addFont(const LOGFONTW* face,const TEXTMETRICW*,DWORD,LPARAM data) {
    auto list=reinterpret_cast<HWND>(data);
    auto name=reinterpret_cast<LPARAM>(face->lfFaceName);
    if (face->lfFaceName[0]!=L'@' && SendMessageW(list,CB_FINDSTRINGEXACT,WPARAM(-1),name)==CB_ERR)
        SendMessageW(list,CB_ADDSTRING,0,name);
    return 1;
}
// A memory DC keeps Direct2D independent from the viewport used by WM_PRINT.
struct Canvas {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ previous;
    Canvas(HDC output,SIZE size):dc(CreateCompatibleDC(output)),
        bitmap(CreateCompatibleBitmap(output,size.cx,size.cy)),
        previous(dc && bitmap?SelectObject(dc,bitmap):nullptr) {}
    ~Canvas() {
        if (previous) SelectObject(dc,previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
};
void feedSample(Screen& screen) {
    int rows=screen.lines(),cols=screen.columns();
    if (rows>=4) screen.feed(cols>=38?"\x1b[96mC:\\Projects\\my_cmd\x1b[0m> git status --short\r\n":"\x1b[96mC:\\src\x1b[0m> git status\r\n");
    if (rows>=3) screen.feed(cols>=24?" \x1b[93mM\x1b[0m src/renderer.cpp\r\n":" \x1b[93mM\x1b[0m main.cpp\r\n");
    if (rows>=2) screen.feed(cols>=26?"\x1b[92m✓\x1b[0m 构建成功   \x1b[94mRelease x64\x1b[0m 🚀\r\n":"\x1b[92m✓\x1b[0m 构建成功\r\n");
    screen.feed(cols>=26?"\x1b[96mC:\\Projects\\my_cmd\x1b[0m> ":"\x1b[96mC:\\\x1b[0m> ");
}
}
int optionNumber(HWND dlg,int id,int minimum,int maximum,const wchar_t* message) {
    auto text=dialogText(dlg,id);
    if (text.empty() || text.size()>9 || text.find_first_not_of(L"0123456789")!=text.npos)
        throw InvalidField{id,message};
    int n=std::stoi(text);
    if (n<minimum || n>maximum) throw InvalidField{id,message};
    return n;
}
void Appearance::init(HWND dlg,const Settings& settings) {
    LOGFONTW font{};
    font.lfCharSet=DEFAULT_CHARSET;
    if (auto dc=GetDC(dlg)) {
        EnumFontFamiliesExW(dc,&font,addFont,reinterpret_cast<LPARAM>(GetDlgItem(dlg,IDC_FONTNAME)),0);
        ReleaseDC(dlg,dc);
    }
    auto add=[&](int id,const wchar_t* label) {
        SendDlgItemMessageW(dlg,id,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
    };
    for (auto& theme:themes) add(IDC_THEME,theme.name);
    add(IDC_THEME,L"自定义 (settings.toml)");
    for (auto label:{L"竖线",L"方块",L"下划线"}) add(IDC_CURSOR_SHAPE,label);
    populate(dlg,settings);
}
void Appearance::populate(HWND dlg,const Settings& settings) const {
    auto it=std::find_if(themes.begin(),themes.end(),[&](const Theme& t) {
        return std::wstring_view(t.name)==settings.name;
    });
    SendDlgItemMessageW(dlg,IDC_THEME,CB_SETCURSEL,it-themes.begin(),0);
    SendDlgItemMessageW(dlg,IDC_CURSOR_SHAPE,CB_SETCURSEL,WPARAM(settings.cursorShape),0);
    CheckDlgButton(dlg,IDC_CURSOR_BLINK,settings.cursorBlink);
    CheckDlgButton(dlg,IDC_COLOR_EMOJI,settings.colorEmoji);
    SetDlgItemTextW(dlg,IDC_FONTNAME,settings.font.c_str());
    SetDlgItemInt(dlg,IDC_FONTSIZE,settings.size,FALSE);
    SetDlgItemInt(dlg,IDC_LINEHEIGHT,settings.lineHeight,FALSE);
    SetDlgItemInt(dlg,IDC_PADDING,settings.padding,FALSE);
}
void Appearance::read(HWND dlg,Settings& settings) const {
    auto i=SendDlgItemMessageW(dlg,IDC_THEME,CB_GETCURSEL,0,0);
    if (i<0 || i>themeCount) throw InvalidField{IDC_THEME,L"请选择配色方案"};
    static_cast<Theme&>(settings)=i==themeCount?custom:themes[size_t(i)];
    if (i==themeCount) settings.name=L"";
    auto shape=SendDlgItemMessageW(dlg,IDC_CURSOR_SHAPE,CB_GETCURSEL,0,0);
    if (shape<0 || size_t(shape)>=std::size(cursorNames)) throw InvalidField{IDC_CURSOR_SHAPE,L"请选择光标形状"};
    settings.cursorShape=CursorShape(shape);
    settings.cursorBlink=IsDlgButtonChecked(dlg,IDC_CURSOR_BLINK)==BST_CHECKED;
    settings.colorEmoji=IsDlgButtonChecked(dlg,IDC_COLOR_EMOJI)==BST_CHECKED;
    settings.font=dialogText(dlg,IDC_FONTNAME);
    if (settings.font.find_first_not_of(L" \t")==settings.font.npos) throw InvalidField{IDC_FONTNAME,L"请选择或输入字体名称"};
    settings.size=optionNumber(dlg,IDC_FONTSIZE,10,40,L"字号范围为 10 到 40");
    settings.lineHeight=optionNumber(dlg,IDC_LINEHEIGHT,100,200,L"行高范围为 100% 到 200%");
    settings.padding=optionNumber(dlg,IDC_PADDING,0,40,L"内边距范围为 0 到 40");
}
void Appearance::update(HWND dlg) {
    blinkOff=false;
    KillTimer(dlg,IDC_SAMPLE);
    auto ms=GetCaretBlinkTime();
    if (IsDlgButtonChecked(dlg,IDC_CURSOR_BLINK)==BST_CHECKED && ms && ms!=INFINITE)
        SetTimer(dlg,IDC_SAMPLE,ms,nullptr);
    InvalidateRect(GetDlgItem(dlg,IDC_SAMPLE),nullptr,FALSE);
}
void Appearance::tick(HWND dlg) {
    blinkOff=!blinkOff;
    InvalidateRect(GetDlgItem(dlg,IDC_SAMPLE),nullptr,FALSE);
}
void Appearance::paint(HWND dlg,const DRAWITEMSTRUCT& item,HBRUSH background) {
    RECT box=item.rcItem;
    SIZE extent{box.right-box.left,box.bottom-box.top};
    if (extent.cx<1 || extent.cy<1) return;
    std::wstring hint;
    try {
        Settings draft;
        read(dlg,draft);
        renderer.configure(draft,GetDpiForWindow(dlg));
        int cols=std::max(2,int((extent.cx-2*renderer.gutter)/renderer.cell));
        int rows=std::max(1,int((extent.cy-2*renderer.gutter)/renderer.line));
        Screen sample(cols,rows,0);
        feedSample(sample);
        Canvas canvas(item.hDC,extent);
        if (!canvas.previous) throw std::runtime_error("preview bitmap");
        renderer.begin(nullptr,draft.background,canvas.dc,&extent);
        renderer.paint(sample,{0,0,float(extent.cx),float(extent.cy)},draft,true,std::nullopt,false,blinkOff);
        renderer.end(nullptr);
        BitBlt(item.hDC,box.left,box.top,extent.cx,extent.cy,canvas.dc,0,0,SRCCOPY);
        hint=L"终端预览    "+std::to_wstring(cols)+L" 列 × "+std::to_wstring(rows)+L" 行";
        if (renderer.fontFallback) hint+=L"    字体不可用，已回退到 Consolas";
    } catch (const InvalidField& e) {
        hint=e.message;
        FillRect(item.hDC,&box,background);
    } catch (const std::exception&) {
        hint=L"无法绘制预览，请检查字体或恢复默认外观。";
        FillRect(item.hDC,&box,background);
    }
    if (dialogText(dlg,IDC_SAMPLE_INFO)!=hint) SetDlgItemTextW(dlg,IDC_SAMPLE_INFO,hint.c_str());
}
