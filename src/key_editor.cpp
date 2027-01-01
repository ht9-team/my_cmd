#include "key_editor.hpp"
#include "commands.hpp"
#include "dialogs.h"
#include <stdexcept>

namespace {
std::wstring shortcut(const Shortcuts& keys,size_t index) {
    auto label=keys.label(bindings[index].action,L"");
    return label.empty()?L"未绑定":label;
}
std::wstring rowText(const Shortcuts& keys,size_t i) {
    const auto& b=bindings[i];
    return std::wstring(b.title)+L" "+b.group+L" "+shortcut(keys,i);
}
bool matches(const Shortcuts& keys,size_t i,std::wstring_view query) {
    const auto& b=bindings[i];
    return matchesTerms(rowText(keys,i)+L" key_"+wide(b.key)+L" "+b.aliases,query);
}
}
void KeyEditor::init(HWND dlg) {
    dialog=dlg;
    list=GetDlgItem(dialog,IDC_BINDING);
    fitListRows(dlg,IDC_BINDING,9);
    input.attach(dlg,IDC_KEYFILTER,IDC_BINDING,IDC_LETTER);
    SendDlgItemMessageW(dlg,IDC_KEYFILTER,EM_SETLIMITTEXT,128,0);
    auto combo=GetDlgItem(dlg,IDC_LETTER);
    SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"禁用"));
    for (wchar_t c=L'A';c<=L'Z';++c) {
        wchar_t label[]{c,0};
        SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
    }
    refresh(0);
}
size_t KeyEditor::selected() const {
    auto row=SendMessageW(list,LB_GETCURSEL,0,0);
    return row==LB_ERR?std::size(bindings):size_t(SendMessageW(list,LB_GETITEMDATA,row,0));
}
void KeyEditor::show() const {
    bool empty=SendMessageW(list,LB_GETCOUNT,0,0)==0;
    ShowWindow(list,empty?SW_HIDE:SW_SHOWNA);
    ShowWindow(GetDlgItem(dialog,IDC_KEY_EMPTY),empty?SW_SHOWNA:SW_HIDE);
}
void KeyEditor::details(std::wstring_view note) const {
    auto i=selected();
    bool valid=i<std::size(bindings);
    EnableWindow(GetDlgItem(dialog,IDC_LETTER),valid);
    EnableWindow(GetDlgItem(dialog,IDC_RESETONE),valid);
    auto c=valid?draft.letters[i]:0;
    SendDlgItemMessageW(dialog,IDC_LETTER,CB_SETCURSEL,c?c-L'A'+1:0,0);
    SetDlgItemTextW(dialog,IDC_KEY_NAME,valid?bindings[i].title:L"");
    SetDlgItemTextW(dialog,IDC_KEYMOD,!valid?L"":bindings[i].alt?L"Ctrl+Alt+":L"Ctrl+Shift+");
    auto hint=valid?L"默认  "+shortcut(Shortcuts{},i):std::wstring{};
    SetDlgItemTextW(dialog,IDC_KEY_DEFAULT,hint.c_str());
    SetDlgItemTextW(dialog,IDC_KEYINFO,!note.empty()?std::wstring(note).c_str():
        valid?L"选择已用的字母会交换同组的两个快捷键。":L"请尝试其他名称或清空搜索。");
}
void KeyEditor::refresh(size_t preferred,std::wstring_view note) const {
    auto query=dialogText(dialog,IDC_KEYFILTER);
    int selectedRow=0,count=0;
    int top=int(SendMessageW(list,LB_GETTOPINDEX,0,0));
    SendMessageW(list,LB_RESETCONTENT,0,0);
    for (size_t i=0;i<std::size(bindings);++i) {
        if (!matches(draft,i,query)) continue;
        auto text=rowText(draft,i);
        auto row=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
        if (row<0) throw std::runtime_error("无法列出快捷键");
        SendMessageW(list,LB_SETITEMDATA,row,i);
        if (i==preferred) selectedRow=int(row);
        ++count;
    }
    if (count) {
        if (top>0 && selectedRow>=top && selectedRow<top+9) SendMessageW(list,LB_SETTOPINDEX,top,0);
        SendMessageW(list,LB_SETCURSEL,selectedRow,0);
    }
    auto total=std::to_wstring(count)+L" / "+std::to_wstring(std::size(bindings));
    SetDlgItemTextW(dialog,IDC_KEY_COUNT,total.c_str());
    show();
    details(note);
    InvalidateRect(list,nullptr,FALSE);
}
void KeyEditor::assign(wchar_t letter) {
    auto i=selected();
    if (i>=std::size(bindings)) return;
    auto other=draft.assign(i,letter);
    std::wstring note;
    if (other) note=std::wstring(bindings[*other].title)+L" 已改为 "+shortcut(draft,*other);
    // Do not let a query for the old shortcut silently switch the editor
    // to a different action when the user continues changing the letter.
    if (!matches(draft,i,dialogText(dialog,IDC_KEYFILTER))) SetDlgItemTextW(dialog,IDC_KEYFILTER,L"");
    refresh(i,note);
}
bool KeyEditor::command(int id,int code) {
    if (id==IDC_KEYFILTER && code==EN_CHANGE) refresh(selected());
    else if (id==IDC_BINDING && code==LBN_SELCHANGE) details();
    else if (id==IDC_BINDING && code==LBN_DBLCLK) SetFocus(GetDlgItem(dialog,IDC_LETTER));
    else if (id==IDC_LETTER && code==CBN_SELCHANGE) {
        auto n=SendDlgItemMessageW(dialog,IDC_LETTER,CB_GETCURSEL,0,0);
        if (n>=0 && n<=26) assign(n?wchar_t(L'A'+n-1):0);
    } else if (id==IDC_RESETONE) {
        auto i=selected();
        if (i<std::size(bindings)) assign(bindings[i].letter);
    } else if (id==IDC_RESETKEYS) {
        auto i=selected();
        draft=Shortcuts{};
        SetDlgItemTextW(dialog,IDC_KEYFILTER,L"");
        refresh(i,L"已恢复全部默认快捷键。保存设置后生效。");
    } else return false;
    return true;
}
void KeyEditor::paint(const DRAWITEMSTRUCT& item,const DialogStyle& style) const {
    if (item.itemID==UINT(-1) || item.itemData>=std::size(bindings)) return;
    auto& b=bindings[item.itemData];
    style.row(item,b.title,b.group,shortcut(draft,item.itemData));
}
