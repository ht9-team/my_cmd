#include "browser.hpp"
#include "clipboard.hpp"
#include "native_menu.hpp"

Browser::Result Browser::contextMenu(POINT point) try {
    if (listing) return Result::unchanged;
    if (list.contains(float(point.x),float(point.y))) {
        int row=first+int((point.y-list.y)/(32*scale));
        if (row>=0 && row<int(items.size()) && row!=index) select(row);
    }
    leave();
    // TrackPopupMenu runs a nested message loop. Let the new selection paint
    // before displaying commands, and reject them if the selection is replaced.
    auto stamp=revision;
    InvalidateRect(owner,nullptr,FALSE);
    UpdateWindow(owner);
    bool directory=index>=0 && items[index].directory;
    NativeMenu menu;
    enum : unsigned { EnterFolder=1,CopyContent,CopyPath,CopyName,CopyFolder,FindText,
        NewTerminal,Bookmark,Sort,Sidebar,Reset,Refresh };
    if (directory) menu.add(EnterFolder,L"进入选中目录\tEnter");
    else menu.add(CopyContent,image?L"复制图片\tCtrl+C":L"复制原文\tCtrl+C",
                  !loading && (image || !document.source.empty()));
    menu.add(CopyPath,L"复制完整路径"+theme->keys.label(Copy),!selected.empty() || !folder.empty());
    menu.add(CopyName,L"复制名称",!selected.empty());
    menu.add(CopyFolder,L"复制当前目录",!folder.empty());
    menu.separator();
    menu.add(FindText,L"查找本页文字\tCtrl+F",!loading && !document.blocks.empty());
    menu.add(NewTerminal,L"在当前目录打开终端\tCtrl+Enter",!folder.empty());
    menu.add(Bookmark,favorite?L"取消收藏当前目录\tCtrl+D":L"收藏当前目录\tCtrl+D",!folder.empty());
    menu.separator();
    menu.add(Sort,L"文件排序…\tCtrl+S");
    menu.add(Sidebar,view.hidden?L"显示文件列表\tF9":L"隐藏文件列表\tF9");
    menu.add(Reset,L"重置排序与侧栏\tCtrl+F9");
    menu.add(Refresh,L"刷新目录和预览\tF5",!folder.empty());
    auto command=menu.show(owner,point);
    if (!IsWindow(owner) || !open || stamp!=revision) return Result::unchanged;
    switch (command) {
        case EnterFolder: browse(selected); break;
        case CopyContent: copy(owner,false); break;
        case CopyPath: copy(owner,true); break;
        case CopyName: case CopyFolder:
            hint=clipboard::writeText(owner,command==CopyName?selected.filename().wstring():folder.wstring())
                ?(command==CopyName?L"已复制名称":L"已复制当前目录"):L"无法复制文字";
            break;
        case FindText: locate(false); break;
        case NewTerminal: return Result::terminal;
        case Bookmark: favorites(true); break;
        case Sort: chooseOrder(); break;
        case Sidebar: toggleSidebar(); break;
        case Reset: resetView(); break;
        case Refresh: browse(folder,selected,true); break;
    }
    return Result::stay;
} catch (const std::exception& e) { hint=wide(e.what()); return Result::stay; }
