#include "preferences.hpp"
#include "workspace.hpp"
#include "dialogs.h"
#include <algorithm>
#include <stdexcept>

namespace {
std::wstring readText(HWND dlg,int id) {
    std::wstring text(GetWindowTextLengthW(GetDlgItem(dlg,id))+1,L'\0');
    text.resize(GetDlgItemTextW(dlg,id,text.data(),int(text.size())));
    return text;
}
struct Options {
    Settings initial;
    Shortcuts keys;
    void showLetter(HWND dlg) const {
        auto i=size_t(SendDlgItemMessageW(dlg,IDC_BINDING,CB_GETCURSEL,0,0));
        if (i>=keys.letters.size()) return;
        auto c=keys.letters[i];
        SendDlgItemMessageW(dlg,IDC_LETTER,CB_SETCURSEL,c?c-L'A'+1:0,0);
    }
    void swapLetter(HWND dlg) {
        auto i=size_t(SendDlgItemMessageW(dlg,IDC_BINDING,CB_GETCURSEL,0,0));
        auto n=SendDlgItemMessageW(dlg,IDC_LETTER,CB_GETCURSEL,0,0);
        if (i>=keys.letters.size() || n<0 || n>26) return;
        wchar_t c=n?wchar_t(L'A'+n-1):0;
        if (c) for (auto& letter:keys.letters) if (letter==c) { letter=keys.letters[i]; break; }
        keys.letters[i]=c;
    }
    void init(HWND dlg) const {
        SetDlgItemTextW(dlg,IDC_SHELL,initial.shell.c_str());
        SetDlgItemTextW(dlg,IDC_WORKFILE,initial.defaultWorkspace.c_str());
        LOGFONTW font{};
        font.lfCharSet=DEFAULT_CHARSET;
        HDC dc=GetDC(dlg);
        if (dc) {
            EnumFontFamiliesExW(dc,&font,[](const LOGFONTW* face,const TEXTMETRICW*,DWORD,LPARAM data)->int {
                auto list=reinterpret_cast<HWND>(data);
                auto name=reinterpret_cast<LPARAM>(face->lfFaceName);
                if (face->lfFaceName[0]!=L'@' && SendMessageW(list,CB_FINDSTRINGEXACT,WPARAM(-1),name)==CB_ERR)
                    SendMessageW(list,CB_ADDSTRING,0,name);
                return 1;
            },reinterpret_cast<LPARAM>(GetDlgItem(dlg,IDC_FONTNAME)),0);
            ReleaseDC(dlg,dc);
        }
        SetDlgItemTextW(dlg,IDC_FONTNAME,initial.font.c_str());
        SetDlgItemInt(dlg,IDC_FONTSIZE,initial.size,FALSE);
        SetDlgItemInt(dlg,IDC_HISTORY,initial.history,FALSE);
        for (auto name:{L"竖线",L"方块",L"下划线"})
            SendDlgItemMessageW(dlg,IDC_CURSOR_SHAPE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,IDC_CURSOR_SHAPE,CB_SETCURSEL,WPARAM(initial.cursorShape),0);
        CheckDlgButton(dlg,IDC_CURSOR_BLINK,initial.cursorBlink);
        CheckDlgButton(dlg,IDC_COLOR_EMOJI,initial.colorEmoji);
        CheckDlgButton(dlg,IDC_RESTORE,initial.restoreSessions);
        CheckDlgButton(dlg,IDC_AUTOCOPY,initial.copyOnSelect);
        CheckDlgButton(dlg,IDC_PASTEKEY,initial.ctrlVPaste);
        CheckDlgButton(dlg,IDC_OPENKEY,initial.ctrlOPreview);
        for (auto& b:bindings)
            SendDlgItemMessageW(dlg,IDC_BINDING,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(b.title));
        SendDlgItemMessageW(dlg,IDC_BINDING,CB_SETCURSEL,0,0);
        SendDlgItemMessageW(dlg,IDC_LETTER,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"关闭"));
        for (wchar_t ch=L'A';ch<=L'Z';++ch) {
            wchar_t label[]={ch,0};
            SendDlgItemMessageW(dlg,IDC_LETTER,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        }
        showLetter(dlg);
    }
    void save(HWND dlg) const {
        Settings updated=initial;
        updated.keys=keys;
        updated.shell=readText(dlg,IDC_SHELL);
        updated.defaultWorkspace=readText(dlg,IDC_WORKFILE);
        updated.font=readText(dlg,IDC_FONTNAME);
        if (updated.font.empty()) throw std::runtime_error("请选择字体");
        auto number=[&](int id,UINT lower,UINT upper) {
            BOOL ok=FALSE;
            auto n=GetDlgItemInt(dlg,id,&ok,FALSE);
            if (!ok || n<lower || n>upper) throw std::runtime_error("字号范围 10 到 40，历史行数范围 0 到 20000");
            return int(n);
        };
        updated.size=number(IDC_FONTSIZE,10,40);
        updated.history=number(IDC_HISTORY,0,20000);
        auto shape=SendDlgItemMessageW(dlg,IDC_CURSOR_SHAPE,CB_GETCURSEL,0,0);
        if (shape<0 || size_t(shape)>=std::size(cursorNames)) throw std::runtime_error("请选择光标形状");
        updated.cursorShape=CursorShape(shape);
        updated.cursorBlink=IsDlgButtonChecked(dlg,IDC_CURSOR_BLINK)==BST_CHECKED;
        updated.colorEmoji=IsDlgButtonChecked(dlg,IDC_COLOR_EMOJI)==BST_CHECKED;
        updated.restoreSessions=IsDlgButtonChecked(dlg,IDC_RESTORE)==BST_CHECKED;
        updated.copyOnSelect=IsDlgButtonChecked(dlg,IDC_AUTOCOPY)==BST_CHECKED;
        updated.ctrlVPaste=IsDlgButtonChecked(dlg,IDC_PASTEKEY)==BST_CHECKED;
        updated.ctrlOPreview=IsDlgButtonChecked(dlg,IDC_OPENKEY)==BST_CHECKED;
        savePreferences(appDirectory()/L"settings.toml",initial,updated);
    }
};
INT_PTR CALLBACK optionsProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        reinterpret_cast<Options*>(lp)->init(dlg);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    auto form=reinterpret_cast<Options*>(GetWindowLongPtrW(dlg,DWLP_USER));
    switch (LOWORD(wp)) {
        case IDC_BINDING: if (HIWORD(wp)==CBN_SELCHANGE) form->showLetter(dlg); return TRUE;
        case IDC_LETTER: if (HIWORD(wp)==CBN_SELCHANGE) form->swapLetter(dlg); return TRUE;
        case IDC_RESETKEYS: form->keys={}; form->showLetter(dlg); return TRUE;
        case IDOK: form->swapLetter(dlg); form->save(dlg); EndDialog(dlg,IDOK); return TRUE;
        case IDCANCEL: EndDialog(dlg,IDCANCEL); return TRUE;
    }
    return FALSE;
} catch (const std::exception& e) {
    MessageBoxW(dlg,wide(e.what()).c_str(),L"My Cmd · 设置",MB_ICONWARNING);
    return TRUE;
}

INT_PTR CALLBACK tabNameProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        auto edit=GetDlgItem(dlg,IDC_TABNAME);
        SendMessageW(edit,EM_SETLIMITTEXT,MaxTabName,0);
        SetWindowTextW(edit,reinterpret_cast<const std::wstring*>(lp)->c_str());
        SendMessageW(edit,EM_SETSEL,0,-1);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    if (LOWORD(wp)==IDOK) {
        auto value=reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dlg,DWLP_USER));
        *value=cleanTabName(readText(dlg,IDC_TABNAME));
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (LOWORD(wp)==IDCANCEL) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
} catch (const std::exception&) { EndDialog(dlg,IDCANCEL); return TRUE; }

}
std::optional<std::wstring> editTabName(HWND parent,std::wstring initial) {
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_TABNAME),parent,tabNameProc,
                                reinterpret_cast<LPARAM>(&initial));
    if (result==-1) throw std::runtime_error("无法打开重命名窗口");
    if (result!=IDOK) return std::nullopt;
    return initial;
}
bool showPreferences(HWND parent,const Settings& current) {
    Options form{current,current.keys};
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_PREFERENCES),parent,optionsProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("无法打开设置窗口");
    return result==IDOK;
}
