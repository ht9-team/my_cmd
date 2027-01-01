#include "preferences.hpp"
#include "dialogs.h"
#include <commdlg.h>
#include <stdexcept>

void transferConfig(HWND dlg,int command) {
    auto path=appDirectory()/L"settings.toml";
    bool exporting=command==IDC_EXPORT_CONFIG;
    auto chosen=appDirectory()/L"settings.toml.bak";
    if (command!=IDC_RESTORE_CONFIG) {
        wchar_t file[32768]{};
        if (exporting) wcscpy_s(file,L"my-cmd-settings.toml");
        OPENFILENAMEW of{sizeof(of)};
        of.hwndOwner=dlg;
        of.lpstrTitle=exporting?L"导出已保存的 My Cmd 设置":L"选择可信的 My Cmd 设置";
        of.lpstrFilter=exporting?L"TOML (*.toml)\0*.toml\0":L"设置或备份 (*.toml, *.bak)\0*.toml;*.bak\0";
        of.lpstrDefExt=L"toml";
        of.lpstrFile=file;
        of.nMaxFile=DWORD(std::size(file));
        of.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(exporting?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(exporting?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) {
            if (CommDlgExtendedError()) throw std::runtime_error("无法打开配置文件选择窗口");
            return;
        }
        chosen=file;
    }
    if (exporting) {
        exportSettingsFile(path,chosen);
        SetDlgItemTextW(dlg,IDC_OPTIONS_INFO,L"已导出磁盘中的配置，未保存的编辑仍保留在窗口内。");
        return;
    }
    auto file=readSettingsFile(chosen,path);
    const auto& config=file.values;
    auto message=L"即将应用 "+chosen.filename().wstring()+L"\r\n\r\n默认命令    "+
        (config.shell.empty()?L"内置 CMD":config.shell)+L"\r\n字体    "+config.font+L"  "+
        std::to_wstring(config.size)+L"\r\n远程连接    "+std::to_wstring(config.profiles.size())+
        L" 项\r\n\r\n配置可更改新会话的启动命令。请确认文件来源可信。\r\n"
        L"将放弃未保存的编辑，备份并替换当前配置。继续吗？";
    if (MessageBoxW(dlg,message.c_str(),L"My Cmd · 确认替换设置",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) return;
    if (!IsWindow(dlg)) return;
    installSettingsFile(path,file.bytes);
    EndDialog(dlg,IDOK);
}
