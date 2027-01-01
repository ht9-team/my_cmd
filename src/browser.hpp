#pragma once
#include "renderer.hpp"
#include "browser_layout.hpp"
#include "preview.hpp"
#include "folder_tree.hpp"
#include "navigation.hpp"
#include <wincodec.h>
#include <optional>

class Browser {
    using Path=std::filesystem::path;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    PreviewLoader loader;
    HWND owner=nullptr;
    const Settings* theme=nullptr;
    FolderTrail trail;
    Travel pending=Travel::open;
    bool interrupted=false;
    Visit visit() const { return {folder,selected,requestedPage,source}; }
    void navigate(Travel move);
    void location();
    void chooseOrder();
    void chooseFilter();
    void applyFilter(FileFilter next);
    void toggleTree();
    bool treeKey(unsigned vk);
    void drawTree(Renderer& renderer,const Settings& settings);
    FolderTree tree;
    FileFilter filter=FileFilter::all;
    std::vector<FileItem> excluded;
    Rect filterButton,treeButton;
    int rowCount() const { return tree.open()?int(tree.nodes.size()):int(items.size()); }
    int firstRow() const { return tree.open()?tree.first:first; }
    void favorites(bool toggle);
    void drawNavigation(Renderer& r,const Settings& settings,float top,float bar,float foot);
    void drawSidebar(Renderer& r,const Settings& settings,float top,float bar);
    std::wstring statusText() const;
    void toggleSidebar();
    BrowserLayout view;
    bool rememberLayout=false,truncated=false,favorite=false,resizing=false;
    int originalWidth=0;
    void saveView(BrowserLayout before,bool reset=false);
    void resetView();
    Rect sidebarButton,divider,sortButton,star,bookmarks;
    bool loading=false,listing=false;
    uintmax_t requestedPage=0,pageCount=1;
    std::map<size_t,Picture> illustrations;
    struct RowLayout {
        float y=0,h=0,offset=0,imageWidth=0;
        Picture illustration;
        Ptr<ID2D1Bitmap> cached;
        std::vector<Ptr<IDWriteTextLayout>> cells;
    };
    std::vector<FileItem> items;
    std::vector<RowLayout> rows;
    Path folder,selected;
    Document document;
    Picture image;
    Ptr<ID2D1Bitmap> bitmap;
    UINT width=0,height=0;
    size_t generation=0;
    int percent=100,index=-1,first=0,visible=1,hover=-1;
    bool source=false,dragging=false;
    float scroll=0,limit=0,zoom=0,panX=0,panY=0,prevX=0,prevY=0;
    float scale=1,measured=0,extent=0;
    std::wstring info,error,hint;
    Rect area,list,body,up,choose,launch,close,mode,minus,plus;
    Rect fileSearch,textSearch,lineButton,back,forward,address;
    const Rect* hovered=nullptr;
    const Rect* control(float x,float y) const;
    std::wstring query;
    std::vector<TextHit> matches;
    size_t currentHit=0,revision=0;
    bool sensitive=false,seekHit=false;
    unsigned pendingLine=0,focusLine=0;
    bool canGoToLine() const;
    void goToLine();
    void locate(bool files);
    void jump(size_t which);
    void highlight(Renderer& r,const Settings& settings,IDWriteTextLayout* layout,float x,float y);
    float imageScale() const;
    void select(int i,const Visit* restore=nullptr,unsigned line=0);
    void resetPreview();
    void requestFile(uintmax_t page,bool asSource);
    void measure(Renderer& r,float available,float until);
    void drawDocument(Renderer& r,const Settings& t);
    void drawImage(Renderer& r,const Settings& t);
    void reveal();
    void magnify(float factor);
    void format();
    void parent();
    void step(int by);
    void copy(HWND window,bool path);
public:
    enum class Result { unchanged,stay,exit,terminal,selectedTerminal,pick };
    bool open=false;
    const Path& directory() const { return folder; }
    const Path& selectedFolder() const { return tree.open()?tree.current():selected; }
    void attach(HWND hwnd,const Settings& settings);
    void browse(const Path& path,const Path& focus={},bool refresh=false,unsigned line=0);
    void receive();
    std::wstring title() const;
    void pick(HWND window,const Path& start);
    void draw(Renderer& r,Rect client,const Settings& t);
    Result key(HWND window,unsigned vk,bool ctrl,bool shift,bool alt=false);
    bool clickable(float x,float y) const;
    bool resizingAt(float x,float y) const { return resizing || divider.contains(x,y); }
    void leave() { hovered=nullptr; hover=-1; }
    Result mouse(HWND window,UINT msg,float x,float y);
    Result contextMenu(POINT point);
    void wheel(float x,float y,int steps,bool ctrl);
    void release() { dragging=resizing=false; }
    void dismiss();
};
