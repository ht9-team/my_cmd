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

struct Palette {
    const PickerFilter& choices;
    const wchar_t* title;
    const wchar_t* prompt;
    std::wstring_view seed;
    bool* matchCase;
    WNDPROC original=nullptr;
    void filter(HWND dlg) const {
        auto query=readText(dlg,IDC_QUERY);
        auto list=GetDlgItem(dlg,IDC_RESULTS);
        bool sensitive=matchCase && IsDlgButtonChecked(dlg,IDC_FIND_CASE)==BST_CHECKED;
        auto rows=choices(query,sensitive);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for (auto& [id,label]:rows) {
            auto i=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
            if (i>=0) SendMessageW(list,LB_SETITEMDATA,WPARAM(i),id);
        }
        auto count=SendMessageW(list,LB_GETCOUNT,0,0);
        if (count>0) SendMessageW(list,LB_SETCURSEL,0,0);
        if (prompt) SetDlgItemTextW(dlg,IDC_PICK_HINT,!query.empty() && !count?L"没有匹配结果":prompt);
        EnableWindow(GetDlgItem(dlg,IDOK),count>0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        InvalidateRect(list,nullptr,TRUE);
    }
};
LRESULT CALLBACK queryProc(HWND edit,UINT msg,WPARAM wp,LPARAM lp) {
    auto dlg=GetParent(edit);
    auto form=reinterpret_cast<Palette*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (msg==WM_GETDLGCODE && (wp==VK_UP || wp==VK_DOWN)) return DLGC_WANTMESSAGE;
    if (msg==WM_KEYDOWN && (wp==VK_UP || wp==VK_DOWN)) {
        auto list=GetDlgItem(dlg,IDC_RESULTS);
        int count=int(SendMessageW(list,LB_GETCOUNT,0,0));
        if (count>0) {
            int i=int(SendMessageW(list,LB_GETCURSEL,0,0));
            SendMessageW(list,LB_SETCURSEL,(i+count+(wp==VK_DOWN?1:-1))%count,0);
        }
        return 0;
    }
    return CallWindowProcW(form->original,edit,msg,wp,lp);
}
INT_PTR CALLBACK commandsProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        auto form=reinterpret_cast<Palette*>(lp);
        auto edit=GetDlgItem(dlg,IDC_QUERY);
        if (form->title) {
            SetWindowTextW(dlg,form->title);
            SetDlgItemTextW(dlg,IDOK,L"定位");
            SetDlgItemTextW(dlg,IDC_PICK_HINT,form->prompt);
        }
        ShowWindow(GetDlgItem(dlg,IDC_FIND_CASE),form->matchCase?SW_SHOW:SW_HIDE);
        if (form->matchCase) {
            RECT rect{};
            auto hint=GetDlgItem(dlg,IDC_PICK_HINT);
            auto check=GetDlgItem(dlg,IDC_FIND_CASE);
            GetWindowRect(hint,&rect);
            RECT box{};
            GetWindowRect(check,&box);
            SetWindowPos(hint,nullptr,0,0,box.left-rect.left,rect.bottom-rect.top,SWP_NOMOVE|SWP_NOZORDER);
            CheckDlgButton(dlg,IDC_FIND_CASE,*form->matchCase);
        }
        SendMessageW(edit,EM_SETLIMITTEXT,form->title?256:120,0);
        form->original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(queryProc)));
        if (form->seed.empty()) form->filter(dlg);
        else {
            SetWindowTextW(edit,std::wstring(form->seed).c_str());
            SendMessageW(edit,EM_SETSEL,0,-1);
        }
        return TRUE;
    }
    auto form=reinterpret_cast<Palette*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!form) return FALSE;
    if (msg==WM_DESTROY && form->original)
        SetWindowLongPtrW(GetDlgItem(dlg,IDC_QUERY),GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(form->original));
    if (msg!=WM_COMMAND) return FALSE;
    auto id=LOWORD(wp);
    if ((id==IDC_QUERY && HIWORD(wp)==EN_CHANGE) || (id==IDC_FIND_CASE && HIWORD(wp)==BN_CLICKED)) {
        form->filter(dlg);
        return TRUE;
    }
    if (id==IDCANCEL) { EndDialog(dlg,0); return TRUE; }
    if (id==IDOK || (id==IDC_RESULTS && HIWORD(wp)==LBN_DBLCLK)) {
        auto i=SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCURSEL,0,0);
        if (i>=0) {
            if (form->matchCase) *form->matchCase=IsDlgButtonChecked(dlg,IDC_FIND_CASE)==BST_CHECKED;
            EndDialog(dlg,SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETITEMDATA,WPARAM(i),0));
        }
        return TRUE;
    }
    return FALSE;
} catch (const std::exception&) { EndDialog(dlg,0); return TRUE; }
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
unsigned showPicker(HWND parent,const wchar_t* title,const wchar_t* prompt,const PickerFilter& choices,
                    std::wstring_view seed,bool* matchCase) {
    Palette form{choices,title,prompt,seed,matchCase};
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_COMMANDS),parent,commandsProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("无法打开筛选窗口");
    return unsigned(result);
}
unsigned showCommands(HWND parent,const Shortcuts& keys) {
    return showPicker(parent,nullptr,nullptr,[&](std::wstring_view query,bool) {
        PickerRows rows;
        auto add=[&](unsigned action,const wchar_t* title,const std::wstring& alias) {
            auto label=std::wstring(title)+keys.label(action,L"      ");
            auto text=label+L" "+alias;
            if (!query.empty() && FindNLSStringEx(LOCALE_NAME_INVARIANT,FIND_FROMSTART|NORM_IGNORECASE,
                text.c_str(),int(text.size()),query.data(),int(query.size()),nullptr,nullptr,nullptr,0)<0) return;
            rows.emplace_back(action,std::move(label));
        };
        for (auto& binding:bindings) if (binding.action!=CommandPalette)
            add(binding.action,binding.title,wide(binding.key));
        add(Preferences,L"图形设置      Ctrl+,",L"preferences settings");
        add(OpenSettings,L"编辑 settings.toml",L"config");
        add(Cmd,L"命令提示符",L"cmd");
        add(PowerShell,L"Windows PowerShell",L"powershell");
        add(Pwsh,L"PowerShell 7",L"pwsh");
        add(Wsl,L"适用于 Linux 的 Windows 子系统",L"wsl");
        add(Sftp,L"SFTP 连接",L"sftp");
        add(ReopenTab,L"恢复关闭的标签      Ctrl+Alt+T",L"reopen tab");
        add(SwitchPane,L"查找标签和窗格      Ctrl+Alt+F",L"switch tab pane directory");
        add(RenameTab,L"重命名标签      Ctrl+Alt+N",L"rename tab");
        add(PinTab,L"固定或取消固定标签      Ctrl+Alt+P",L"pin unpin tab");
        add(DuplicateTab,L"复制标签布局      Ctrl+Alt+D",L"duplicate tab layout");
        add(ZoomPane,L"放大或还原窗格      Ctrl+Alt+Z",L"zoom pane");
        add(CopyDirectory,L"复制工作目录      Ctrl+Alt+Y",L"copy directory path");
        add(TabHere,L"在当前目录新建标签",L"tab here directory");
        add(OpenWorkspace,L"打开工作区      Ctrl+Alt+O",L"open workspace");
        add(SaveWorkspace,L"另存工作区      Ctrl+Alt+W",L"save workspace");
        add(SaveAll,L"保存全部窗口      Ctrl+Alt+S",L"save sessions");
        add(RestoreAll,L"恢复已关闭窗口      Ctrl+Alt+R",L"restore windows");
        add(PickPreview,L"打开文件预览",L"preview file");
        add(CopyPicture,L"复制为图片",L"copy image");
        add(CopyHistory,L"复制全部输出      Ctrl+Alt+A",L"copy history transcript");
        add(SaveHistory,L"导出终端输出      Ctrl+Alt+E",L"export history log transcript");
        add(PasteImage,L"粘贴图片路径",L"paste image");
        add(PasteLine,L"粘贴为单行",L"paste line");
        add(ToggleFullscreen,L"切换全屏      F11",L"fullscreen");
        return rows;
    });
}
