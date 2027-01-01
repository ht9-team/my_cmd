#include "browser.hpp"
#include "clipboard.hpp"
#include "native_menu.hpp"

Browser::Result Browser::contextMenu(POINT point) try {
    if (listing) return Result::unchanged;
    if (list.contains(float(point.x),float(point.y))) {
        int row=firstRow()+int((point.y-list.y)/(32*scale));
        if (row>=0 && row<rowCount()) {
            if (tree.open()) tree.cursor=row;
            else if (row!=index) select(row);
        }
    }
    leave();
    // TrackPopupMenu runs a nested message loop. Let the new selection paint
    // before displaying commands, and reject them if the selection is replaced.
    auto stamp=revision;
    InvalidateRect(owner,nullptr,FALSE);
    UpdateWindow(owner);
    bool directory=tree.open() || (index>=0 && items[index].directory);
    auto target=tree.open()?tree.current():selected;
    NativeMenu menu;
    enum : unsigned { EnterFolder=1,CopyContent,CopyPath,CopyName,CopyFolder,FindText,
        NewTerminal,Bookmark,Sort,Sidebar,Reset,Refresh,TreeView,Filter,OpenSelected,QuotedPath,GoLine };
    if (directory) menu.add(EnterFolder,L"进入选中目录\tEnter");
    else menu.add(CopyContent,image?L"复制图片\tCtrl+C":L"复制原文\tCtrl+C",
                  !loading && (image || !document.source.empty()));
    if (directory) menu.add(OpenSelected,L"在选中目录打开终端\tCtrl+Shift+Enter");
    menu.add(CopyPath,L"复制完整路径"+theme->keys.label(Copy),!target.empty() || !folder.empty());
    menu.add(QuotedPath,L"复制带引号的路径",!target.empty());
    menu.add(CopyName,L"复制名称",!target.empty());
    menu.add(CopyFolder,L"复制当前目录",!folder.empty());
    menu.separator();
    menu.add(FindText,L"查找本页文字\tCtrl+F",!loading && !document.blocks.empty());
    menu.add(GoLine,L"转到本页行号…\tCtrl+J",canGoToLine());
    menu.add(NewTerminal,L"在当前目录打开终端\tCtrl+Enter",!folder.empty());
    menu.add(Bookmark,favorite?L"取消收藏当前目录\tCtrl+D":L"收藏当前目录\tCtrl+D",!folder.empty());
    menu.separator();
    menu.add(TreeView,tree.open()?L"返回文件列表\tF6":L"目录树\tF6",!folder.empty());
    menu.add(Filter,L"文件类型…\tCtrl+T");
    menu.add(Sort,L"文件排序…\tCtrl+S");
    menu.add(Sidebar,view.hidden?L"显示文件列表\tF9":L"隐藏文件列表\tF9");
    menu.add(Reset,L"重置排序与侧栏\tCtrl+F9");
    menu.add(Refresh,L"刷新目录和预览\tF5",!folder.empty());
    auto command=menu.show(owner,point);
    if (!IsWindow(owner) || !open || stamp!=revision) return Result::unchanged;
    switch (command) {
        case EnterFolder: if (tree.open()) treeKey(VK_RETURN); else browse(target); break;
        case OpenSelected: return Result::selectedTerminal;
        case TreeView: toggleTree(); break;
        case Filter: chooseFilter(); break;
        case QuotedPath:
            hint=clipboard::writeText(owner,L"\""+target.wstring()+L"\"")?L"已复制带引号的路径":L"无法复制路径";
            break;
        case CopyContent: copy(owner,false); break;
        case CopyPath: copy(owner,true); break;
        case CopyName: case CopyFolder:
            hint=clipboard::writeText(owner,command==CopyName?target.filename().wstring():folder.wstring())
                ?(command==CopyName?L"已复制名称":L"已复制当前目录"):L"无法复制文字";
            break;
        case GoLine: goToLine(); break;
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
