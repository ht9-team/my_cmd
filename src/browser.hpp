#pragma once
#include "renderer.hpp"
#include "document.hpp"
#include <wincodec.h>
#include <optional>

class Browser {
    using Path=std::filesystem::path;
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Item { Path path; bool directory; };
    struct RowLayout {
        float y=0,h=0,offset=0,imageWidth=0;
        Ptr<IWICBitmap> illustration;
        Ptr<ID2D1Bitmap> cached;
        std::vector<Ptr<IDWriteTextLayout>> cells;
    };
    std::vector<Item> items;
    std::vector<RowLayout> rows;
    Path folder,selected;
    Document document;
    Ptr<IWICBitmap> image;
    Ptr<ID2D1Bitmap> bitmap;
    UINT width=0,height=0;
    size_t generation=0;
    size_t embeddedPixels=0,embeddedCount=0;
    int percent=100,index=-1,first=0,visible=1,hover=-1;
    bool source=false,dragging=false;
    float scroll=0,limit=0,zoom=1,panX=0,panY=0,prevX=0,prevY=0;
    float scale=1,measured=0,extent=0;
    std::wstring info,error,hint;
    Rect area,list,body,up,choose,launch,close,mode,minus,plus;
    void select(int i);
    static Ptr<IWICBitmap> decode(const Path& path,UINT& w,UINT& h,size_t pixelLimit);
    bool embed(RowLayout& row,const Block& block,float available);
    void measure(Renderer& r,float available,float until);
    void drawDocument(Renderer& r,const Settings& t);
    void drawImage(Renderer& r,const Settings& t);
    void reload();
    void reveal();
    void magnify(float factor);
    void format();
    void parent();
    void step(int by);
    void copy(HWND window,bool path);
public:
    enum class Result { unchanged,stay,exit,terminal,pick };
    bool open=false;
    const Path& directory() const { return folder; }
    void browse(const Path& path);
    void pick(HWND window,const Path& start);
    void draw(Renderer& r,Rect client,const Settings& t);
    Result key(HWND window,unsigned vk,bool ctrl,bool shift);
    Result mouse(HWND window,UINT msg,float x,float y);
    void wheel(float x,int steps,bool ctrl);
    void release() { dragging=false; }
    void dismiss() { *this=Browser{}; }
};
