#include <windows.h>
#include <tlhelp32.h>
#include "actions.hpp"
#include "dialogs.h"
#include <vector>
#include <filesystem>
#include <cwchar>
#include <cstring>
#include <array>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "gui_app.hpp"

// Launched inside the packaged terminal to exercise the real UTF-16/UTF-8 boundary.
// Checking both the console input and selected screen text catches errors in either direction.
static int probe(const wchar_t* eventName) {
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE),output=GetStdHandle(STD_OUTPUT_HANDLE);
    if (!SetConsoleTitleW(L"PROBE_READY")) return 11;
    wchar_t line[128]{};
    DWORD n=0;
    if (!ReadConsoleW(input,line,127,&n,nullptr)) return 12;
    std::wstring entered(line,n);
    entered.resize(entered.find_last_not_of(L"\r\n")+1);
    if (entered!=L"中文输入🚀") {
        std::wstring detail=L"PROBE_MISMATCH UTF16";
        for (auto ch:entered) detail+=L" "+std::to_wstring(unsigned(ch));
        SetConsoleTitleW(detail.c_str());
        return 12;
    }
    constexpr wchar_t response[]=L"\r\n回显成功 ABC-42\r\n";
    if (!WriteConsoleW(output,response,DWORD(std::size(response)-1),&n,nullptr)) return 13;
    if (!SetConsoleTitleW(L"中文回显成功")) return 14;
    if (!ReadConsoleW(input,line,127,&n,nullptr) || !std::wstring(line,n).starts_with(L"ABC-42")) return 17;
    SetConsoleTitleW(L"PASTE_OK");
    for (int i=0;i<2;++i) {
        wchar_t inputPath[4096]{};
        if (!ReadConsoleW(input,inputPath,4095,&n,nullptr)) return 18;
        std::wstring text(inputPath,n);
        text.resize(text.find_last_not_of(L"\r\n")+1);
        if (text.size()<3 || text.front()!=L'"' || text.back()!=L'"') return 19;
        std::filesystem::path file(text.substr(1,text.size()-2));
        if (!std::filesystem::equivalent(file.parent_path(),std::filesystem::temp_directory_path())) return 20;
        if (!file.filename().wstring().starts_with(L"MyCmd-") || file.extension()!=L".png") return 21;
        std::ifstream in(file,std::ios::binary);
        std::array<unsigned char,24> png{};
        if (!in.read(reinterpret_cast<char*>(png.data()),png.size())) return 22;
        if (std::memcmp(png.data(),"\x89PNG\r\n\x1A\n",8)!=0) return 23;
        auto dimension=[&](int k) {
            return png[k]*0x1000000u+png[k+1]*0x10000u+png[k+2]*0x100u+png[k+3];
        };
        if (i==0 && (dimension(16)<32 || dimension(16)>300 || dimension(20)>150)) return 24;
        if (i==1 && (dimension(16)!=3 || dimension(20)!=2)) return 25;
        in.close();
        std::filesystem::remove(file);
        SetConsoleTitleW(i?L"DIB_PASTE_OK":L"PNG_PASTE_OK");
    }
    HANDLE gate=OpenEventW(SYNCHRONIZE,FALSE,eventName);
    if (!gate) return 15;
    auto status=WaitForSingleObject(gate,20000);
    CloseHandle(gate);
    return status==WAIT_OBJECT_0 ? 0 : 16;
}
bool checkClipboard(HWND expectedOwner,const wchar_t* expected) {
    if (GetClipboardOwner()!=expectedOwner) return false;
    if (!OpenClipboard(nullptr)) return false;
    HANDLE h=GetClipboardData(CF_UNICODETEXT);
    auto text=h ? static_cast<const wchar_t*>(GlobalLock(h)) : nullptr;
    bool ok=text && std::wstring(text).find(expected)!=std::wstring::npos;
    if (text) {
        GlobalUnlock(h);
    }
    CloseClipboard();
    return ok;
}
static bool copiedPicture(HWND owner,bool cropped) {
    if (GetClipboardOwner()!=owner || !OpenClipboard(nullptr)) return false;
    auto png=GetClipboardData(RegisterClipboardFormatW(L"PNG"));
    auto dib=GetClipboardData(CF_DIB);
    auto info=dib?static_cast<const BITMAPINFOHEADER*>(GlobalLock(dib)):nullptr;
    bool ok=info && png && GlobalSize(png)>100 && (cropped?info->biWidth<300:info->biWidth>400);
    if (ok) {
        auto pixels=reinterpret_cast<const DWORD*>(info+1);
        int n=info->biWidth*std::abs(info->biHeight);
        bool content=false;
        for (int i=0;i<n;++i) if (pixels[i]!=pixels[0]) { content=true; break; }
        ok=content;
    }
    if (info) GlobalUnlock(dib);
    CloseClipboard();
    return ok;
}
static void putBitmap(HWND owner) {
    // A padded, bottom-up 24-bit DIB, as supplied by many Windows applications.
    auto dib=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(BITMAPINFOHEADER)+24);
    auto header=static_cast<BITMAPINFOHEADER*>(GlobalLock(dib));
    if (!header) throw std::runtime_error("Cannot allocate bitmap");
    header->biSize=sizeof(*header);
    header->biWidth=3; header->biHeight=2; header->biPlanes=1; header->biBitCount=24;
    header->biSizeImage=24;
    std::memset(header+1,0x7A,24);
    GlobalUnlock(dib);
    if (!OpenClipboard(owner)) throw std::runtime_error("Cannot open test clipboard");
    bool ok=EmptyClipboard() && SetClipboardData(CF_DIB,dib);
    CloseClipboard();
    if (!ok) throw std::runtime_error("Cannot set test bitmap");
}
int capture(HWND window,const char* name,int px,int py) {
    RECT rc{};
    GetClientRect(window,&rc);
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    auto& h=info.bmiHeader;
    h.biSize=sizeof(h);
    h.biWidth=rc.right;
    h.biHeight=-rc.bottom;
    h.biPlanes=1;
    h.biBitCount=32;
    h.biCompression=BI_RGB;
    void* pixels=nullptr;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if (!bitmap || !pixels) throw std::runtime_error("Bitmap allocation failed");
    auto old=SelectObject(dc,bitmap);
    if (!PrintWindow(window,dc,PW_CLIENTONLY)) throw std::runtime_error("PrintWindow failed");
    GdiFlush();
    int divider=-1;
    auto row=static_cast<const DWORD*>(pixels)+(rc.bottom/2)*rc.right;
    for (int x=1;x<rc.right;++x) if ((row[x]&0xffffff)==0x374356) { divider=x; break; }
    if (px>=0 && py>=0 && px<rc.right && py<rc.bottom)
        divider=int(static_cast<const DWORD*>(pixels)[py*rc.right+px]&0xffffff);
    BITMAPFILEHEADER header{};
    header.bfType=0x4d42;
    header.bfOffBits=sizeof(header)+sizeof(h);
    size_t size=size_t(rc.right)*rc.bottom*4;
    header.bfSize=DWORD(header.bfOffBits+size);
    std::ofstream out;
    if (name) out.open(name,std::ios::binary);
    if (name) out.write(reinterpret_cast<const char*>(&header),sizeof(header));
    if (name) out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    if (name) out.write(static_cast<const char*>(pixels),size);
    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    if (name && !out) throw std::runtime_error("Cannot write window image");
    return divider;
}
static void checkPackage(App& app,const wchar_t* exe) {
    wchar_t testExe[MAX_PATH]{};
    GetModuleFileNameW(nullptr,testExe,MAX_PATH);
    std::wstring name=L"Local\\MyCmdTest_"+std::to_wstring(GetCurrentProcessId());
    HANDLE gate=CreateEventW(nullptr,TRUE,FALSE,name.c_str());
    if (!gate) throw std::runtime_error("Could not create probe completion event");
    app.launch(exe,L"\""+std::wstring(testExe)+L"\" --probe "+name);
    app.wait([&]{return app.caption().find(L"PROBE_READY")!=std::wstring::npos;},"Standalone GUI without settings.toml");
    // Synthetic committed input checks the Win32 message boundary, not a
    // particular desktop IME's candidate UI.
    app.send(WM_IME_STARTCOMPOSITION,0);
    app.send(WM_IME_CHAR,L'中');
    app.send(WM_IME_CHAR,L'文');
    app.send(WM_IME_ENDCOMPOSITION,0);
    app.send(WM_CHAR,L'输');
    app.send(WM_CHAR,L'入');
    if (!SendMessageW(app.window,WM_UNICHAR,UNICODE_NOCHAR,0)) throw std::runtime_error("WM_UNICHAR probe");
    app.send(WM_UNICHAR,0x1f680);
    app.type(L"");
    app.wait([&]{return app.caption().find(L"中文回显成功")!=std::wstring::npos;},"IME, UTF-16 and WM_UNICHAR through ConPTY exactly once");
    app.wait([&]{
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard(app.window);
    },"Chinese screen selection copied as Unicode");
    app.send(WM_COMMAND,SearchBuffer);
    auto edit=GetDlgItem(app.window,IDC_SEARCH);
    if (!edit || !IsWindowVisible(edit)) throw std::runtime_error("Missing search field");
    SendMessageW(edit,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"abc-42"));
    app.send(WM_COMMAND,FindPrevious);
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"ABC-42") || checkClipboard(app.window,L"回显成功"))
        throw std::runtime_error("Search must select only the matching text");
    app.send(WM_COMMAND,DismissSearch);
    app.send(WM_COMMAND,Paste);
    app.type(L"");
    app.wait([&]{return app.caption().find(L"PASTE_OK")!=std::wstring::npos;},"Actual Unicode clipboard paste into ConPTY");
    app.send(WM_COMMAND,CopyPicture);
    if (!copiedPicture(app.window,false)) throw std::runtime_error("Pane image missing");
    app.send(WM_COMMAND,SearchBuffer);
    SendMessageW(edit,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"abc-42"));
    app.send(WM_COMMAND,FindPrevious);
    app.send(WM_COMMAND,DismissSearch);
    app.send(WM_COMMAND,CopyPicture);
    if (!copiedPicture(app.window,true)) throw std::runtime_error("Cropped selection image missing");
    app.send(WM_COMMAND,Paste);
    app.type(L"");
    app.wait([&]{return app.caption().find(L"PNG_PASTE_OK")!=std::wstring::npos;},"Selected text to PNG and auto-pasted filename");
    putBitmap(app.window);
    app.send(WM_COMMAND,PasteImage);
    app.type(L"");
    app.wait([&]{return app.caption().find(L"DIB_PASTE_OK")!=std::wstring::npos;},"24-bit clipboard bitmap to PNG path");
    SetEvent(gate);
    if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Probe shutdown");
    CloseHandle(gate);
    DWORD code=1;
    if (!GetExitCodeProcess(app.pi.hProcess,&code) || code!=0) throw std::runtime_error("Probe exit status");
}
static HWND actionDialog(App& app,unsigned id,int child) {
    PostMessageW(app.window,WM_COMMAND,id,0);
    HWND dlg=nullptr;
    app.wait([&]{
        dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
        return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,child);
    },"Native action dialog");
    return dlg;
}
void nameTab(App& app,const wchar_t* name) {
    auto dlg=actionDialog(app,RenameTab,IDC_TABNAME);
    SendDlgItemMessageW(dlg,IDC_TABNAME,WM_SETTEXT,0,reinterpret_cast<LPARAM>(name));
    PostMessageW(dlg,WM_COMMAND,IDOK,0);
    app.wait([&]{return !IsWindow(dlg) && app.caption().find(name)!=std::wstring::npos;},"Apply tab name");
}
HWND filterPanes(App& app,const wchar_t* query,int expected) {
    auto dlg=actionDialog(app,SwitchPane,IDC_QUERY);
    SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(query));
    auto found=SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0);
    if (found!=expected) throw std::runtime_error("Pane filter expected "+std::to_string(expected)+
                                                 " entries, got "+std::to_string(found));
    return dlg;
}
// GetWindowText cannot read an edit owned by a different process.
static int optionValue(HWND dlg,int id) {
    wchar_t value[32]{};
    SendDlgItemMessageW(dlg,id,WM_GETTEXT,32,reinterpret_cast<LPARAM>(value));
    return _wtoi(value);
}
static void checkPreferences(App& app) {
    auto dlg=actionDialog(app,Preferences,IDC_THEME);
    auto show=[&](int id) { return IsWindowVisible(GetDlgItem(dlg,id))!=FALSE; };
    auto click=[&](int id) { SendDlgItemMessageW(dlg,id,BM_CLICK,0,0); };
    auto set=[&](int id,const wchar_t* text) {
        SendDlgItemMessageW(dlg,id,WM_SETTEXT,0,reinterpret_cast<LPARAM>(text));
    };
    auto select=[&](int id,int i) {
        if (SendDlgItemMessageW(dlg,id,CB_SETCURSEL,i,0)!=i) throw std::runtime_error("Cannot select setting");
        SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(dlg,id)));
    };
    auto current=[&](int id){return SendDlgItemMessageW(dlg,id,CB_GETCURSEL,0,0);};
    auto checked=[&](int id){return SendDlgItemMessageW(dlg,id,BM_GETCHECK,0,0)==BST_CHECKED;};
    auto count=[&]{return SendDlgItemMessageW(dlg,IDC_BINDING,LB_GETCOUNT,0,0);};
    if (!show(IDC_SAMPLE) || show(IDC_HISTORY) || show(IDC_BINDING) ||
        SendDlgItemMessageW(dlg,IDC_THEME,CB_GETCOUNT,0,0)!=26 || current(IDC_THEME)!=0)
        throw std::runtime_error("Appearance page or theme choices");
    if (capture(dlg,"preferences.bmp",3,3)!=0x10151F) throw std::runtime_error("Dark settings background");
    RECT sample{};
    GetClientRect(GetDlgItem(dlg,IDC_SAMPLE),&sample);
    POINT blue{sample.right*9/32,sample.bottom-MulDiv(18,GetDpiForWindow(dlg),96)};
    MapWindowPoints(GetDlgItem(dlg,IDC_SAMPLE),dlg,&blue,1);
    if (capture(dlg,nullptr,blue.x,blue.y)!=0x72A8F8) throw std::runtime_error("ANSI preview palette");
    select(IDC_THEME,24);
    set(IDC_FONTNAME,L"Consolas");
    set(IDC_LINEHEIGHT,L"150");
    set(IDC_PADDING,L"10");
    POINT pixel{3,3};
    MapWindowPoints(GetDlgItem(dlg,IDC_SAMPLE),dlg,&pixel,1);
    auto color=capture(dlg,"settings-preview.bmp",pixel.x,pixel.y);
    if (color!=0xFBF1C7) throw std::runtime_error("Light draft pixel was "+std::to_string(color));
    click(IDC_STARTUP);
    if (!show(IDC_HISTORY) || show(IDC_THEME) || show(IDC_KEYFILTER)) throw std::runtime_error("Startup visibility");
    set(IDC_WORKFILE,L"C:\\开发\\项目.toml");
    click(IDC_CLEAR_WORKFILE);
    if (SendDlgItemMessageW(dlg,IDC_WORKFILE,WM_GETTEXTLENGTH,0,0)) throw std::runtime_error("Clear workspace");
    set(IDC_HISTORY,L"20001");
    click(IDC_KEYMAP);
    SendMessageW(dlg,WM_COMMAND,IDOK,0);
    if (!show(IDC_HISTORY) || show(IDC_LETTER)) throw std::runtime_error("Reveal invalid history");
    click(IDC_APPEARANCE);
    set(IDC_LINEHEIGHT,L"99");
    click(IDC_STARTUP);
    SendMessageW(dlg,WM_COMMAND,IDOK,0);
    if (!show(IDC_LINEHEIGHT) || show(IDC_HISTORY)) throw std::runtime_error("Reveal invalid line height");
    PostMessageW(dlg,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(dlg);},"Cancel staged theme and invalid controls");
    dlg=actionDialog(app,Preferences,IDC_THEME);
    if (current(IDC_THEME)!=0 || optionValue(dlg,IDC_LINEHEIGHT)!=132 || optionValue(dlg,IDC_HISTORY)!=5000 || optionValue(dlg,IDC_PADDING)!=13)
        throw std::runtime_error("Canceled draft leaked");
    click(IDC_STARTUP);
    click(IDC_INHERIT);
    if (checked(IDC_RIGHT_CLICK) || !checked(IDC_REMEMBER_LAYOUT)) throw std::runtime_error("Mouse and layout defaults");
    click(IDC_RIGHT_CLICK);
    click(IDC_REMEMBER_LAYOUT);
    set(IDC_HISTORY,L"6543");
    capture(dlg,"settings-startup.bmp");
    click(IDC_CONFIG_PAGE);
    if (!show(IDC_IMPORT_CONFIG) || !show(IDC_EXPORT_CONFIG) || show(IDC_HISTORY) ||
        !SendDlgItemMessageW(dlg,IDC_CONFIG_FILE,WM_GETTEXTLENGTH,0,0))
        throw std::runtime_error("Configuration transfer page");
    capture(dlg,"settings-transfer.bmp");
    click(IDC_STARTUP);
    if (optionValue(dlg,IDC_HISTORY)!=6543) throw std::runtime_error("Transfer tab discarded draft");
    click(IDC_APPEARANCE);
    select(IDC_THEME,24);
    click(IDC_RESETLOOK);
    if (current(IDC_THEME)!=0 || !checked(IDC_INHERIT)) throw std::runtime_error("Reset appearance scope");
    select(IDC_CURSOR_SHAPE,2);
    click(IDC_CURSOR_BLINK);
    click(IDC_COLOR_EMOJI);
    set(IDC_LINEHEIGHT,L"145");
    set(IDC_PADDING,L"11");
    click(IDC_KEYMAP);
    if (count()!=31 || !show(IDC_BINDING) || show(IDC_HISTORY) || show(IDC_KEY_EMPTY))
        throw std::runtime_error("Shortcut page initial state");
    RECT area{};
    GetClientRect(GetDlgItem(dlg,IDC_BINDING),&area);
    if (area.bottom!=9*SendDlgItemMessageW(dlg,IDC_BINDING,LB_GETITEMHEIGHT,0,0))
        throw std::runtime_error("Partial shortcut row");
    capture(dlg,"settings-keys.bmp");
    auto navigate=[&](WPARAM key) { SendDlgItemMessageW(dlg,IDC_KEYFILTER,WM_KEYDOWN,key,1); };
    navigate(VK_NEXT);
    if (SendDlgItemMessageW(dlg,IDC_BINDING,LB_GETCURSEL,0,0)!=9 || current(IDC_LETTER)!='S'-'A'+1)
        throw std::runtime_error("Shortcut page down did not sync the editor");
    navigate(VK_PRIOR);
    navigate(VK_DOWN);
    if (current(IDC_LETTER)!='T'-'A'+1) throw std::runtime_error("Shortcut arrow selection");
    navigate(VK_UP);
    navigate(VK_RETURN);
    if (!IsWindow(dlg) || current(IDC_LETTER)!='J'-'A'+1) throw std::runtime_error("Enter should edit a shortcut");
    std::cout<<"ANSI preview palette and shortcut keyboard navigation OK"<<std::endl;
    set(IDC_KEYFILTER,L"not_an_action_123");
    if (count() || !show(IDC_KEY_EMPTY) || IsWindowEnabled(GetDlgItem(dlg,IDC_LETTER)))
        throw std::runtime_error("Shortcut empty feedback");
    set(IDC_KEYFILTER,L"窗格 ctrl+alt+z");
    if (count()!=1 || current(IDC_LETTER)!=26) throw std::runtime_error("Shortcut group search");
    select(IDC_LETTER,0);
    if (count()!=31 || current(IDC_LETTER)!=0) throw std::runtime_error("Keep disabled action selected");
    click(IDC_RESETONE);
    if (current(IDC_LETTER)!=26) throw std::runtime_error("Reset single shortcut");
    select(IDC_LETTER,'F'-'A'+1);
    set(IDC_KEYFILTER,L"switch_pane");
    if (count()!=1 || current(IDC_LETTER)!=26) throw std::runtime_error("Alt group swap");
    click(IDC_RESETKEYS);
    set(IDC_KEYFILTER,L"zoom_pane");
    if (current(IDC_LETTER)!=26) throw std::runtime_error("Reset grouped shortcuts");
    select(IDC_LETTER,'B'-'A'+1);
    set(IDC_KEYFILTER,L"palette");
    select(IDC_LETTER,'P'-'A'+1);
    PostMessageW(dlg,WM_COMMAND,IDOK,0);
    app.wait([&]{return !IsWindow(dlg);},"Save all preference pages");
    std::cout<<"Theme preview, cancel, range validation and 31 grouped shortcuts OK"<<std::endl;
}
static void preview(App& app,const wchar_t* exe) {
    app.launch(exe,L"cmd.exe /D /Q");
    MoveWindow(app.window,10,10,1020,620,TRUE);
    auto title=[&](const std::wstring& name) {
        app.type(L"title "+name);
        app.wait([&]{return app.caption().find(name)!=std::wstring::npos;},"Preview console ready");
    };
    app.type(L"cls & echo CLIPBOARD & title Selection");
    app.wait([&]{
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard(app.window,L"CLIPBOARD") && app.caption().find(L"Selection")!=std::wstring::npos;
    },"Selection fixture ready");
    const auto dragPoint=[&](int x) {
        int dpi=GetDpiForWindow(app.window);
        return MAKELPARAM(MulDiv(x,dpi,96),MulDiv(66,dpi,96));
    };
    auto sequence=GetClipboardSequenceNumber();
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,dragPoint(15));
    app.send(WM_MOUSEMOVE,MK_LBUTTON,dragPoint(132));
    app.send(WM_LBUTTONUP,0,dragPoint(132));
    if (sequence==GetClipboardSequenceNumber() || !checkClipboard(app.window,L"CLIPBOARD"))
        throw std::runtime_error("Drag should automatically copy the selected text");
    app.send(WM_COMMAND,CopyPicture);
    if (!copiedPicture(app.window,true)) throw std::runtime_error("Auto-copy lost picture selection");
    title(L"Workspace");
    app.send(WM_COMMAND,NewTab);
    title(L"Local shell");
    app.type(L"prompt $G$S & cls & cd portable & dir /b & title Build output");
    app.wait([&]{return app.caption().find(L"Build output")!=std::wstring::npos;},"Build output preview");
    app.send(WM_COMMAND,Right);
    app.type(L"prompt $G$S & cls");
    app.type(L"plink -V");
    app.wait([&] {
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard(app.window,L"plink: Release 0.85");
    },"Built-in Plink via CMD alias");
    app.type(L"title SSH tools");
    app.wait([&]{return app.caption().find(L"SSH tools")!=std::wstring::npos;},"SSH tools preview");
    Sleep(200);
    int split=capture(app.window,"terminal.bmp");
    RECT client{};
    GetClientRect(app.window,&client);
    if (std::abs(split-client.right/2)>10) throw std::runtime_error("Missing central divider");
    auto drag=[&](int from,int to) {
        app.send(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(from,client.bottom/2));
        app.send(WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(to,client.bottom/2));
        app.send(WM_LBUTTONUP,0,MAKELPARAM(to,client.bottom/2));
        app.send(WM_MOUSEMOVE,0,MAKELPARAM(3,client.bottom/2)); // remove hover tint
    };
    drag(client.right/2,client.right*2/5);
    int adjusted=capture(app.window,"adjusted.bmp");
    if (std::abs(adjusted-client.right*2/5)>10) throw std::runtime_error("Divider drag did not change layout");
    app.send(WM_COMMAND,ResetDividers);
    if (std::abs(capture(app.window,nullptr)-client.right/2)>10) throw std::runtime_error("Reset all dividers");
    std::cout<<"Divider drag and restore OK"<<std::endl;
    app.send(WM_COMMAND,SearchBuffer);
    auto edit=GetDlgItem(app.window,IDC_SEARCH);
    SendMessageW(edit,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Release"));
    app.send(WM_COMMAND,FindPrevious);
    Sleep(180);
    capture(app.window,"search.bmp");
    app.send(WM_COMMAND,DismissSearch);
    nameTab(app,L"构建与发布");
    app.send(WM_COMMAND,PinTab);
    app.send(WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(52,21));
    app.send(WM_MBUTTONUP,0,MAKELPARAM(52,21));
    if (app.caption().find(L"[1/2]")==std::wstring::npos) throw std::runtime_error("Pinned tab protection");
    int beforeZoom=capture(app.window,"pinned.bmp");
    app.send(WM_COMMAND,ZoomPane);
    if (capture(app.window,"zoomed.bmp")>=0) throw std::runtime_error("Divider still visible when zoomed");
    auto picker=filterPanes(app,L"",3);
    if (SendDlgItemMessageW(picker,IDC_RESULTS,LB_GETCURSEL,0,0)!=1)
        throw std::runtime_error("Select active pane in picker");
    capture(picker,"pane-picker.bmp");
    SendDlgItemMessageW(picker,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"build output"));
    if (SendDlgItemMessageW(picker,IDC_RESULTS,LB_GETCOUNT,0,0)!=1) throw std::runtime_error("Pane title filter");
    PostMessageW(picker,WM_COMMAND,IDOK,0);
    app.wait([&]{return app.caption().find(L"Build output")!=std::wstring::npos &&
                         app.caption().find(L"窗格已放大")!=std::wstring::npos;},"Switcher focuses hidden live pane");
    app.send(WM_COMMAND,NextPane);
    app.send(WM_COMMAND,ZoomPane);
    if (beforeZoom<0 || capture(app.window,nullptr)!=beforeZoom) throw std::runtime_error("Lost split after zoom");
    app.send(WM_COMMAND,PinTab);
    nameTab(app,L"");
    if (app.caption().find(L"构建与发布")!=std::wstring::npos) throw std::runtime_error("Clear custom title");
    // The top padding over the close glyph must only select the tab.
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(204,4));
    app.send(WM_LBUTTONUP,0,MAKELPARAM(204,4));
    if (app.caption().find(L"[1/2]")==std::wstring::npos) throw std::runtime_error("Close glyph hit bounds");
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(55,20));
    app.send(WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(280,20));
    app.send(WM_LBUTTONUP,0,MAKELPARAM(280,20));
    if (app.caption().find(L"[2/2]")==std::wstring::npos) throw std::runtime_error("Reorder after unpin");
    std::cout<<"Pin, middle-click protection, zoom, hidden pane selection and reset OK\n";
    MoveWindow(app.window,10,10,1120,735,TRUE);
    auto dialog=[&](unsigned id,int child) {
        return actionDialog(app,id,child);
    };
    auto rename=dialog(RenameTab,IDC_TABNAME);
    SendDlgItemMessageW(rename,IDC_TABNAME,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"构建与发布"));
    SendDlgItemMessageW(rename,IDC_TAB_GROUP,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"项目 A"));
    SendDlgItemMessageW(rename,IDC_TAB_COLOR,CB_SETCURSEL,2,0);
    SendMessageW(rename,WM_COMMAND,MAKEWPARAM(IDC_TAB_COLOR,CBN_SELCHANGE),0);
    capture(rename,"rename.bmp");
    PostMessageW(rename,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(rename);},"Cancel tab rename");
    auto connect=dialog(Ssh,IDC_HOST);
    capture(connect,"connection.bmp");
    PostMessageW(connect,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(connect);},"Cancel connection");
    checkPreferences(app);
    constexpr int chosenLetter='P'-'A'+1;
    auto palette=dialog(CommandPalette,IDC_QUERY);
    if (capture(palette,"commands.bmp",3,3)!=0x10151F) throw std::runtime_error("Dark picker background");
    RECT listArea{};
    GetClientRect(GetDlgItem(palette,IDC_RESULTS),&listArea);
    auto lineHeight=SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETITEMHEIGHT,0,0);
    if (lineHeight<=0 || listArea.bottom!=10*lineHeight) throw std::runtime_error("Partial command picker row");
    std::cout<<"Ten full native picker rows OK"<<std::endl;
    auto row=[&]{return SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETCURSEL,0,0);};
    SendDlgItemMessageW(palette,IDC_QUERY,WM_KEYDOWN,VK_NEXT,1);
    if (row()<2) throw std::runtime_error("Page down from query");
    SendDlgItemMessageW(palette,IDC_QUERY,WM_KEYDOWN,VK_PRIOR,1);
    if (row()!=0) throw std::runtime_error("Page up from query");
    SendDlgItemMessageW(palette,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"does_not_exist_123"));
    if (IsWindowEnabled(GetDlgItem(palette,IDOK)) || !IsWindowVisible(GetDlgItem(palette,IDC_PICK_EMPTY)))
        throw std::runtime_error("Empty picker feedback");
    capture(palette,"empty-picker.bmp");
    SendDlgItemMessageW(palette,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"shift+j 窗格"));
    if (SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETCOUNT,0,0)!=1 ||
        SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETITEMDATA,0,0)!=NextPane)
        throw std::runtime_error("Remapped multi-term shortcut");
    std::cout<<"Picker colors, paging, empty state and remapped multi-term shortcut OK"<<std::endl;
    SendDlgItemMessageW(palette,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"new_tab"));
    if (SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETCOUNT,0,0)!=1 ||
        SendDlgItemMessageW(palette,IDC_RESULTS,LB_GETITEMDATA,0,0)!=NewTab)
        throw std::runtime_error("Command palette filter");
    PostMessageW(GetDlgItem(palette,IDC_QUERY),WM_KEYDOWN,VK_RETURN,1);
    app.wait([&]{return app.caption().find(L"[3/3]")!=std::wstring::npos;},"Execute command palette selection");
    app.wait([&] {
        app.send(WM_COMMAND,CopyDirectory);
        return checkClipboard(app.window,(std::filesystem::current_path()/L"portable").c_str());
    },"New tab inherits the local working directory");
    app.send(WM_COMMAND,CloseTab);
    auto reopened=dialog(Preferences,IDC_HISTORY);
    if (optionValue(reopened,IDC_LINEHEIGHT)!=145 || optionValue(reopened,IDC_PADDING)!=11 ||
        SendDlgItemMessageW(reopened,IDC_RIGHT_CLICK,BM_GETCHECK,0,0)!=BST_CHECKED ||
        SendDlgItemMessageW(reopened,IDC_REMEMBER_LAYOUT,BM_GETCHECK,0,0)!=BST_UNCHECKED ||
        SendDlgItemMessageW(reopened,IDC_INHERIT,BM_GETCHECK,0,0)!=BST_CHECKED)
        throw std::runtime_error("Reopened layout or inherited directory setting");
    SendDlgItemMessageW(reopened,IDC_KEYMAP,BM_CLICK,0,0);
    // For controls in a different process, request the edit text explicitly.
    wchar_t history[32]{};
    SendDlgItemMessageW(reopened,IDC_HISTORY,WM_GETTEXT,32,reinterpret_cast<LPARAM>(history));
    auto letter=SendDlgItemMessageW(reopened,IDC_LETTER,CB_GETCURSEL,0,0);
    std::cout<<"Reopened history="<<_wtoi(history)<<" palette="<<letter<<std::endl;
    if (std::wstring(history)!=L"6543") throw std::runtime_error("History length not remembered");
    if (letter!=chosenLetter) throw std::runtime_error("Palette shortcut not remembered");
    SendDlgItemMessageW(reopened,IDC_KEYFILTER,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"zoom_pane"));
    if (SendDlgItemMessageW(reopened,IDC_LETTER,CB_GETCURSEL,0,0)!='B'-'A'+1)
        throw std::runtime_error("Ctrl+Alt shortcut not remembered");
    if (SendDlgItemMessageW(reopened,IDC_CURSOR_SHAPE,CB_GETCURSEL,0,0)!=2 ||
        SendDlgItemMessageW(reopened,IDC_CURSOR_BLINK,BM_GETCHECK,0,0)!=BST_CHECKED ||
        SendDlgItemMessageW(reopened,IDC_COLOR_EMOJI,BM_GETCHECK,0,0)!=BST_UNCHECKED)
        throw std::runtime_error("Cursor and color emoji settings not remembered");
    std::cout<<"Reopened cursor shape, blink and color emoji OK\n";
    PostMessageW(reopened,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(reopened);},"Persisted shortcut swap and history length");
    checkContextMenu(app,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(72,145));
    app.send(WM_COMMAND,ShowThemes);
    if (capture(app.window,"themes.bmp",3,3)!=0x111823) throw std::runtime_error("Missing theme gallery");
    auto press=[&](int vk){
        PostMessageW(app.window,WM_KEYDOWN,vk,1);
        PostMessageW(app.window,WM_KEYUP,vk,1);
    };
    press(VK_END);
    press(VK_SPACE);
    app.wait([&]{return capture(app.window,nullptr,5,200)==0xFBF1C7;},"Light theme live preview");
    capture(app.window,"light.bmp");
    press(VK_ESCAPE);
    app.wait([&]{return capture(app.window,nullptr,5,200)==0x10151F;},"Cancel restores dark theme");
    MoveWindow(app.window,10,10,425,405,TRUE);
    Sleep(200);
    capture(app.window,"compact.bmp");
    app.send(WM_COMMAND,ToggleFullscreen);
    if (!(GetWindowLongPtrW(app.window,GWL_STYLE)&WS_POPUP)) throw std::runtime_error("Fullscreen entry");
    app.send(WM_COMMAND,ToggleFullscreen);
    if (GetWindowLongPtrW(app.window,GWL_STYLE)&WS_POPUP) throw std::runtime_error("Fullscreen exit");
    app.send(WM_COMMAND,CloseTab);
    app.wait([&]{return app.caption().find(L"Workspace")!=std::wstring::npos;},"Restore first tab");
    app.send(WM_COMMAND,ShowThemes);
    press(VK_END);
    press(VK_RETURN);
    app.wait([&]{return capture(app.window,nullptr,5,200)==0xFBF1C7;},"Apply theme in a compact window");
    auto recent=dialog(RecentTabs,IDC_QUERY);
    if (capture(recent,"recent-tabs.bmp",3,3)!=0xFBF1C7 ||
        SendDlgItemMessageW(recent,IDC_RESULTS,LB_GETCOUNT,0,0)<2)
        throw std::runtime_error("Light picker and recent tabs");
    PostMessageW(recent,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(recent);},"Cancel light recent tabs picker");
    auto lightSettings=dialog(Preferences,IDC_THEME);
    if (capture(lightSettings,"settings-light.bmp",3,3)!=0xFBF1C7 ||
        SendDlgItemMessageW(lightSettings,IDC_THEME,CB_GETCURSEL,0,0)!=24)
        throw std::runtime_error("Light preferences");
    PostMessageW(lightSettings,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(lightSettings);},"Light settings on reopen");
    App restored;
    restored.launch(exe);
    restored.wait([&]{return capture(restored.window,nullptr,5,200)==0xFBF1C7;},"Theme persists in a new process");
}
static void checkSftpDialog(const wchar_t* exe) {
    App local;
    local.launch(exe);
    PostMessageW(local.window,WM_COMMAND,Sftp,0);
    HWND dlg=nullptr;
    local.wait([&]{
        dlg=GetWindow(local.window,GW_ENABLEDPOPUP);
        return dlg && dlg!=local.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_PROFILE);
    },"Native SFTP connection dialog");
    if (SendDlgItemMessageW(dlg,IDC_PROTOCOL,CB_GETCURSEL,0,0)!=1 ||
        SendDlgItemMessageW(dlg,IDC_PROFILE,CB_SETCURSEL,1,0)!=1)
        throw std::runtime_error("Unexpected protocol or profile");
    SendMessageW(dlg,WM_COMMAND,MAKEWPARAM(IDC_PROFILE,CBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(GetDlgItem(dlg,IDC_PROFILE)));
    wchar_t host[64]{};
    SendDlgItemMessageW(dlg,IDC_HOST,WM_GETTEXT,64,reinterpret_cast<LPARAM>(host));
    if (std::wstring(host)!=L"127.0.0.1") throw std::runtime_error("Profile was not populated");
    PostMessageW(dlg,WM_COMMAND,IDOK,0);
    local.wait([&]{return local.caption().find(L"[2/2]")!=std::wstring::npos;},"SFTP profile in a new tab");
    bool confirmed=false;
    auto waitText=[&](const wchar_t* marker,const char* description) {
        local.wait([&]{
            local.send(WM_COMMAND,SelectScreen);
            local.send(WM_COMMAND,Copy);
            if (!confirmed && checkClipboard(local.window,L"Press Return")) {
                confirmed=true;
                local.type(L"");
            }
            return checkClipboard(local.window,marker);
        },description);
    };
    waitText(L"psftp>","Interactive SFTP prompt");
    local.type(L"pwd");
    waitText(L"Remote directory is /","SFTP working directory");
    local.type(L"quit");
    local.wait([&]{return local.caption().find(L"[2/2]")==std::wstring::npos;},"Return to local shell");
}
static void checkRemote(App& app,const wchar_t* exe) {
    app.launch(exe,L"--ssh Loop");
    bool confirmed=false;
    auto waitText=[&](const wchar_t* marker,const char* description) {
        app.wait([&] {
            app.send(WM_COMMAND,SelectScreen);
            app.send(WM_COMMAND,Copy);
            if (!confirmed && checkClipboard(app.window,L"Press Return")) {
                confirmed=true;
                app.type(L"");
            }
            return checkClipboard(app.window,marker);
        },description);
    };
    waitText(L"REMOTE-READY","SSH shell requested a PTY");
    MoveWindow(app.window,15,15,650,390,TRUE);
    waitText(L"SIZE-UPDATED","Remote PTY resize");
    // The fixture only accepts the exact input below. Pasting a local path would change it.
    putBitmap(app.window);
    app.send(WM_COMMAND,PasteImage);
    app.type(L"test-input-中文");
    waitText(L"SSH-OK 中文回显","Interactive SSH and UTF-8 output");
    app.type(L"finish");
    if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Remote shutdown");
    DWORD code=1;
    if (!GetExitCodeProcess(app.pi.hProcess,&code) || code!=0) throw std::runtime_error("Remote exit status");
}
static void checkWorkspace(const wchar_t* exe) {
    namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/("My Cmd restore "+std::to_string(GetCurrentProcessId()));
    if (!fs::create_directory(root)) throw std::runtime_error("Cannot isolate session test");
    auto named=root/L"开发 工作区.toml";
    auto one=root/L"first",two=root/L"第二个 目录",three=root/L"third",four=root/L"fourth";
    for (auto& path:{one,two,three,four}) fs::create_directory(path);
    if (!SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str())) throw std::runtime_error("Cannot set test environment");
    auto folder=[&](App& app,const fs::path& path,const wchar_t* title) {
        app.type(L"cd /d \""+path.wstring()+L"\" && title "+title);
        app.wait([&]{return app.caption().find(title)!=std::wstring::npos;},"Change working directory");
    };
    {
        App a,b;
        a.launch(exe,L"--new");
        folder(a,one,L"FIRST");
        nameTab(a,L"项目主页");
        a.send(WM_COMMAND,PinTab);
        a.send(WM_COMMAND,NewTab);
        folder(a,two,L"SECOND");
        a.send(WM_COMMAND,Right);
        folder(a,three,L"THIRD");
        nameTab(a,L"开发分屏");
        a.send(WM_COMMAND,ZoomPane);
        auto second=filterPanes(a,L"第二个 目录",1);
        PostMessageW(second,WM_COMMAND,IDOK,0);
        a.wait([&]{return a.caption().find(L"SECOND")!=std::wstring::npos;},"Switch by Unicode directory");
        a.send(WM_COMMAND,NextPane);
        a.send(WM_COMMAND,DuplicateTab);
        if (a.caption().find(L"副本")==std::wstring::npos || a.caption().find(L"[3/3]  (2)")==std::wstring::npos ||
            a.caption().find(L"窗格已放大")==std::wstring::npos) throw std::runtime_error("Duplicate split layout");
        auto copyPath=[&](const fs::path& expected) {
            a.wait([&]{
                a.send(WM_COMMAND,CopyDirectory);
                return checkClipboard(a.window,expected.c_str());
            },"Copy live pane directory");
        };
        copyPath(three);
        a.type(L"echo ok>duplicate.txt");
        a.wait([&]{return fs::exists(three/L"duplicate.txt");},"Duplicate starts in the focused directory");
        a.send(WM_COMMAND,NextPane);
        copyPath(two);
        a.send(WM_COMMAND,TabHere);
        a.type(L"echo ok>new-here.txt");
        a.wait([&]{return fs::exists(two/L"new-here.txt");},"New local tab inherits directory");
        nameTab(a,L"临时工具");
        a.send(WM_COMMAND,CloseTab);
        auto stale=filterPanes(a,L"副本",2);
        // Close the referenced tab while the modal picker is pumping messages.
        a.send(WM_COMMAND,CloseTab);
        PostMessageW(stale,WM_COMMAND,IDOK,0);
        a.wait([&]{return !IsWindow(stale) && a.caption().find(L"THIRD")!=std::wstring::npos &&
                             a.caption().find(L"[2/2]")!=std::wstring::npos;},"Discard stale pane choice");
        auto recent=actionDialog(a,RecentTabs,IDC_QUERY);
        SendDlgItemMessageW(recent,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"第二个 临时"));
        if (SendDlgItemMessageW(recent,IDC_RESULTS,LB_GETCOUNT,0,0)!=1)
            throw std::runtime_error("Match a closed tab by name and directory");
        PostMessageW(recent,WM_COMMAND,IDOK,0);
        a.wait([&]{return a.caption().find(L"临时工具")!=std::wstring::npos &&
                          a.caption().find(L"[3/3]")!=std::wstring::npos;},"Restore older closed tab by name and path");
        copyPath(two);
        auto expired=actionDialog(a,RecentTabs,IDC_QUERY);
        if (SendDlgItemMessageW(expired,IDC_RESULTS,LB_GETCOUNT,0,0)!=1)
            throw std::runtime_error("Only consumed the chosen history entry");
        a.send(WM_COMMAND,ReopenTab);
        PostMessageW(expired,WM_COMMAND,IDOK,0);
        a.wait([&]{return !IsWindow(expired) && a.caption().find(L"[4/4]")!=std::wstring::npos &&
                          a.caption().find(L"副本")!=std::wstring::npos;},"Ignore previously restored history choice");
        a.send(WM_COMMAND,CloseTab);
        a.send(WM_COMMAND,CloseTab);
        std::cout<<"Duplicate layout, copied paths, original shell state and stale picker selection OK\n";
        b.launch(exe,L"--here \""+four.wstring()+L"\"");
        b.type(L"title OTHER");
        b.wait([&]{return b.caption().find(L"OTHER")!=std::wstring::npos;},"Separate My Cmd window");
        a.send(WM_COMMAND,SaveAll);
        auto captureWorkspace=[&](bool success) {
            std::wstring command=L"\""+std::wstring(exe)+L"\" --export-workspace \""+named.wstring()+L"\"";
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            if (!CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))
                throw std::runtime_error("Launch workspace exporter");
            CloseHandle(pi.hThread);
            DWORD code=2;
            bool done=WaitForSingleObject(pi.hProcess,8000)==WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess,&code);
            CloseHandle(pi.hProcess);
            if (!done || code!=(success?0u:1u)) throw std::runtime_error("Workspace export or overwrite guard");
        };
        captureWorkspace(true);
        captureWorkspace(false);
        if (!fs::is_regular_file(named)) throw std::runtime_error("Missing named workspace");
        a.send(WM_QUERYENDSESSION,0);
        b.send(WM_CLOSE,0);
        if (WaitForSingleObject(b.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("Window close");
        // Simulate loss of the first process after the shutdown notification.
        TerminateProcess(a.pi.hProcess,0);
        WaitForSingleObject(a.pi.hProcess,5000);
        a.window=b.window=nullptr;
    }
    auto sessions=root/L"MyCmd"/L"Sessions";
    int files=0;
    for (auto& f:fs::directory_iterator(sessions)) if (f.path().extension()==L".toml") {
        ++files;
        auto marker=f.path();
        marker.replace_extension(L".lock");
        std::ofstream(marker)<<"stale after power loss";
        std::ifstream in(f.path());
        std::string text(std::istreambuf_iterator<char>(in),{});
        if (text.find("title OTHER")!=text.npos || text.find("cd /d")!=text.npos)
            throw std::runtime_error("Session contains raw shell commands");
    }
    if (files!=2) throw std::runtime_error("Expected two window snapshots");
    App restored;
    restored.launch(exe,L"");
    std::vector<HWND> windows;
    auto twoWindows=[&]{
        windows.clear();
        EnumWindows([](HWND h,LPARAM data)->BOOL {
            wchar_t name[64]{};
            if (IsWindowVisible(h) && GetClassNameW(h,name,64) && std::wstring_view(name)==L"MyCmdWindow")
                reinterpret_cast<std::vector<HWND>*>(data)->push_back(h);
            return TRUE;
        },reinterpret_cast<LPARAM>(&windows));
        return windows.size()==2;
    };
    restored.wait(twoWindows,"Both processes restored on first normal launch");
    auto check=[&](App& a,const fs::path& expected) {
        a.type(L"echo ok>restored.txt");
        a.wait([&]{return fs::exists(expected/L"restored.txt");},"Restored shell writes in its own working directory");
    };
    bool foundSplit=false;
    for (auto h:windows) {
        App view;
        view.window=h;
        // Use this non-owning window only for the duration of each operation.
        if (view.caption().find(L"[2/2]")!=std::wstring::npos && view.caption().find(L"(2)")!=std::wstring::npos) {
            foundSplit=true;
            if (view.caption().find(L"开发分屏")==std::wstring::npos ||
                view.caption().find(L"窗格已放大")==std::wstring::npos) throw std::runtime_error("Restored tab metadata");
            check(view,three);
            view.send(WM_COMMAND,NextPane);
            check(view,two);
            view.send(WM_COMMAND,CloseTab);
            if (view.caption().find(L"项目主页")==std::wstring::npos) throw std::runtime_error("Restored first name");
            check(view,one);
            view.send(WM_COMMAND,ReopenTab);
            view.wait([&]{return view.caption().find(L"[2/2]")!=std::wstring::npos &&
                                  view.caption().find(L"(2)")!=std::wstring::npos &&
                                  view.caption().find(L"开发分屏")!=std::wstring::npos &&
                                  view.caption().find(L"窗格已放大")!=std::wstring::npos;},"Undo named and zoomed split tab");
            fs::remove(two/L"restored.txt");
            check(view,two);
            view.send(WM_COMMAND,CloseTab);
        } else check(view,four);
    }
    if (!foundSplit) throw std::runtime_error("Missing tab or split layout");
    for (auto h:windows) SendMessageW(h,WM_COMMAND,CloseTab,0);
    restored.window=nullptr;
    if (WaitForSingleObject(restored.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("Restore shutdown");
    for (int i=0;i<100 && !fs::is_empty(sessions);++i) Sleep(50);
    if (!fs::is_empty(sessions)) throw std::runtime_error("Explicitly closed tabs should not reopen");
    auto openSet=[&](const wchar_t* program,const std::wstring& args) {
        for (auto& dir:{one,two,three,four}) fs::remove(dir/L"restored.txt");
        App resumed;
        resumed.launch(program,args);
        resumed.wait(twoWindows,"Named workspace launches both windows");
        int split=0;
        for (auto h:windows) {
            App view;
            view.window=h;
            if (view.caption().find(L"[2/2]")!=std::wstring::npos) {
                ++split;
                if (view.caption().find(L"开发分屏")==std::wstring::npos ||
                    view.caption().find(L"窗格已放大")==std::wstring::npos) throw std::runtime_error("Named workspace lost tab state");
                check(view,three);
                view.send(WM_COMMAND,NextPane);
                check(view,two);
                view.send(WM_COMMAND,CloseTab);
                view.send(WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(52,21));
                view.send(WM_MBUTTONUP,0,MAKELPARAM(52,21));
                if (view.caption().find(L"项目主页")==std::wstring::npos) throw std::runtime_error("Workspace pin not restored");
                check(view,one);
            } else check(view,four);
            view.send(WM_COMMAND,CloseTab);
        }
        resumed.window=nullptr;
        if (split!=1 || WaitForSingleObject(resumed.pi.hProcess,5000)!=WAIT_OBJECT_0)
            throw std::runtime_error("Named workspace state");
        for (int i=0;i<100 && !fs::is_empty(sessions);++i) Sleep(50);
        if (!fs::is_empty(sessions)) throw std::runtime_error("Named workspace cleanup");
    };
    openSet(exe,L"--workspace \""+named.wstring()+L"\"");
    auto configured=root/L"configured.exe";
    fs::copy_file(exe,configured);
    std::ofstream(root/L"settings.toml",std::ios::binary)<<"default_workspace = '开发 工作区.toml'\n";
    openSet(configured.c_str(),L"");
    {
        auto dir=root/L"MyCmd"/L"Workspaces";
        fs::create_directories(dir);
        fs::copy_file(named,dir/L"日常 构建.toml");
        fs::copy_file(named,dir/L"代码审阅.toml");
        std::ofstream(dir/L"other.txt")<<"ignored";
        App original;
        original.launch(configured.c_str(),L"--new");
        original.type(L"title OriginalWindow");
        original.wait([&]{return original.caption().find(L"OriginalWindow")!=std::wstring::npos;},"Original project ready");
        auto dlg=actionDialog(original,WorkspaceList,IDC_QUERY);
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=4)
            throw std::runtime_error("Workspace folder, default and browse action");
        capture(dlg,"workspace-list.bmp");
        SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"构建 日常"));
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=1)
            throw std::runtime_error("Workspace name filter");
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        original.wait([&]{twoWindows(); return windows.size()==3;},"Workspace picker opens independent windows");
        if (original.caption().find(L"OriginalWindow")==std::wstring::npos) throw std::runtime_error("Changed original terminal");
        int split=0;
        for (auto h:windows) {
            App view;
            view.window=h;
            if (view.caption().find(L"开发分屏")!=std::wstring::npos) {
                ++split;
                view.send(WM_COMMAND,CloseTab);
            }
            view.send(WM_COMMAND,CloseTab);
        }
        original.window=nullptr;
        if (split!=1 || WaitForSingleObject(original.pi.hProcess,5000)!=WAIT_OBJECT_0)
            throw std::runtime_error("Workspace picker layout");
        for (int i=0;i<100 && !fs::is_empty(sessions);++i) Sleep(50);
        if (!fs::is_empty(sessions)) throw std::runtime_error("Workspace picker session cleanup");
        std::cout<<"Workspace picker, default, filtering and original terminal retention OK\n";
    }
    std::cout<<"Two-window export, existing-file protection, explicit and default workspace OK\n";
    {
        auto missing=root/L"removed";
        fs::create_directory(missing);
        App a;
        a.launch(exe,L"--here \""+missing.wstring()+L"\"");
        a.send(WM_CLOSE,0);
        a.window=nullptr;
        if (WaitForSingleObject(a.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("Window close before folder removal");
        for (int i=0;i<100 && fs::exists(missing);++i) {
            std::error_code ec;
            fs::remove(missing,ec);
            if (ec) Sleep(50);
        }
        if (fs::exists(missing)) throw std::runtime_error("Could not remove fixture");
        App fallback;
        fallback.launch(exe,L"");
        fallback.type(L"title FALLBACK_OK");
        fallback.wait([&]{return fallback.caption().find(L"FALLBACK_OK")!=std::wstring::npos;},"Missing folder falls back to working shell");
        fallback.send(WM_COMMAND,SaveAll);
        fs::create_directory(missing);
        fallback.send(WM_COMMAND,RetryDirectory);
        fallback.wait([&]{return fallback.caption().find(L"[2/2]")!=std::wstring::npos;},"Retry offline directory");
        check(fallback,missing);
        fallback.send(WM_COMMAND,CloseTab);
        fallback.send(WM_COMMAND,CloseTab);
        fallback.window=nullptr;
        WaitForSingleObject(fallback.pi.hProcess,5000);
    }
    {
        // The GUI can be visible while PowerShell is still loading its line
        // editor. Send input only after the shell has painted its own prompt.
        auto prompt=[](App& shell) {
            shell.wait([&]{
                shell.send(WM_COMMAND,SelectScreen);
                shell.send(WM_COMMAND,Copy);
                return checkClipboard(shell.window,L"PS ") && checkClipboard(shell.window,L">");
            },"PowerShell prompt ready",false,30000);
        };
        App ps;
        ps.launch(exe,L"powershell.exe -NoLogo -NoProfile");
        prompt(ps);
        ps.type(L"Set-Location -LiteralPath '"+two.wstring()+L"'; $host.UI.RawUI.WindowTitle='PS_READY'");
        ps.wait([&]{return ps.caption().find(L"PS_READY")!=std::wstring::npos;},"PowerShell location changed");
        ps.wait([&]{
            ps.send(WM_COMMAND,SaveAll);
            for (auto& f:fs::directory_iterator(sessions)) if (f.path().extension()==L".toml") {
                std::ifstream in(f.path());
                std::string text(std::istreambuf_iterator<char>(in),{});
                if (text.find("第二个 目录")!=text.npos) return true;
            }
            return false;
        },"PowerShell provider path captured");
        ps.send(WM_CLOSE,0);
        ps.window=nullptr;
        if (WaitForSingleObject(ps.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("PowerShell close");
        App resumed;
        resumed.launch(exe,L"");
        prompt(resumed);
        resumed.type(L"Set-Content -Path ps-restored.txt -Value 'ok'");
        resumed.wait([&]{return fs::exists(two/L"ps-restored.txt");},"PowerShell restored in correct directory");
        resumed.send(WM_COMMAND,CloseTab);
        resumed.window=nullptr;
        WaitForSingleObject(resumed.pi.hProcess,5000);
    }
    {
        fs::remove(one/L"restored.txt");
        auto copy=root/L"manual.exe";
        fs::copy_file(exe,copy);
        std::ofstream(root/L"settings.toml")<<"restore_sessions = false\n";
        App manual;
        manual.launch(copy.c_str(),L"--here \""+one.wstring()+L"\"");
        manual.send(WM_COMMAND,SaveAll);
        folder(manual,two,L"MANUAL_ONLY");
        manual.send(WM_TIMER,4);
        manual.send(WM_CLOSE,0);
        manual.window=nullptr;
        if (WaitForSingleObject(manual.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("Manual save close");
        App verify;
        verify.launch(exe,L"--restore");
        check(verify,one);
        verify.send(WM_CLOSE,0);
        verify.window=nullptr;
        if (WaitForSingleObject(verify.pi.hProcess,5000)!=WAIT_OBJECT_0) throw std::runtime_error("Close before recovery");
        for (auto& f:fs::directory_iterator(sessions)) if (f.path().extension()==L".toml")
            std::ofstream(f.path(),std::ios::trunc)<<"[truncated";
        fs::remove(one/L"restored.txt");
        App recovered;
        recovered.launch(exe,L"");
        check(recovered,one);
        recovered.send(WM_COMMAND,CloseTab);
        recovered.window=nullptr;
        WaitForSingleObject(recovered.pi.hProcess,5000);
        std::cout<<"Manual save stays manual and corrupted primary recovers from backup OK\n";
    }
    std::error_code ec;
    fs::remove_all(root,ec);
    std::cout<<"Workspace restore, active split and closed-tab cleanup OK\n";
}

static void checkViewer(const wchar_t* exe) {
    namespace fs=std::filesystem;
    auto userRoot=fs::absolute(L"build")/("viewer-profile-"+std::to_string(GetCurrentProcessId()));
    fs::create_directories(userRoot);
    if (!SetEnvironmentVariableW(L"LOCALAPPDATA",userRoot.c_str())) throw std::runtime_error("Viewer profile");
    auto dir=fs::absolute(L"build/Workspace");
    fs::create_directories(dir/L"docs"/L"参考资料");
    fs::create_directories(dir/L"docs"/L"示例");
    fs::create_directories(dir/L"src");
    fs::create_directories(dir/L"tests");
    std::ofstream(dir/L"docs"/L"说明 页面.txt",std::ios::binary)<<"Nested file with spaces";
    std::error_code ec;
    fs::remove(dir/L"browse-here.txt",ec);
    fs::copy_file("docs/themes.png",dir/L"themes.png",fs::copy_options::overwrite_existing);
    fs::copy_file("settings.toml",dir/L"settings.toml",fs::copy_options::overwrite_existing);
    fs::copy_file("tests/guide.md",dir/L"README.md",fs::copy_options::overwrite_existing);
    std::ofstream(dir/L"Notes.txt",std::ios::binary)<<"My Cmd  /  常用操作\r\n\r\n"
        "Ctrl + Shift + B    浏览当前工作目录\r\nCtrl + O            打开文件\r\n"
        "Ctrl + Enter        在当前目录打开终端\r\n\r\n"
        "查看 Markdown 时，按 F4 可在渲染结果和源文件之间切换。\r\n"
        "图片预览支持滚轮缩放、按住鼠标左键拖动和双击复位。\r\n";
    {
        std::ofstream log(dir/L"trace.log",std::ios::binary);
        for (int i=0;i<60000;++i) log<<"event "<<i<<"    中文  path=src/preview.cpp\r\n";
    }
    fs::copy_file("src/preview.cpp",dir/L"viewer.cpp",fs::copy_options::overwrite_existing);
    auto now=fs::file_time_type::clock::now();
    fs::last_write_time(dir/L"themes.png",now-std::chrono::hours(35));
    fs::last_write_time(dir/L"viewer.cpp",now-std::chrono::minutes(32));
    fs::last_write_time(dir/L"README.md",now-std::chrono::minutes(17));
    App app;
    app.launch(exe,L"--view \""+(dir/L"README.md").wstring()+L"\"");
    MoveWindow(app.window,5,5,1020,750,TRUE);
    auto press=[&](int vk) {
        PostMessageW(app.window,WM_KEYDOWN,vk,1);
        PostMessageW(app.window,WM_KEYUP,vk,1);
        Sleep(160);
    };
    auto ready=[&](const wchar_t* name) {
        app.wait([&]{return app.caption().find(name)!=std::wstring::npos;},"Asynchronous preview ready");
    };
    auto find=[&](bool files,const wchar_t* query,int expected,bool checkCase=false) {
        if (files) {
            RECT rc{};
            GetClientRect(app.window,&rc);
            float scale=GetDpiForWindow(app.window)/96.f;
            float width=float(rc.right);
            float side=width<660*scale?std::min(166*scale,width*0.34f):std::clamp(width*0.24f,214*scale,300*scale);
            auto point=MAKELPARAM(int(side-22*scale),int(71*scale));
            PostMessageW(app.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
            PostMessageW(app.window,WM_LBUTTONUP,0,point);
        } else PostMessageW(app.window,WM_COMMAND,SearchBuffer,0);
        HWND dlg=nullptr;
        app.wait([&]{
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_QUERY);
        },"Native preview search");
        SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(query));
        auto count=[&]{return SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0);};
        if (count()!=expected) throw std::runtime_error("Unexpected preview matches");
        if (checkCase) {
            SendDlgItemMessageW(dlg,IDC_FIND_CASE,BM_CLICK,0,0);
            if (count()!=0 || IsWindowEnabled(GetDlgItem(dlg,IDOK))) throw std::runtime_error("Case filter");
            SendDlgItemMessageW(dlg,IDC_FIND_CASE,BM_CLICK,0,0);
            if (count()!=expected) throw std::runtime_error("Case filter reset");
            capture(dlg,"find-text.bmp");
        }
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        app.wait([&]{return !IsWindow(dlg);},"Confirm preview search");
    };
    auto location=[&](const wchar_t* target,bool screenshot=false) {
        int dpi=GetDpiForWindow(app.window);
        auto point=MAKELPARAM(MulDiv(211,dpi,96),MulDiv(25,dpi,96));
        PostMessageW(app.window,WM_LBUTTONDOWN,MK_LBUTTON,point);
        PostMessageW(app.window,WM_LBUTTONUP,0,point);
        HWND dlg=nullptr;
        app.wait([&] {
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_QUERY);
        },"Open address picker");
        if (screenshot) capture(dlg,"address.bmp");
        SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(target));
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        app.wait([&]{return !IsWindow(dlg);},"Confirm address");
    };
    auto travel=[&](WORD button) {app.send(WM_XBUTTONDOWN,MAKEWPARAM(0,button));};
    ready(L"README.md");
    capture(app.window,"markdown.bmp");
    RECT client{};
    GetClientRect(app.window,&client);
    auto dpi=int(GetDpiForWindow(app.window));
    auto px=[&](int n){return MulDiv(n,dpi,96);};
    auto point=[&](int x,int y){return MAKELPARAM(x,px(y));};
    auto click=[&](int x,int y) {
        PostMessageW(app.window,WM_LBUTTONDOWN,MK_LBUTTON,point(x,y));
        PostMessageW(app.window,WM_LBUTTONUP,0,point(x,y));
    };
    auto picker=[&](const char* what) {
        HWND dlg=nullptr;
        app.wait([&]{
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_QUERY);
        },what);
        return dlg;
    };
    auto confirm=[&](HWND dlg,const wchar_t* query) {
        SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(query));
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=1)
            throw std::runtime_error("Expected one filtered navigation target");
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        app.wait([&]{return !IsWindow(dlg);},"Confirm navigation picker");
    };
    LRESULT activeOrder=0;
    auto sortBy=[&](const wchar_t* query,LRESULT target,bool screenshot=false) {
        click(px(65),71);
        auto dlg=picker("Open file sort picker");
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=6) throw std::runtime_error("Missing sort order");
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCURSEL,0,0)!=activeOrder)
            throw std::runtime_error("Sort picker must focus the active order");
        if (screenshot) capture(dlg,"file-order.bmp");
        confirm(dlg,query);
        activeOrder=target;
    };
    int side=int(std::clamp(client.right*0.24f,214.f*dpi/96,300.f*dpi/96)+0.5f);
    auto filterBy=[&](const wchar_t* term,bool sample=false) {
        click(side-px(85),71);
        auto dlg=picker("Open file type filter");
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=6)
            throw std::runtime_error("Missing file filter");
        if (sample) capture(dlg,"file-filter.bmp");
        confirm(dlg,term);
    };
    filterBy(L"images",true);
    ready(L"图片");
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"# My Cmd")) throw std::runtime_error("Filtered preview lost");
    capture(app.window,"filtered-view.bmp");
    filterBy(L"all");
    ready(L"README.md");
    press(VK_F6);
    ready(L"目录树");
    press(VK_DOWN);
    press(VK_RIGHT);
    press(VK_RIGHT);
    capture(app.window,"folder-tree.bmp");
    press(VK_LEFT);
    press(VK_ESCAPE);
    ready(L"README.md");
    if (app.caption().find(L"目录树")!=std::wstring::npos) throw std::runtime_error("Tree toggle");
    std::cout<<"Directory tree, file filters and retained Markdown preview OK\n";
    int originalColor=capture(app.window,nullptr,3,px(97));
    int dragX=side+px(96);
    auto sidePixel=[&] { return capture(app.window,nullptr,side+px(50),px(97)); };
    if (sidePixel()==originalColor) throw std::runtime_error("Initial sidebar boundary");
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,point(side,210));
    app.send(WM_MOUSEMOVE,MK_LBUTTON,point(dragX,210));
    app.send(WM_LBUTTONUP,0,point(dragX,210));
    if (sidePixel()!=originalColor) throw std::runtime_error("Drag file sidebar");
    capture(app.window,"wide-sidebar.bmp");
    app.send(WM_LBUTTONDBLCLK,MK_LBUTTON,point(dragX,210));
    app.send(WM_LBUTTONUP,0,point(dragX,210));
    if (sidePixel()==originalColor) throw std::runtime_error("Double click restores sidebar width");
    press(VK_F9);
    if (capture(app.window,"reading.bmp",3,px(97))==originalColor) throw std::runtime_error("Hide sidebar");
    click(px(21),25);
    app.wait([&]{return capture(app.window,nullptr,3,px(97))==originalColor;},"Show sidebar by toolbar");
    MoveWindow(app.window,10,10,418,475,TRUE);
    capture(app.window,"compact-viewer.bmp");
    MoveWindow(app.window,5,5,1020,750,TRUE);
    capture(app.window,nullptr);
    click(client.right-px(374),25);
    auto favorites=userRoot/L"MyCmd"/L"Favorites.toml";
    app.wait([&]{return fs::is_regular_file(favorites);},"Bookmark saved from address bar");
    {
        App other;
        other.launch(exe,L"--new");
        auto dlg=actionDialog(other,FavoriteFolders,IDC_QUERY);
        capture(dlg,"favorites.bmp");
        confirm(dlg,L"build workspace");
        other.wait([&]{return other.caption().find(L"README.md")!=std::wstring::npos;},
                   "Open favorite from another process");
    }
    {
        App same;
        same.launch(exe,L"--here \""+dir.wstring()+L"\"");
        auto dlg=actionDialog(same,FavoriteFolders,IDC_QUERY);
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCOUNT,0,0)!=2)
            throw std::runtime_error("Favorite duplicated for the current terminal folder");
        PostMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        same.wait([&]{return !IsWindow(dlg);},"Current directory bookmark deduplicated");
    }
    sortBy(L"modified newest",2,true);
    ready(L"README.md");
    capture(app.window,"by-date.bmp");
    checkContextMenu(app,WM_RBUTTONDOWN,MK_RBUTTON,point(px(430),182));
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,point(side,210));
    app.send(WM_MOUSEMOVE,MK_LBUTTON,point(dragX,210));
    app.send(WM_LBUTTONUP,0,point(dragX,210));
    press(VK_F9);
    auto launchViewer=[&](App& other,const wchar_t* executable) {
        other.launch(executable,L"--view \""+(dir/L"README.md").wstring()+L"\"");
        MoveWindow(other.window,5,5,1020,750,TRUE);
        other.wait([&]{return other.caption().find(L"README.md")!=std::wstring::npos;},"Second viewer ready");
    };
    auto verifyDefault=[&](App& other) {
        if (capture(other.window,nullptr,3,px(97))!=originalColor ||
            capture(other.window,nullptr,side+px(50),px(97))==originalColor)
            throw std::runtime_error("Expected automatic width and visible file list");
    };
    {
        auto isolated=userRoot/L"no-remember";
        fs::create_directories(isolated);
        auto copy=isolated/L"viewer.exe";
        fs::copy_file(exe,copy,fs::copy_options::overwrite_existing);
        std::ofstream(isolated/L"settings.toml")<<"remember_browser_layout = false\n";
        App local;
        launchViewer(local,copy.c_str());
        verifyDefault(local);
        local.send(WM_COMMAND,ResetBrowserLayout);
    }
    {
        App restored;
        launchViewer(restored,exe);
        auto h=restored.window;
        if (capture(h,nullptr,3,px(97))==originalColor) throw std::runtime_error("Hidden sidebar was not restored");
        restored.send(WM_LBUTTONDOWN,MK_LBUTTON,point(px(21),25));
        restored.send(WM_LBUTTONUP,0,point(px(21),25));
        if (capture(h,"restored-sidebar.bmp",side+px(50),px(97))!=originalColor)
            throw std::runtime_error("Saved sidebar width not restored");
        PostMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,point(px(65),71));
        PostMessageW(h,WM_LBUTTONUP,0,point(px(65),71));
        HWND dlg=nullptr;
        restored.wait([&] {
            dlg=GetWindow(h,GW_ENABLEDPOPUP);
            return dlg && dlg!=h && GetDlgItem(dlg,IDC_RESULTS);
        },"Restored file order picker");
        if (SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETCURSEL,0,0)!=2)
            throw std::runtime_error("File order lost across processes");
        PostMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        restored.wait([&]{return !IsWindow(dlg);},"Keep restored order");
        restored.send(WM_COMMAND,ResetBrowserLayout);
        verifyDefault(restored);
    }
    {
        App reset;
        launchViewer(reset,exe);
        verifyDefault(reset);
    }
    app.send(WM_COMMAND,ResetBrowserLayout);
    activeOrder=0;
    capture(app.window,nullptr);
    std::cout<<"Restored file order, hidden sidebar, width, disabled persistence and reset OK\n";
    sortBy(L"modified oldest",3);
    sortBy(L"name asc",0);
    std::cout<<"Resizable and collapsible file sidebar, sort picker and shared favorites OK\n";
    press(VK_END);
    capture(app.window,"embedded.bmp");
    press(VK_HOME);
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"# My Cmd")) throw std::runtime_error("Markdown source clipboard");
    find(false,L"ctrl + alt",2,true);
    ready(L"匹配 1/2");
    press(VK_F3);
    ready(L"匹配 2/2");
    capture(app.window,"found-table.bmp");
    press(VK_F3);
    ready(L"匹配 1/2");
    press(VK_ESCAPE);
    if (app.caption().find(L"匹配")!=std::wstring::npos) throw std::runtime_error("Clear search without closing preview");
    press(VK_F4);
    ready(L"源码");
    capture(app.window,"source.bmp");
    sortBy(L"name desc",1);
    ready(L"源码");
    sortBy(L"name asc",0);
    ready(L"源码");
    location(dir.c_str(),true);
    ready(L"源码");
    location(L"docs/说明 页面.txt");
    ready(L"说明 页面.txt");
    capture(app.window,"nested.bmp");
    travel(XBUTTON1);
    ready(L"源码");
    travel(XBUTTON2);
    ready(L"说明 页面.txt");
    location(L"不可访问/absent.txt");
    ready(L"说明 页面.txt");
    travel(XBUTTON1);
    ready(L"源码");
    find(true,L"NoTeS.TXT",1);
    ready(L"Notes.txt");
    capture(app.window,"text.bmp");
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"常用操作")) throw std::runtime_error("UTF-8 TXT preview");
    for (int i=0;i<3;++i) {
        PostMessageW(app.window,WM_KEYDOWN,VK_DOWN,1);
        PostMessageW(app.window,WM_KEYUP,VK_DOWN,1);
    }
    ready(L"themes.png");
    capture(app.window,"image.bmp");
    app.send(WM_COMMAND,Copy);
    if (!copiedPicture(app.window,false)) throw std::runtime_error("Image file preview to clipboard");
    press(VK_ADD);
    press('1');
    ready(L"100%");
    capture(app.window,"actual-size.bmp");
    sortBy(L"size largest",4);
    ready(L"100%");
    capture(app.window,"by-size.bmp");
    press(VK_UP);
    ready(L"trace.log [1/");
    press(VK_DOWN);
    ready(L"themes.png");
    sortBy(L"name asc",0);
    press('1');
    ready(L"100%");
    press('0');
    if (app.caption().find(L"100%")!=std::wstring::npos) throw std::runtime_error("Reset image zoom");
    press(VK_DOWN);
    ready(L"trace.log [1/");
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"event 0 ")) throw std::runtime_error("First log page");
    find(false,L"event 400 ",1);
    ready(L"匹配 1/1");
    Sleep(350);
    capture(app.window,"found-log.bmp");
    press(VK_F8);
    ready(L"trace.log [2/");
    if (app.caption().find(L"匹配")!=std::wstring::npos) throw std::runtime_error("Stale page match");
    sortBy(L"size smallest",5);
    ready(L"trace.log [2/");
    sortBy(L"name asc",0);
    ready(L"trace.log [2/");
    press(VK_F5);
    ready(L"trace.log [2/");
    location(L"docs/说明 页面.txt");
    ready(L"说明 页面.txt");
    travel(XBUTTON1);
    ready(L"trace.log [2/");
    std::cout<<"Back/forward, missing paths, Markdown source and refreshed log page OK\n";
    std::cout<<"File picker, case filter, Markdown table, F3, image zoom and page search OK\n";
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"path=src/preview.cpp") || checkClipboard(app.window,L"event 0 "))
        throw std::runtime_error("Next log page");
    press(VK_F7);
    ready(L"trace.log [1/");
    press(VK_DOWN);
    ready(L"viewer.cpp");
    capture(app.window,"syntax.bmp");
    click(client.right-px(81),71);
    auto lines=picker("Open line picker");
    SendDlgItemMessageW(lines,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"999999"));
    if (IsWindowEnabled(GetDlgItem(lines,IDOK))) throw std::runtime_error("Out of range line");
    confirm(lines,L"18");
    ready(L"第 18 行");
    press(VK_ESCAPE);
    ready(L"viewer.cpp");
    std::cout<<"Line picker rejects invalid input and jumps to a source line OK\n";
    app.send(WM_COMMAND,Copy);
    if (!checkClipboard(app.window,L"#include")) throw std::runtime_error("Source clipboard");
    press(VK_UP);
    press(VK_UP);
    ready(L"themes.png");
    app.send(WM_COMMAND,Copy);
    if (!copiedPicture(app.window,false)) throw std::runtime_error("Cached image clipboard");
    std::cout<<"Rapid selection, paged Unicode log and cached bitmap OK\n";
    click(client.right-px(306),25);
    confirm(picker("Choose favorite manager"),L"移除收藏");
    confirm(picker("Choose saved entry to remove"),L"build workspace");
    app.wait([&] {
        std::ifstream in(favorites);
        std::string text(std::istreambuf_iterator<char>(in),{});
        return !text.empty() && text.find("Workspace")==text.npos && fs::is_regular_file(dir/L"README.md");
    },"Removing a favorite preserves the actual directory");
    std::cout<<"Six file orders preserve Markdown source, image zoom and log page OK\n";
    app.send(WM_COMMAND,BrowseHere);
    app.wait([&]{return app.caption().find(L"[2/2]")!=std::wstring::npos;},"Folder to new tab");
    app.type(L"echo here>browse-here.txt");
    app.wait([&]{return fs::exists(dir/L"browse-here.txt");},"Preview folder became actual shell directory");
    app.send(WM_COMMAND,CloseTab);
    app.type(L"cls");
    app.type(L"imgcat \"docs\\themes.png\"");
    app.type(L"title THUMB_OK");
    app.wait([&]{
        if (app.caption().find(L"THUMB_OK")==std::wstring::npos) return false;
        app.send(WM_COMMAND,SelectScreen);
        app.send(WM_COMMAND,Copy);
        return checkClipboard(app.window,L"▀▀▀");
    },"CMD imgcat real ConPTY true-color output");
    app.send(WM_CHAR,' ');
    Sleep(120);
    capture(app.window,"inline.bmp");
    std::cout<<"Markdown, source view, TXT and WIC bitmap preview OK\n";
}

static unsigned threadsOf(DWORD pid) {
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if (snapshot==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot count threads");
    THREADENTRY32 entry{sizeof(entry)};
    unsigned count=0;
    if (Thread32First(snapshot,&entry)) do {
        if (entry.th32OwnerProcessID==pid) ++count;
    } while (Thread32Next(snapshot,&entry));
    CloseHandle(snapshot);
    if (!count) throw std::runtime_error("Process thread count unavailable");
    return count;
}
struct Usage {
    DWORD threads,handles,gdi;
    explicit Usage(const App& app):threads(threadsOf(app.pi.dwProcessId)) {
        gdi=GetGuiResources(app.pi.hProcess,GR_GDIOBJECTS);
        if (!gdi || !GetProcessHandleCount(app.pi.hProcess,&handles))
            throw std::runtime_error("GUI process resources unavailable");
    }
    bool settled(const Usage& base,unsigned native) const {
        // Allow lazy system caches and Windows thread-pool workers to remain.
        return threads<=base.threads+6 && handles<=base.handles+native+24 && gdi<=base.gdi+8;
    }
};
unsigned measureSessionHandles(bool compareNative);
static void soak(const wchar_t* exe,unsigned seconds,bool compareNative) {
    auto perConsole=measureSessionHandles(compareNative);
    std::array<App,2> windows;
    for (auto& app:windows) {
        app.launch(exe,L"--new");
        app.type(L"set MYCMD_SURVIVOR=ALIVE");
        app.type(L"title BASE_READY");
        // An elevated ConPTY can prepend a localized administrator label.
        app.wait([&]{return app.caption().find(L"BASE_READY ")!=std::wstring::npos;},"Persistent shell ready");
    }
    auto cycle=[&](unsigned n) {
        auto id=std::to_wstring(n);
        for (auto& app:windows) {
            app.send(WM_COMMAND,NewTab);
            app.send(WM_COMMAND,n%2?Right:Below);
            if (!app.caption().ends_with(L"[2/2]  (2)")) throw std::runtime_error("Missing tab or split");
            app.type(L"for /L %i in (1,1,250) do @echo row-"+id+L"-%i");
            app.type(L"title LOADED_"+id);
        }
        for (auto& app:windows) {
            app.wait([&]{
                if (app.caption().find(L"LOADED_"+id+L" ")==std::wstring::npos) return false;
                app.send(WM_COMMAND,SelectScreen);
                app.send(WM_COMMAND,Copy);
                return checkClipboard(app.window,(L"row-"+id+L"-250").c_str());
            },"Split output did not reach the terminal",true);
            if (n%2) {
                app.type(L"exit 0");
                app.wait([&]{return app.caption().ends_with(L"[2/2]");},"Pane process failed to exit",true);
            } else app.send(WM_COMMAND,ClosePane);
            app.send(WM_COMMAND,CloseTab);
            app.type(L"title %MYCMD_SURVIVOR%_"+id);
            app.wait([&]{return app.caption().find(L"ALIVE_"+id+L" ")!=std::wstring::npos;},"Original shell state lost",true);
        }
    };
    cycle(0);
    Sleep(500);
    const std::array<Usage,2> base={Usage(windows[0]),Usage(windows[1])};
    auto start=GetTickCount64();
    unsigned n=0;
    do {
        cycle(++n);
        if (n%20==0) std::cout<<"Soak progress: cycles="<<n<<std::endl;
    } while (GetTickCount64()-start<seconds*1000ULL);
    // Each window creates exactly one tab and one split per cycle.
    auto native=2*n*perConsole;
    Sleep(500);
    for (size_t i=0;i<windows.size();++i) {
        auto& app=windows[i];
        Usage now(app);
        for (int j=0;j<80 && !now.settled(base[i],native);++j) {
            Sleep(100);
            now=Usage(app);
        }
        std::cout<<"Soak window "<<i+1<<": cycles="<<n<<" elapsed_ms="<<GetTickCount64()-start
                 <<" threads="<<base[i].threads<<"->"<<now.threads
                 <<" handles="<<base[i].handles<<"->"<<now.handles
                 <<" native_delta="<<native<<" extra="<<int(now.handles)-int(base[i].handles)-int(native)
                 <<" gdi="<<base[i].gdi<<"->"<<now.gdi<<std::endl;
        if (!now.settled(base[i],native)) throw std::runtime_error("GUI process resources did not settle");
        app.type(L"exit 0");
        DWORD code=1;
        if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0 ||
            !GetExitCodeProcess(app.pi.hProcess,&code) || code) throw std::runtime_error("Soak shutdown");
        app.window=nullptr;
    }
}
static void stress(const wchar_t* exe) {
    App app;
    app.launch(exe,L"--new");
    Sleep(250);
    auto base=threadsOf(app.pi.dwProcessId);
    auto start=GetTickCount64();
    for (int i=0;i<12;++i) app.send(WM_COMMAND,NewTab);
    app.type(L"for /L %i in (1,1,2500) do @echo live-output-%i");
    app.type(L"title BULK_DONE");
    app.wait([&]{return app.caption().find(L"BULK_DONE")!=std::wstring::npos;},"13 tabs with live output");
    auto peak=threadsOf(app.pi.dwProcessId);
    if (!base || peak<base+16) throw std::runtime_error("Expected active session workers");
    auto elapsed=GetTickCount64()-start;
    app.wait([&]{
        app.send(WM_COMMAND,CopyHistory);
        return checkClipboard(app.window,L"live-output-1\r\n") && checkClipboard(app.window,L"live-output-2500");
    },"Copied the beginning and end of 2500 lines from a live shell");
    for (int i=0;i<12;++i) app.send(WM_COMMAND,CloseTab);
    app.wait([&]{return threadsOf(app.pi.dwProcessId)<=base+8;},"Tab workers released");
    std::cout<<"GUI stress: threads_1="<<base<<" threads_13="<<peak<<" threads_after="<<threadsOf(app.pi.dwProcessId)
             <<" 12_tabs_and_2500_lines_ms="<<elapsed<<std::endl;
    app.type(L"title RESPONSIVE");
    app.wait([&]{return app.caption().find(L"RESPONSIVE")!=std::wstring::npos;},"Original shell remains interactive");
}
int wmain(int argc,wchar_t** argv) {
    if (argc==3 && std::wstring(argv[1])==L"--probe") return probe(argv[2]);
    App app;
    try {
        if ((argc==4 || argc==5) && std::wstring_view(argv[2])==L"--soak") {
            if (argc==5 && std::wstring_view(argv[4])!=L"--compare-native") return 2;
            wchar_t* end=nullptr;
            auto seconds=std::wcstoul(argv[3],&end,10);
            if (*end || !seconds || seconds>7200) return 2;
            soak(argv[1],seconds,argc==5);
            return 0;
        }
        if (argc!=2 && argc!=3) return 2;
        if (argc==3 && std::wstring(argv[2])==L"--stress") {
            stress(argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--manage") {
            checkTabManagement(argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--viewer") {
            checkViewer(argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--workspace") {
            checkWorkspace(argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--preview") {
            preview(app,argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--remote") {
            checkRemote(app,argv[1]);
            checkSftpDialog(argv[1]);
            return 0;
        }
        if (argc==3 && std::wstring(argv[2])==L"--package") {
            checkPackage(app,argv[1]);
            return 0;
        }
        app.launch(argv[1]);
        auto file=std::filesystem::temp_directory_path()/("test_my_cmd_"+std::to_string(app.pi.dwProcessId)+".txt");
        std::filesystem::remove(file);
        app.type(L"echo mycmd-interactive>\""+file.wstring()+L"\"");
        app.wait([&] {
            std::ifstream in(file);
            std::string text;
            return (in>>text) && text=="mycmd-interactive";
        },"Interactive shell via ConPTY");
        std::filesystem::remove(file);
        app.type(L"title MYCMD_OUTPUT_OK",true);
        app.wait([&]{return app.caption().find(L"MYCMD_OUTPUT_OK")!=std::wstring::npos;},"Shell output via OSC");
        MoveWindow(app.window,20,20,880,540,TRUE);
        app.send(WM_COMMAND,NewTab);
        app.wait([&]{return app.caption().find(L"[2/2]")!=std::wstring::npos;},"New tab");
        app.send(WM_COMMAND,Right);
        app.wait([&]{return app.caption().find(L"(2)")!=std::wstring::npos;},"Split");
        app.send(WM_COMMAND,ClosePane);
        app.send(WM_COMMAND,ClosePane);
        app.wait([&]{return app.caption().find(L"MYCMD_OUTPUT_OK")!=std::wstring::npos;},"Original session preserved");
        app.type(L"exit 0");
        if (WaitForSingleObject(app.pi.hProcess,8000)!=WAIT_OBJECT_0) throw std::runtime_error("Shell shutdown");
        DWORD code=1;
        GetExitCodeProcess(app.pi.hProcess,&code);
        if (code!=0) throw std::runtime_error("Unexpected exit code");
        std::cout<<"Normal exit OK\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"Failed: "<<e.what()<<", Win32 error "<<GetLastError()<<"\n";
        if (app.window) std::wcerr<<L"Last caption: "<<app.caption()<<L"\n";
        return 1;
    }
}
