#include "clipboard.hpp"
#include <objbase.h>
#include <wincodec.h>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace clipboard {
namespace {
using Microsoft::WRL::ComPtr;
using Bytes=std::vector<BYTE>;
constexpr size_t byteLimit=128ULL*1024*1024;

void check(HRESULT result) {
    if (FAILED(result)) throw std::runtime_error("无法转换剪贴板图片");
}
void bounds(UINT w,UINT h) {
    if (!w || !h || w>16384 || h>16384 || size_t(w)*h>byteLimit/4)
        throw std::runtime_error("图片过大或尺寸无效");
}
struct Access {
    explicit Access(HWND owner) {
        if (!OpenClipboard(owner)) throw std::runtime_error("剪贴板正忙，请重试");
    }
    ~Access() { CloseClipboard(); }
    Access(const Access&)=delete;
};
struct Locked {
    HGLOBAL block;
    const void* data;
    explicit Locked(UINT format) : block(GetClipboardData(format)),data(block?GlobalLock(block):nullptr) {}
    ~Locked() { if (data) GlobalUnlock(block); }
    size_t size() const { return data?GlobalSize(block):0; }
};
struct Block {
    HGLOBAL data;
    Block(const void* bytes,size_t size) : data(GlobalAlloc(GMEM_MOVEABLE,size)) {
        auto p=data?GlobalLock(data):nullptr;
        if (!p) {
            if (data) GlobalFree(data);
            throw std::bad_alloc();
        }
        std::memcpy(p,bytes,size);
        GlobalUnlock(data);
    }
    Block(const Block&)=delete;
    ~Block() { if (data) GlobalFree(data); }
    bool put(UINT format) {
        if (!format || !SetClipboardData(format,data)) return false;
        data=nullptr;
        return true;
    }
};
UINT pngFormat() {
    static UINT format=RegisterClipboardFormatW(L"PNG");
    return format;
}
struct Pixels {
    UINT width=0,height=0;
    Bytes data;
    void reset(UINT w,UINT h) {
        bounds(w,h);
        width=w;
        height=h;
        data.resize(size_t(w)*h*4);
    }
    BITMAPINFO info() const {
        BITMAPINFO result{};
        auto& b=result.bmiHeader;
        b.biSize=sizeof(b);
        b.biWidth=LONG(width);
        b.biHeight=-LONG(height);
        b.biPlanes=1;
        b.biBitCount=32;
        b.biCompression=BI_RGB;
        b.biSizeImage=DWORD(data.size());
        return result;
    }
    void opaque() {
        for (size_t i=3;i<data.size();i+=4) data[i]=255;
    }
};
struct Surface {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=nullptr;
    HGDIOBJ previous=nullptr;
    void* bits=nullptr;
    ~Surface() {
        if (previous) SelectObject(dc,previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
    void make(const Pixels& pixels) {
        auto info=pixels.info();
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if (!dc || !bitmap || !(previous=SelectObject(dc,bitmap)))
            throw std::runtime_error("无法创建图片画布");
    }
};
ComPtr<IWICImagingFactory> imaging() {
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    return wic;
}
Bytes encode(Pixels& pixels) {
    auto wic=imaging();
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream));
    ComPtr<IWICBitmapEncoder> encoder;
    check(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame,nullptr));
    check(frame->Initialize(nullptr));
    check(frame->SetSize(pixels.width,pixels.height));
    WICPixelFormatGUID format=GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&format));
    if (format!=GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("不支持的图片像素格式");
    check(frame->WritePixels(pixels.height,pixels.width*4,UINT(pixels.data.size()),pixels.data.data()));
    check(frame->Commit());
    check(encoder->Commit());
    STATSTG info{};
    check(stream->Stat(&info,STATFLAG_NONAME));
    if (!info.cbSize.QuadPart || info.cbSize.QuadPart>byteLimit) throw std::runtime_error("PNG 数据过大");
    Bytes bytes(size_t(info.cbSize.QuadPart));
    check(stream->Seek({},STREAM_SEEK_SET,nullptr));
    ULONG read=0;
    check(stream->Read(bytes.data(),ULONG(bytes.size()),&read));
    if (read!=bytes.size()) throw std::runtime_error("无法读取 PNG 数据");
    return bytes;
}
Pixels decode(Bytes& bytes) {
    auto wic=imaging();
    ComPtr<IWICStream> source;
    check(wic->CreateStream(&source));
    check(source->InitializeFromMemory(bytes.data(),DWORD(bytes.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoder(GUID_ContainerFormatPng,nullptr,&decoder));
    check(decoder->Initialize(source.Get(),WICDecodeMetadataCacheOnDemand));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame));
    UINT width,height;
    check(frame->GetSize(&width,&height));
    Pixels result;
    result.reset(width,height);
    ComPtr<IWICFormatConverter> converter;
    check(wic->CreateFormatConverter(&converter));
    check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,
                                nullptr,0,WICBitmapPaletteTypeCustom));
    check(converter->CopyPixels(nullptr,width*4,UINT(result.data.size()),result.data.data()));
    return result;
}
Pixels readImage(HWND owner) {
    Bytes png;
    {
        Access access(owner);
        Locked data(pngFormat());
        if (data.size()>byteLimit) throw std::runtime_error("PNG 数据过大");
        if (data.size()) {
            auto p=static_cast<const BYTE*>(data.data);
            png.assign(p,p+data.size());
        } else {
            // Windows also synthesizes CF_BITMAP from CF_DIB and CF_DIBV5.
            auto bitmap=static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
            BITMAP b{};
            if (!bitmap || !GetObjectW(bitmap,sizeof(b),&b))
                throw std::runtime_error("剪贴板中没有图片");
            Pixels result;
            result.reset(b.bmWidth,b.bmHeight);
            Surface surface;
            auto info=result.info();
            if (!surface.dc || GetDIBits(surface.dc,bitmap,0,result.height,result.data.data(),&info,
                                        DIB_RGB_COLORS)!=int(result.height))
                throw std::runtime_error("无法读取剪贴板位图");
            result.opaque();
            return result;
        }
    }
    return decode(png);
}
}

bool writeText(HWND owner,const std::wstring& text) {
    Block block(text.c_str(),(text.size()+1)*sizeof(wchar_t));
    Access access(owner);
    return EmptyClipboard() && block.put(CF_UNICODETEXT);
}
std::wstring readText(HWND owner) {
    Access access(owner);
    Locked block(CF_UNICODETEXT);
    if (!block.size()) return {};
    if (block.size()>byteLimit) throw std::runtime_error("剪贴板文本过大");
    auto p=static_cast<const wchar_t*>(block.data);
    return {p,std::find(p,p+block.size()/sizeof(wchar_t),L'\0')};
}
bool hasImage() {
    return IsClipboardFormatAvailable(pngFormat()) || IsClipboardFormatAvailable(CF_BITMAP)
        || IsClipboardFormatAvailable(CF_DIB) || IsClipboardFormatAvailable(CF_DIBV5);
}
static void publish(HWND owner,Pixels& pixels) {
    auto png=encode(pixels);
    auto header=pixels.info().bmiHeader;
    Bytes dib(sizeof(header)+pixels.data.size());
    std::memcpy(dib.data(),&header,sizeof(header));
    std::memcpy(dib.data()+sizeof(header),pixels.data.data(),pixels.data.size());
    Block bitmap(dib.data(),dib.size()),compressed(png.data(),png.size());
    Access access(owner);
    if (!EmptyClipboard() || !bitmap.put(CF_DIB) || !compressed.put(pngFormat()))
        throw std::runtime_error("未能复制图片");
}

void copyBitmap(HWND owner,IWICBitmapSource* bitmap) {
    UINT w=0,h=0;
    check(bitmap->GetSize(&w,&h));
    Pixels pixels;
    pixels.reset(w,h);
    ComPtr<IWICFormatConverter> converter;
    check(imaging()->CreateFormatConverter(&converter));
    check(converter->Initialize(bitmap,GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,
                                nullptr,0,WICBitmapPaletteTypeCustom));
    check(converter->CopyPixels(nullptr,w*4,UINT(pixels.data.size()),pixels.data.data()));
    publish(owner,pixels);
}
SIZE copyImage(HWND owner,Renderer& renderer,const Screen& screen,const Settings& settings,
               const std::optional<Selection>& selection) {
    int left=0,right=screen.columns(),top=0,bottom=screen.lines();
    if (selection) {
        top=std::max(0,std::min(selection->start.y,selection->end.y));
        bottom=std::min(bottom,std::max(selection->start.y,selection->end.y)+1);
        if (bottom<=top) throw std::runtime_error("选区不在当前屏幕内");
        if (bottom==top+1) {
            left=std::max(0,std::min(selection->start.x,selection->end.x));
            right=std::min(right,std::max(selection->start.x,selection->end.x)+1);
            const auto& row=screen.row(top);
            if (left && left<int(row.size()) && row[left].width==0) --left;
            if (right>0 && right<int(row.size()) && row[right].width==0) ++right;
        }
    }
    Pixels pixels;
    int pad=int(renderer.gutter);
    pixels.reset(UINT(std::ceil(renderer.cell*(right-left)))+2*pad,
                 UINT(renderer.line*(bottom-top))+2*pad);
    Surface surface;
    surface.make(pixels);
    SIZE size{LONG(pixels.width),LONG(pixels.height)};
    renderer.begin(owner,settings.background,surface.dc,&size);
    Rect area{-left*renderer.cell,-top*renderer.line,
              renderer.cell*screen.columns()+2*pad,renderer.line*screen.lines()+2*pad};
    renderer.paint(screen,area,settings,false,selection,true);
    renderer.end(owner);
    GdiFlush();
    std::memcpy(pixels.data.data(),surface.bits,pixels.data.size());
    pixels.opaque();
    publish(owner,pixels);
    return size;
}

std::filesystem::path saveImage(HWND owner) {
    auto pixels=readImage(owner);
    auto bytes=encode(pixels);
    GUID id{};
    check(CoCreateGuid(&id));
    wchar_t unique[40]{};
    StringFromGUID2(id,unique,40);
    auto path=std::filesystem::temp_directory_path()/(std::wstring(L"MyCmd-")+unique+L".png");
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) throw std::runtime_error("无法创建临时 PNG 文件");
    DWORD n=0;
    bool ok=WriteFile(file,bytes.data(),DWORD(bytes.size()),&n,nullptr) && n==bytes.size();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(path.c_str());
        throw std::runtime_error("保存 PNG 失败");
    }
    return path;
}
}
