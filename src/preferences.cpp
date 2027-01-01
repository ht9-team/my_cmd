#include "preferences.hpp"
#include "appearance.hpp"
#include "key_editor.hpp"
#include "workspace.hpp"
#include "dialogs.h"
#include <commdlg.h>
#include <stdexcept>

namespace {
constexpr UINT relayout=WM_APP+1;

void browseWorkspace(HWND dlg) {
    wchar_t file[32768]{};
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner=dlg;
    of.lpstrFilter=L"My Cmd 工作区 (*.toml)\0*.toml\0所有文件\0*.*\0";
    of.lpstrFile=file;
    of.nMaxFile=DWORD(std::size(file));
    of.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&of)) SetDlgItemTextW(dlg,IDC_WORKFILE,file);
    else if (CommDlgExtendedError()) throw std::runtime_error("无法打开文件选择窗口");
}
struct Options {
    Settings initial;
    DialogStyle style;
    Appearance look;
    KeyEditor keys;
    int page=IDC_APPEARANCE,invalid=0;
    bool ready=false;

    explicit Options(const Settings& current):initial(current),look(current.custom),keys(current.keys) {}
    void hint(HWND dlg) {
        invalid=0;
        SetDlgItemTextW(dlg,IDC_OPTIONS_INFO,page==IDC_APPEARANCE?L"预览仅显示草稿，保存后应用到当前窗口。":
            page==IDC_CONFIG_PAGE?L"此处只迁移设置，不包含会话、收藏或私钥文件。":
            page==IDC_STARTUP?L"Shift + 右键始终打开终端菜单。":L"↑ ↓ 选择    Page Up / Down 翻页    Enter 编辑字母");
    }
    void select(HWND dlg,int next) {
        page=next;
        // Page labels mark the start of each group in the resource's tab order.
        // Static labels within a group don't need individual control IDs.
        int group=0;
        for (auto child=GetWindow(dlg,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
            int id=GetDlgCtrlID(child);
            if (id==IDC_OPTIONS_INFO) break;
            if (id==IDC_THEME_LABEL) group=IDC_APPEARANCE;
            if (id==IDC_START_LABEL) group=IDC_STARTUP;
            if (id==IDC_KEY_LABEL) group=IDC_KEYMAP;
            if (id==IDC_CONFIG_LABEL) group=IDC_CONFIG_PAGE;
            if (group) ShowWindow(child,group==page?SW_SHOWNA:SW_HIDE);
            else InvalidateRect(child,nullptr,FALSE);
        }
        if (page==IDC_CONFIG_PAGE) {
            std::error_code ec;
            EnableWindow(GetDlgItem(dlg,IDC_RESTORE_CONFIG),std::filesystem::is_regular_file(appDirectory()/L"settings.toml.bak",ec));
        }
        if (page==IDC_KEYMAP) keys.show();
        if (page==IDC_APPEARANCE) look.update(dlg);
        else KillTimer(dlg,IDC_SAMPLE);
        hint(dlg);
        if (ready && page==IDC_KEYMAP) SetFocus(GetDlgItem(dlg,IDC_KEYFILTER));
        RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    }
    void init(HWND dlg) {
        style.init(dlg,initial);
        look.init(dlg,initial);
        SetDlgItemTextW(dlg,IDC_CONFIG_FILE,(appDirectory()/L"settings.toml").c_str());
        for (auto shell:{L"cmd.exe",L"powershell.exe -NoLogo",L"pwsh.exe -NoLogo",L"wsl.exe"})
            SendDlgItemMessageW(dlg,IDC_SHELL,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(shell));
        SetDlgItemTextW(dlg,IDC_SHELL,initial.shell.c_str());
        SetDlgItemTextW(dlg,IDC_WORKFILE,initial.defaultWorkspace.c_str());
        SetDlgItemInt(dlg,IDC_HISTORY,initial.history,FALSE);
        CheckDlgButton(dlg,IDC_RESTORE,initial.restoreSessions);
        CheckDlgButton(dlg,IDC_AUTOCOPY,initial.copyOnSelect);
        CheckDlgButton(dlg,IDC_PASTEKEY,initial.ctrlVPaste);
        CheckDlgButton(dlg,IDC_OPENKEY,initial.ctrlOPreview);
        CheckDlgButton(dlg,IDC_INHERIT,initial.inheritDirectory);
        CheckDlgButton(dlg,IDC_RIGHT_CLICK,initial.rightClickMenu);
        CheckDlgButton(dlg,IDC_REMEMBER_LAYOUT,initial.rememberLayout);
        keys.init(dlg);
        select(dlg,IDC_APPEARANCE);
        ready=true;
    }
    void save(HWND dlg) {
        Settings updated=initial;
        try {
            look.read(dlg,updated);
            updated.history=optionNumber(dlg,IDC_HISTORY,0,20000,L"滚动历史范围为 0 到 20000 行");
        } catch (const InvalidField& e) {
            select(dlg,e.id==IDC_HISTORY?IDC_STARTUP:IDC_APPEARANCE);
            invalid=e.id;
            SetDlgItemTextW(dlg,IDC_OPTIONS_INFO,e.message);
            SetFocus(GetDlgItem(dlg,e.id));
            MessageBeep(MB_ICONWARNING);
            return;
        }
        updated.shell=dialogText(dlg,IDC_SHELL);
        updated.defaultWorkspace=dialogText(dlg,IDC_WORKFILE);
        updated.restoreSessions=IsDlgButtonChecked(dlg,IDC_RESTORE)==BST_CHECKED;
        updated.copyOnSelect=IsDlgButtonChecked(dlg,IDC_AUTOCOPY)==BST_CHECKED;
        updated.ctrlVPaste=IsDlgButtonChecked(dlg,IDC_PASTEKEY)==BST_CHECKED;
        updated.ctrlOPreview=IsDlgButtonChecked(dlg,IDC_OPENKEY)==BST_CHECKED;
        updated.inheritDirectory=IsDlgButtonChecked(dlg,IDC_INHERIT)==BST_CHECKED;
        updated.rightClickMenu=IsDlgButtonChecked(dlg,IDC_RIGHT_CLICK)==BST_CHECKED;
        updated.rememberLayout=IsDlgButtonChecked(dlg,IDC_REMEMBER_LAYOUT)==BST_CHECKED;
        updated.keys=keys.value();
        savePreferences(appDirectory()/L"settings.toml",initial,updated);
        EndDialog(dlg,IDOK);
    }
    bool command(HWND dlg,int id,int code) {
        if (invalid && ((invalid==id && (code==EN_CHANGE || code==CBN_EDITCHANGE || code==CBN_SELCHANGE))
                     || id==IDC_RESETLOOK)) hint(dlg);
        if ((id>=IDC_APPEARANCE && id<=IDC_KEYMAP) || id==IDC_CONFIG_PAGE) select(dlg,id);
        else if (id==IDC_IMPORT_CONFIG || id==IDC_EXPORT_CONFIG || id==IDC_RESTORE_CONFIG) transferConfig(dlg,id);
        else if (id==IDOK) save(dlg);
        else if (id==IDCANCEL) EndDialog(dlg,IDCANCEL);
        else if (id==IDC_PICK_WORKFILE) browseWorkspace(dlg);
        else if (id==IDC_CLEAR_WORKFILE) SetDlgItemTextW(dlg,IDC_WORKFILE,L"");
        else if (id==IDC_RESETLOOK) {
            look.populate(dlg,Settings{});
            look.update(dlg);
        } else if (page==IDC_KEYMAP) return keys.command(id,code);
        else if (page==IDC_APPEARANCE && (code==CBN_SELCHANGE || code==CBN_EDITCHANGE ||
                 code==EN_CHANGE || code==BN_CLICKED)) look.update(dlg);
        else return false;
        return true;
    }
};
INT_PTR CALLBACK optionsProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        reinterpret_cast<Options*>(lp)->init(dlg);
        return TRUE;
    }
    auto form=reinterpret_cast<Options*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!form) return FALSE;
    if (msg==WM_COMMAND) return form->ready && form->command(dlg,LOWORD(wp),HIWORD(wp));
    if (msg==WM_DPICHANGED) PostMessageW(dlg,relayout,0,0);
    if (msg==relayout) {
        fitListRows(dlg,IDC_BINDING,9);
        if (form->page==IDC_APPEARANCE) form->look.update(dlg);
        return TRUE;
    }
    if (msg==WM_TIMER && wp==IDC_SAMPLE) {
        form->look.tick(dlg);
        return TRUE;
    }
    if (msg==WM_DRAWITEM) {
        auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (item.CtlID==IDC_SAMPLE) form->look.paint(dlg,item,form->style.input);
        else if (item.CtlID==IDC_BINDING) form->keys.paint(item,form->style);
        else if ((item.CtlID>=IDC_APPEARANCE && item.CtlID<=IDC_KEYMAP) || item.CtlID==IDC_CONFIG_PAGE)
            form->style.button(item,true,item.CtlID==UINT(form->page));
        else return form->style.control(msg,wp,lp);
        return TRUE;
    }
    return form->style.control(msg,wp,lp);
} catch (const std::exception& e) {
    MessageBoxW(dlg,wide(e.what()).c_str(),L"My Cmd · 设置",MB_ICONWARNING);
    if (msg==WM_INITDIALOG) EndDialog(dlg,IDCANCEL);
    return TRUE;
}

struct Rename {
    TabOptions value;
    const std::vector<std::wstring>& groups;
    Theme theme;
    DialogStyle style;
};
INT_PTR CALLBACK tabNameProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) try {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        auto& form=*reinterpret_cast<Rename*>(lp);
        form.style.init(dlg,form.theme);
        auto edit=GetDlgItem(dlg,IDC_TABNAME);
        SendMessageW(edit,EM_SETLIMITTEXT,MaxTabName,0);
        SetWindowTextW(edit,form.value.name.c_str());
        for (const auto& group:form.groups)
            SendDlgItemMessageW(dlg,IDC_TAB_GROUP,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(group.c_str()));
        SendDlgItemMessageW(dlg,IDC_TAB_GROUP,CB_LIMITTEXT,MaxTabName,0);
        SetDlgItemTextW(dlg,IDC_TAB_GROUP,form.value.group.c_str());
        for (auto name:tabColorNames)
            SendDlgItemMessageW(dlg,IDC_TAB_COLOR,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,IDC_TAB_COLOR,CB_SETCURSEL,form.value.color,0);
        SendMessageW(edit,EM_SETSEL,0,-1);
        return TRUE;
    }
    auto form=reinterpret_cast<Rename*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!form) return FALSE;
    if (msg==WM_DRAWITEM && wp==IDC_COLOR_SAMPLE) {
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        auto i=size_t(SendDlgItemMessageW(dlg,IDC_TAB_COLOR,CB_GETCURSEL,0,0));
        auto rgb=i<std::size(tabColors)?tabColors[i]:0;
        auto brush=CreateSolidBrush(rgb?RGB(rgb>>16,(rgb>>8)&255,rgb&255):form->style.field);
        FillRect(item.hDC,&item.rcItem,brush);
        DeleteObject(brush);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return form->style.control(msg,wp,lp);
    if (LOWORD(wp)==IDC_TAB_COLOR && HIWORD(wp)==CBN_SELCHANGE) {
        InvalidateRect(GetDlgItem(dlg,IDC_COLOR_SAMPLE),nullptr,TRUE);
        return TRUE;
    }
    if (LOWORD(wp)==IDOK) {
        form->value.name=cleanTabName(dialogText(dlg,IDC_TABNAME));
        form->value.group=cleanTabName(dialogText(dlg,IDC_TAB_GROUP));
        auto color=unsigned(SendDlgItemMessageW(dlg,IDC_TAB_COLOR,CB_GETCURSEL,0,0));
        form->value.color=color<std::size(tabColors)?color:0;
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (LOWORD(wp)==IDCANCEL) { EndDialog(dlg,IDCANCEL); return TRUE; }
    return FALSE;
} catch (const std::exception&) { EndDialog(dlg,IDCANCEL); return TRUE; }
}
std::optional<TabOptions> editTabName(HWND parent,const Theme& theme,TabOptions initial,const std::vector<std::wstring>& groups) {
    Rename form{std::move(initial),groups,theme,{}};
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_TABNAME),parent,tabNameProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("无法打开重命名窗口");
    if (result!=IDOK) return std::nullopt;
    return form.value;
}
bool showPreferences(HWND parent,const Settings& current) {
    Options form(current);
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_PREFERENCES),parent,optionsProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("无法打开设置窗口");
    return result==IDOK;
}
