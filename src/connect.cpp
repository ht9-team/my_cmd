#include "connect.hpp"
#include "dialogs.h"
#include "settings.hpp"
#include <commdlg.h>
#include <stdexcept>

namespace {
struct Form {
    const std::vector<Remote>& profiles;
    Remote remote;
    void populate(HWND dlg) const {
        SetDlgItemTextW(dlg,IDC_HOST,remote.host.c_str());
        SetDlgItemTextW(dlg,IDC_USER,remote.user.c_str());
        SetDlgItemInt(dlg,IDC_PORT,remote.port,FALSE);
        SetDlgItemTextW(dlg,IDC_KEYFILE,remote.identity.c_str());
        SetDlgItemTextW(dlg,IDC_HOST_FINGERPRINT,remote.hostKey.c_str());
    }
    bool submit(HWND dlg) {
        auto read=[&](int id) {
            std::wstring text(GetWindowTextLengthW(GetDlgItem(dlg,id))+1,L'\0');
            text.resize(GetDlgItemTextW(dlg,id,text.data(),int(text.size())));
            return text;
        };
        auto host=read(IDC_HOST);
        if (remote.host!=host) remote.name.clear();
        remote.host=host;
        remote.user=read(IDC_USER);
        remote.identity=read(IDC_KEYFILE);
        remote.hostKey=read(IDC_HOST_FINGERPRINT);
        remote.sftp=SendDlgItemMessageW(dlg,IDC_PROTOCOL,CB_GETCURSEL,0,0)==1;
        auto port=read(IDC_PORT);
        if (port.empty() || port.size()>5 || port.find_first_not_of(L"0123456789")!=port.npos)
            throw std::runtime_error("请检查连接端口。");
        remote.port=std::stoi(port);
        remote.validate();
        if (!remote.identity.empty() && !std::filesystem::is_regular_file(remote.identity))
            throw std::runtime_error("找不到指定密钥文件。");
        return true;
    }
};
INT_PTR CALLBACK connectProc(HWND dlg,UINT msg,WPARAM wp,LPARAM lp) {
    auto form=reinterpret_cast<Form*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (msg==WM_INITDIALOG) {
        form=reinterpret_cast<Form*>(lp);
        SetWindowLongPtrW(dlg,DWLP_USER,lp);
        auto add=[&](int id,const wchar_t* label) {
            SendDlgItemMessageW(dlg,id,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        };
        add(IDC_PROFILE,L"快速连接");
        for (auto& p:form->profiles) add(IDC_PROFILE,p.name.c_str());
        add(IDC_PROTOCOL,L"SSH");
        add(IDC_PROTOCOL,L"SFTP");
        SendDlgItemMessageW(dlg,IDC_PROTOCOL,CB_SETCURSEL,form->remote.sftp,0);
        SendDlgItemMessageW(dlg,IDC_PROFILE,CB_SETCURSEL,0,0);
        form->populate(dlg);
        SetFocus(GetDlgItem(dlg,IDC_HOST));
        return FALSE;
    }
    if (msg!=WM_COMMAND || !form) return FALSE;
    try {
        switch(LOWORD(wp)) {
        case IDC_PROFILE:
            if (HIWORD(wp)==CBN_SELCHANGE) {
                auto i=SendDlgItemMessageW(dlg,IDC_PROFILE,CB_GETCURSEL,0,0);
                form->remote=i>0?form->profiles.at(size_t(i-1)):Remote{};
                form->populate(dlg);
            }
            return TRUE;
        case IDC_BROWSE: {
            wchar_t file[32768]{};
            OPENFILENAMEW of{sizeof(of)};
            of.hwndOwner=dlg;
            of.lpstrFilter=L"PuTTY Private Key\0*.ppk\0All files\0*.*\0";
            of.lpstrFile=file;
            of.nMaxFile=DWORD(std::size(file));
            of.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&of)) SetDlgItemTextW(dlg,IDC_KEYFILE,file);
            return TRUE;
        }
        case IDOK: if (form->submit(dlg)) EndDialog(dlg,IDOK); return TRUE;
        case IDCANCEL: EndDialog(dlg,IDCANCEL); return TRUE;
        }
    } catch (const std::exception& ex) {
        MessageBoxW(dlg,wide(ex.what()).c_str(),L"My Cmd",MB_ICONWARNING);
        return TRUE;
    }
    return FALSE;
}
}
std::optional<Remote> connectDialog(HWND parent,const std::vector<Remote>& profiles,bool sftp) {
    Form form{profiles,{}};
    form.remote.sftp=sftp;
    auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_CONNECT),parent,connectProc,
                                reinterpret_cast<LPARAM>(&form));
    if (result==-1) throw std::runtime_error("Cannot create connection dialog");
    if (result==IDOK) return form.remote;
    return std::nullopt;
}
