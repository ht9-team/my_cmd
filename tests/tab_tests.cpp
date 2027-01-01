#include "gui_app.hpp"
#include <filesystem>

// Observe the actual Win32 menu loop of the application. A successful escape
// must leave the user in the same live pane without pasting the clipboard.
void checkContextMenu(App& app,UINT msg,WPARAM wp,LPARAM lp) {
    DWORD tid=GetWindowThreadProcessId(app.window,nullptr);
    auto showing=[&]{
        GUITHREADINFO ui{sizeof(ui)};
        return GetGUIThreadInfo(tid,&ui) && (ui.flags&GUI_INMENUMODE) && ui.hwndMenuOwner==app.window;
    };
    auto sequence=GetClipboardSequenceNumber();
    PostMessageW(app.window,msg,wp,lp);
    app.wait(showing,"Enter native context menu");
    app.send(WM_CANCELMODE,0);
    app.wait([&]{return !showing();},"Dismiss native context menu");
    if (sequence!=GetClipboardSequenceNumber()) throw std::runtime_error("Context menu changed clipboard");
}

void checkTabManagement(const wchar_t* exe) {
    namespace fs=std::filesystem;
    auto profile=fs::absolute(L"build")/("tab-profile-"+std::to_string(GetCurrentProcessId()));
    fs::create_directories(profile);
    if (!SetEnvironmentVariableW(L"LOCALAPPDATA",profile.c_str())) throw std::runtime_error("Tab profile");
    App app;
    app.launch(exe,L"cmd.exe /D /Q");
    MoveWindow(app.window,10,10,1050,640,TRUE);
    auto expect=[&](std::wstring_view title,std::wstring_view count) {
        app.wait([&]{
            auto s=app.caption();
            return s.find(title)!=s.npos && s.find(count)!=s.npos;
        },"Correct tab title and ordinal");
    };
    auto command=[&](Action action) { app.send(WM_COMMAND,action); };
    auto close=[&](Action action,bool accept,bool changeOrder=false) {
        PostMessageW(app.window,WM_COMMAND,action,0);
        HWND dlg=nullptr;
        app.wait([&]{
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDYES) && GetDlgItem(dlg,IDNO);
        },"Confirm bulk close");
        if (LOWORD(SendMessageW(dlg,DM_GETDEFID,0,0))!=IDNO)
            throw std::runtime_error("Bulk close must default to No");
        if (changeOrder) command(MoveTabRight);
        PostMessageW(dlg,WM_COMMAND,accept?IDYES:IDNO,0);
        app.wait([&]{return !IsWindow(dlg);},"Dismiss bulk close confirmation");
    };
    app.type(L"cls & echo FIRST_VISIBLE_LINE");
    app.type(L"for /L %i in (1,1,120) do @echo build stage %i");
    app.type(L"echo LAST_VISIBLE_LINE & title HISTORY_TEST");
    expect(L"HISTORY_TEST",L"");
    auto contains=[&](const wchar_t* text) {
        command(SelectScreen);
        command(Copy);
        return checkClipboard(app.window,text);
    };
    app.wait([&]{return contains(L"LAST_VISIBLE_LINE");},"End of history ready");
    command(ScrollTop);
    capture(app.window,"history-start.bmp");
    if (!contains(L"FIRST_VISIBLE_LINE")) throw std::runtime_error("Jump to first scrollback row");
    RECT rc{};
    GetClientRect(app.window,&rc);
    auto dpi=GetDpiForWindow(app.window);
    auto pt=MAKELPARAM(rc.right-MulDiv(275,dpi,96),rc.bottom-MulDiv(12,dpi,96));
    app.send(WM_LBUTTONDOWN,MK_LBUTTON,pt);
    app.send(WM_LBUTTONUP,0,pt);
    if (!contains(L"LAST_VISIBLE_LINE")) throw std::runtime_error("Click latest output");
    command(SelectScreen);
    auto at=MAKELPARAM(75,152);
    checkContextMenu(app,WM_RBUTTONDOWN,MK_RBUTTON|MK_SHIFT,at);
    checkContextMenu(app,WM_CONTEXTMENU,reinterpret_cast<WPARAM>(app.window),-1);
    auto serial=GetClipboardSequenceNumber();
    app.send(WM_RBUTTONDOWN,MK_RBUTTON,at);
    if (serial==GetClipboardSequenceNumber() || !checkClipboard(app.window,L"LAST_VISIBLE_LINE"))
        throw std::runtime_error("Right click quick copy");
    std::cout<<"History jump, latest button, keyboard menu, Shift+right click and quick copy OK\n";

    command(Right);
    app.type(L"title KEYBOARD_PANE");
    expect(L"KEYBOARD_PANE",L"(2)");
    auto wheel=[&](int x,int delta) {
        POINT pos{x,rc.bottom/2};
        ClientToScreen(app.window,&pos);
        app.send(WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(delta)),MAKELPARAM(pos.x,pos.y));
    };
    auto scrolled=[&] {
        PostMessageW(app.window,WM_COMMAND,CommandPalette,0);
        HWND dlg=nullptr;
        app.wait([&]{
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_QUERY);
        },"Inspect scroll commands");
        SendDlgItemMessageW(dlg,IDC_QUERY,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"scroll bottom"));
        bool result=SendDlgItemMessageW(dlg,IDC_RESULTS,LB_GETITEMDATA,0,0)==ScrollBottom;
        PostMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        app.wait([&]{return !IsWindow(dlg);},"Dismiss scroll commands");
        return result;
    };
    // Fractional wheel deltas on different panes must not combine.
    wheel(rc.right*3/4,WHEEL_DELTA/2);
    wheel(rc.right/4,WHEEL_DELTA/2);
    command(NextPane);
    if (scrolled()) throw std::runtime_error("Wheel remainder crossed pane boundary");
    command(NextPane);
    wheel(rc.right/4,WHEEL_DELTA/2);
    expect(L"KEYBOARD_PANE",L"(2)");
    command(NextPane);
    if (!scrolled()) throw std::runtime_error("Fractional wheel not delivered to hovered pane");
    command(NextPane);
    wheel(rc.right/4,WHEEL_DELTA*80);
    app.type(L"echo RIGHT_FOCUS_OK & title RIGHT_FOCUS");
    expect(L"RIGHT_FOCUS",L"(2)");
    app.wait([&]{return contains(L"RIGHT_FOCUS_OK");},"Keyboard focus remains in right pane");
    command(NextPane);
    if (!contains(L"FIRST_VISIBLE_LINE")) throw std::runtime_error("Inactive split failed to scroll");
    command(ScrollBottom);
    command(NextPane);
    command(ClosePane);
    expect(L"HISTORY_TEST",L"");
    std::cout<<"Pointer-directed scrolling, independent fractional wheel deltas and split focus OK\n";

    auto mark=[&](unsigned color,bool reuse) {
        PostMessageW(app.window,WM_COMMAND,RenameTab,0);
        HWND dlg=nullptr;
        app.wait([&] {
            dlg=GetWindow(app.window,GW_ENABLEDPOPUP);
            return dlg && dlg!=app.window && IsWindowVisible(dlg) && GetDlgItem(dlg,IDC_TAB_GROUP);
        },"Tab group editor");
        if (reuse) {
            if (SendDlgItemMessageW(dlg,IDC_TAB_GROUP,CB_SETCURSEL,0,0)!=0)
                throw std::runtime_error("Group autocomplete");
        } else SendDlgItemMessageW(dlg,IDC_TAB_GROUP,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"发布组"));
        if (SendDlgItemMessageW(dlg,IDC_TAB_COLOR,CB_SETCURSEL,color,0)!=color)
            throw std::runtime_error("Tab marker");
        PostMessageW(dlg,WM_COMMAND,IDOK,0);
        app.wait([&]{return !IsWindow(dlg) && app.caption().find(L"[发布组]")!=std::wstring::npos;},"Save tab group");
    };
    nameTab(app,L"项目主页");
    mark(2,false);
    command(PinTab);
    auto add=[&](const wchar_t* name) { command(NewTab); nameTab(app,name); };
    add(L"编译任务");
    add(L"运行日志");
    mark(7,true);
    add(L"临时窗口");
    command(PreviousTab);
    expect(L"运行日志",L"[3/4]");
    command(MoveTabLeft);
    command(MoveTabLeft);
    expect(L"运行日志",L"[2/4]");
    command(PreviousTab);
    expect(L"临时窗口",L"[4/4]");
    command(PreviousTab);
    command(MoveTabRight);
    expect(L"运行日志",L"[3/4]");
    auto picker=filterPanes(app,L"",4);
    if (SendDlgItemMessageW(picker,IDC_RESULTS,LB_GETCURSEL,0,0)!=2) throw std::runtime_error("Active tab not selected");
    PostMessageW(picker,WM_COMMAND,IDOK,0);
    app.wait([&]{return !IsWindow(picker);},"Keep current tab on Enter");
    expect(L"运行日志",L"[3/4]");
    command(NextInGroup);
    expect(L"项目主页",L"[1/4]");
    command(NextInGroup);
    expect(L"运行日志",L"[3/4]");
    picker=filterPanes(app,L"发布组 紫色",1);
    capture(picker,"group-picker.bmp");
    PostMessageW(picker,WM_COMMAND,IDCANCEL,0);
    app.wait([&]{return !IsWindow(picker);},"Group and color filter");
    capture(app.window,"managed-tabs.bmp");
    close(CloseOthers,false);
    expect(L"运行日志",L"[3/4]");
    // Reorder while the native modal loop is running. The old target set
    // is stale even though the original pane is still focused.
    close(CloseToRight,true,true);
    expect(L"运行日志",L"[4/4]");
    command(MoveTabLeft);
    expect(L"运行日志",L"[3/4]");
    std::cout<<"Stale group confirmation leaves all tabs open OK\n";
    close(CloseToRight,true);
    expect(L"运行日志",L"[3/3]");
    close(CloseToLeft,true);
    expect(L"运行日志",L"[2/2]");
    command(ReopenTab);
    expect(L"编译任务",L"[3/3]");
    command(ReopenTab);
    expect(L"临时窗口",L"[4/4]");
    close(CloseOthers,true);
    expect(L"临时窗口",L"[2/2]");
    command(CloseTab);
    expect(L"项目主页",L"HISTORY_TEST");
    if (!contains(L"LAST_VISIBLE_LINE")) throw std::runtime_error("Pinned session state was lost");
    app.type(L"cls & echo src/main.cpp:42:7& title LINK_READY");
    expect(L"LINK_READY",L"");
    app.wait([&]{return contains(L"src/main.cpp:42:7");},"Terminal path printed");
    auto hit=MAKELPARAM(MulDiv(40,dpi,96),MulDiv(67,dpi,96));
    app.send(WM_LBUTTONDOWN,MK_CONTROL|MK_LBUTTON,hit);
    app.send(WM_LBUTTONUP,MK_CONTROL,hit);
    expect(L"main.cpp",L"第 42 行");
    capture(app.window,"diagnostic-line.bmp");
    PostMessageW(app.window,WM_KEYDOWN,VK_ESCAPE,1);
    PostMessageW(app.window,WM_KEYUP,VK_ESCAPE,1);
    app.wait([&] {
        auto name=app.caption();
        return name.find(L"main.cpp")!=name.npos && name.find(L"第 42 行")==name.npos;
    },"Dismiss diagnostic highlight without closing file");
    std::cout<<"Terminal Ctrl+click opens relative path in built-in viewer OK\n";
    std::cout<<"Tab order, previous tab, pinned boundary, cancel, three close groups and undo OK\n";
}
