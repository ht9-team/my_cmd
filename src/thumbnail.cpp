#include "thumbnail.hpp"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <charconv>
#include <fstream>
#include <stdexcept>

namespace {
using Microsoft::WRL::ComPtr;
void check(HRESULT result) {
    if (FAILED(result)) throw std::runtime_error("Image decoding failed");
}
Thumbnail scale(std::vector<BYTE>& data,int columns,int rows,bool embedded) {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromMemory(data.data(),DWORD(data.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder));
    GUID format{};
    check(decoder->GetContainerFormat(&format));
    if (embedded && format!=GUID_ContainerFormatPng && format!=GUID_ContainerFormatJpeg &&
        format!=GUID_ContainerFormatBmp) return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame));
    UINT w=0,h=0;
    check(frame->GetSize(&w,&h));
    if (!w || !h || w>16384 || h>16384 || size_t(w)*h>(embedded?4194304u:33554432u)) return {};
    double factor=std::min({1.0,double(std::clamp(columns,1,160))/w,2.0*std::clamp(rows,1,64)/h});
    Thumbnail thumb;
    thumb.columns=std::max(1,int(std::lround(factor*w)));
    thumb.rows=std::max(1,int(std::lround(factor*h/2)));
    ComPtr<IWICBitmapScaler> scaler;
    check(factory->CreateBitmapScaler(&scaler));
    check(scaler->Initialize(frame.Get(),thumb.columns,2*thumb.rows,WICBitmapInterpolationModeFant));
    ComPtr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(&converter));
    check(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                nullptr,0,WICBitmapPaletteTypeCustom));
    thumb.pixels.resize(size_t(thumb.columns)*thumb.rows*2);
    check(converter->CopyPixels(nullptr,thumb.columns*4,UINT(thumb.pixels.size()*4),
                                reinterpret_cast<BYTE*>(thumb.pixels.data())));
    return thumb;
}
std::vector<BYTE> decode64(std::string_view input) {
    if (input.empty() || input.size()%4) return {};
    constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<BYTE> bytes;
    bytes.reserve(input.size()/4*3);
    unsigned bits=0,available=0;
    size_t padding=0;
    for (auto c:input) {
        if (c=='=') { ++padding; continue; }
        auto digit=alphabet.find(c);
        if (padding || digit==alphabet.npos) return {};
        bits=(bits<<6)|unsigned(digit);
        available+=6;
        if (available>=8) { available-=8; bytes.push_back(BYTE(bits>>available)); }
    }
    if (padding>2 || available!=2*padding || (bits&((1u<<available)-1))) return {};
    return bytes;
}
void color(std::wstring& out,uint32_t c) {
    out+=std::to_wstring(c>>16)+L";"+std::to_wstring((c>>8)&255)+L";"+std::to_wstring(c&255);
}
}
Thumbnail inlineThumbnail(std::string_view sequence,int columns,int rows) try {
    constexpr std::string_view prefix="1337;File=";
    if (sequence.size()>MaxInlineSequence || !sequence.starts_with(prefix)) return {};
    sequence.remove_prefix(prefix.size());
    auto split=sequence.find(':');
    if (split==sequence.npos || split>1024) return {};
    auto options=sequence.substr(0,split);
    bool display=false;
    while (!options.empty()) {
        auto end=options.find(';');
        auto item=options.substr(0,end);
        if (item=="inline=1") display=true;
        if (item.starts_with("width=") || item.starts_with("height=")) {
            bool width=item.starts_with("width=");
            auto value=item.substr(width?6:7);
            int n=0;
            auto parsed=std::from_chars(value.data(),value.data()+value.size(),n);
            if (parsed.ec==std::errc{} && parsed.ptr==value.data()+value.size() && n>0) {
                auto& maximum=width?columns:rows;
                maximum=std::min(n,maximum);
            }
        }
        if (end==options.npos) break;
        options.remove_prefix(end+1);
    }
    if (!display) return {};
    auto bytes=decode64(sequence.substr(split+1));
    if (bytes.empty()) return {};
    return scale(bytes,columns,rows,true);
} catch (const std::exception&) { return {}; }

int printThumbnail(const std::filesystem::path& file) try {
    HANDLE out=GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode=0;
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (!GetConsoleMode(out,&mode) || !GetConsoleScreenBufferInfo(out,&info) ||
        !SetConsoleMode(out,mode|ENABLE_PROCESSED_OUTPUT|ENABLE_VIRTUAL_TERMINAL_PROCESSING)) return 1;
    struct RestoreMode {
        HANDLE output;
        DWORD original;
        ~RestoreMode() { SetConsoleMode(output,original); }
    } restore{out,mode};
    auto size=std::filesystem::file_size(file);
    if (!size || size>32*1024*1024) return 1;
    std::vector<BYTE> data(size_t(size),0);
    std::ifstream input(file,std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(data.data()),std::streamsize(size))) return 1;
    auto image=scale(data,info.srWindow.Right-info.srWindow.Left,
                     info.srWindow.Bottom-info.srWindow.Top-2,false);
    if (!image.columns) return 1;
    for (int y=0;y<image.rows;++y) {
        std::wstring line;
        for (int x=0;x<image.columns;++x) {
            line+=L"\x1b[38;2;";
            color(line,image.color(x,y*2));
            line+=L";48;2;";
            color(line,image.color(x,y*2+1));
            line+=L"m▀";
        }
        line+=L"\x1b[0m\r\n";
        DWORD sent=0;
        if (!WriteConsoleW(out,line.data(),DWORD(line.size()),&sent,nullptr) || sent!=line.size()) return 1;
    }
    return 0;
} catch (const std::exception&) { return 1; }
