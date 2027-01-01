#include "window.hpp"
#include "dialogs.h"
#include <shellapi.h>
#include <objbase.h>
#include "workspace_ui.hpp"
#include "tools.hpp"
#include "resources.hpp"
#include <stdexcept>
#include <utility>

namespace mycmd {
int Window::run(HINSTANCE instance,int show,std::wstring command) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.hInstance=instance;
    wc.style=CS_DBLCLKS;
    wc.lpfnWndProc=procedure;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(IDI_MYCMD));
    wc.hIconSm=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(IDI_MYCMD),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_SHARED));
    HANDLE token=nullptr;
    if (OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) {
        TOKEN_ELEVATION level{};
        DWORD size=0;
        if (GetTokenInformation(token,TokenElevation,&level,sizeof(level),&size)) elevated=level.TokenIsElevated!=0;
        CloseHandle(token);
    }
    wc.lpszClassName=ClassName;
    if (!RegisterClassExW(&wc)) throw std::runtime_error("Could not register window");
    UINT dpi=GetDpiForSystem();
    if (!CreateWindowExW(0,ClassName,L"My Cmd",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,std::min(MulDiv(1050,dpi,96),GetSystemMetrics(SM_CXSCREEN)),
        std::min(MulDiv(690,dpi,96),GetSystemMetrics(SM_CYSCREEN)),nullptr,nullptr,instance,this))
        throw std::runtime_error("Could not create window");
    searchEdit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,0,0,0,0,hwnd,
                         reinterpret_cast<HMENU>(IDC_SEARCH),instance,nullptr);
    if (!searchEdit) throw std::runtime_error("Cannot create search field");
    SendMessageW(searchEdit,EM_SETLIMITTEXT,512,0);
    configure();
    layout();
    DragAcceptFiles(hwnd,TRUE);
    bool viewer=command==L"--view" || command.starts_with(L"--view ");
    bool restoring=command==L"--restore";
    bool fresh=command==L"--new";
    auto id=command.starts_with(L"--resume ")?command.substr(9):L"";
    std::filesystem::path here;
    if (command.starts_with(L"--here ")) {
        auto path=command.substr(7);
        if (path.size()>=2 && path.front()==L'"' && path.back()==L'"') path=path.substr(1,path.size()-2);
        here=std::filesystem::absolute(path);
        if (!std::filesystem::is_directory(here)) throw std::runtime_error("指定目录不存在");
    }
    Snapshot saved;
    bool normal=command.empty();
    if (!viewer && (settings.restoreSessions || restoring || !id.empty())) {
        try {
            if (!workspace.begin(normal || restoring,id,saved,restoring)) return 0;
        } catch (const std::exception&) {
            if (!id.empty()) return 1;
            notice(L"本次无法自动保存会话");
        }
    }
    std::filesystem::path bundle;
    size_t part=0,additional=0;
    if (command.starts_with(L"--workspace ")) bundle=fileArgument(command.substr(12));
    else if (command.starts_with(L"--workspace-window ")) {
        auto rest=command.substr(19);
        size_t split=0;
        part=std::stoul(rest,&split);
        if (split>=rest.size() || rest[split]!=L' ') return 1;
        bundle=fileArgument(rest.substr(split+1));
    } else if (normal && saved.tabs.empty() && !settings.defaultWorkspace.empty() && !anotherWindow(hwnd))
        bundle=settings.defaultWorkspace;
    if (!bundle.empty()) {
        try {
            auto windows=readBundle(bundle);
            saved=std::move(windows.at(part));
            if (!command.starts_with(L"--workspace-window ")) additional=windows.size();
        } catch (const std::exception&) {
            if (!normal) throw std::runtime_error("无法打开工作区，请检查文件和窗口数量");
            notice(L"默认工作区不可用，已启动普通终端");
        }
    }
    if (viewer) {
        auto path=command.size()>7?command.substr(7):L".";
        if (path.size()>=2 && path.front()==L'"' && path.back()==L'"') path=path.substr(1,path.size()-2);
        newTab(defaultCmd());
        files(path);
    } else if (!saved.tabs.empty()) {
        restoreWindow(saved,show);
    } else if (fresh || restoring || !here.empty()) {
        newTab({},here);
    } else if (command.starts_with(L"--ssh ") || command.starts_with(L"--sftp ")) {
        bool sftp=command.starts_with(L"--sftp ");
        auto target=command.substr(sftp?7:6);
        if (target.size()>=2 && target.front()==L'"' && target.back()==L'"') target=target.substr(1,target.size()-2);
        openRemote(parseRemote(target,sftp,settings.profiles));
    } else {
        bool prompt=command==L"--ssh" || command==L"--sftp";
        if (command.starts_with(L"-- ")) command.erase(0,3);
        newTab(prompt?L"":command);
        if (prompt) PostMessageW(hwnd,WM_COMMAND,command==L"--ssh"?Ssh:Sftp,0);
    }
    ShowWindow(hwnd,show);
    UpdateWindow(hwnd);
    if (workspace.enabled()) {
        saveWindow();
        if (settings.restoreSessions) SetTimer(hwnd,4,4000,nullptr);
        if (bundle.empty() && id.empty() && (!saved.tabs.empty() || restoring)) {
            try { workspace.reopen(); } catch (const std::exception& e) { notice(wide(e.what())); }
        }
    }
    if (additional>1) {
        try { launchBundle(bundle,1,additional); }
        catch (const std::exception& e) { notice(wide(e.what())); }
    }
    MSG msg{};
    while (GetMessageW(&msg,nullptr,0,0)>0) {
        if (msg.hwnd==searchEdit && (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN)) {
            if (msg.wParam==VK_ESCAPE) { showSearch(false); continue; }
            if (msg.wParam==VK_RETURN || msg.wParam==VK_F3) {
                KillTimer(hwnd,2);
                runSearch(pressed(VK_SHIFT)?1:-1); continue;
            }
            if (settings.keys.action(unsigned(msg.wParam),true)==CopyPicture && pressed(VK_MENU) &&
                pressed(VK_CONTROL) && !pressed(VK_SHIFT) && !pressed(VK_RMENU)) {
                action(CopyPicture); continue;
            }
            if (msg.wParam=='C' && pressed(VK_MENU) && !pressed(VK_CONTROL)) { action(ToggleCase); continue; }
            if (settings.keys.action(unsigned(msg.wParam))==Copy && pressed(VK_CONTROL) && pressed(VK_SHIFT)) { copy(); continue; }
            if (msg.wParam=='A' && pressed(VK_CONTROL)) { SendMessageW(searchEdit,EM_SETSEL,0,-1); continue; }
        }
        if (msg.hwnd==hwnd && (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) &&
            key(unsigned(msg.wParam))) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return int(msg.wParam);
}

} // namespace mycmd

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int show) {
    try {
        if (auto code=runTool(command)) return *code;
        if (std::wstring_view(command).starts_with(L"--export-workspace ")) {
            try { captureBundle(fileArgument(command+19),false); return 0; }
            catch (const std::exception&) { return 1; }
        }
        if (std::wstring_view(command)==L"--register" || std::wstring_view(command)==L"--unregister") {
            try { setIntegration(std::wstring_view(command)==L"--register"); return 0; }
            catch (...) { return 1; }
        }
        if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))
            throw std::runtime_error("Cannot initialize Windows imaging");
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        if (!SetEnvironmentVariableW(L"MY_CMD_EXE",appExecutable().c_str()) ||
            !SetEnvironmentVariableW(L"MY_CMD_SESSION",L"1"))
            throw std::runtime_error("Cannot initialise terminal environment");
        auto config=loadSettings(appDirectory()/L"settings.toml");
        return mycmd::Window(std::move(config)).run(instance,show,command);
    } catch (const std::exception& ex) {
        MessageBoxW(nullptr,wide(ex.what()).c_str(),L"My Cmd · 启动失败",MB_ICONERROR);
        return 1;
    }
}
