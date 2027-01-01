#include "terminal_edit.hpp"
#include "clipboard.hpp"
#include "keys.hpp"
#include "resources.hpp"
#include <commdlg.h>
#include <stdexcept>
#include <utility>

std::wstring copyTerminalText(HWND owner,Pane& pane,CopyMode mode) {
    auto text=mode!=CopyMode::cursorLine && pane.selection
        ? pane.screen.selection(pane.selection->start,pane.selection->end) : pane.screen.cursorLine();
    if (text.empty()) return L"没有可复制的文字";
    if (!clipboard::writeText(owner,text)) return L"未能复制文字";
    if (mode!=CopyMode::automatic) pane.selection.reset();
    return L"已复制 "+std::to_wstring(text.size())+L" 个字符";
}
std::wstring exportTranscript(HWND hwnd,const Screen& screen,bool save) {
    // Capture before opening the modal picker. While it pumps messages
    // another tab may become active or the emitting process may exit.
    auto text=screen.transcript();
    if (text.empty()) return L"当前窗格没有可导出的文字";
    if (!save) {
        if (!clipboard::writeText(hwnd,text)) throw std::runtime_error("无法复制输出");
        return L"已复制全部输出";
    }
    std::wstring path(32768,L'\0');
    path.replace(0,10,L"my_cmd.txt");
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=hwnd;
    dialog.lpstrFilter=L"UTF-8 文本\0*.txt\0日志文件\0*.log\0所有文件\0*.*\0";
    dialog.lpstrTitle=L"导出当前窗格的终端输出";
    dialog.lpstrDefExt=L"txt";
    dialog.lpstrFile=path.data();
    dialog.nMaxFile=DWORD(path.size());
    dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&dialog)) {
        if (CommDlgExtendedError()) throw std::runtime_error("无法选择输出文件");
        return {};
    }
    writeAtomic(path.c_str(),utf8(text),true,true);
    return L"已保存 UTF-8 文本";
}
PendingPaste preparePaste(HWND hwnd,bool remote,bool image,bool singleLine) {
    auto text=image?std::wstring{}:clipboard::readText(hwnd);
    if (text.empty() && !singleLine && (image || clipboard::hasImage())) {
        if (remote) return {{},L"远程窗格不粘贴本机图片路径，请用 SFTP 传输"};
        auto path=clipboard::saveImage(hwnd);
        auto quoted=L"\""+path.wstring()+L"\"";
        return {std::move(quoted),L"已粘贴本地 PNG 路径    "+path.filename().wstring()};
    }
    if (text.empty()) return {{},L"剪贴板中没有文字"};
    if (singleLine) text=flattenPaste(text);
    if (text.size()>5120 || text.find_first_of(L"\r\n")!=text.npos) {
        auto preview=text.substr(0,300);
        if (text.size()>preview.size()) preview+=L"…";
        auto prompt=L"将粘贴 "+std::to_wstring(text.size())+
            L" 个字符。换行可能立即执行命令，请确认以下内容。\r\n\r\n"+preview;
        if (MessageBoxW(hwnd,prompt.c_str(),L"My Cmd · 确认粘贴",
                        MB_ICONWARNING|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return {};
    }
    auto count=text.size();
    return {std::move(text),L"已粘贴 "+std::to_wstring(count)+L" 个字符"};
}
