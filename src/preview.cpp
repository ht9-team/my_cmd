#include "preview.hpp"
#include "settings.hpp"
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cwctype>
#include <list>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace fs=std::filesystem;
namespace {
using Microsoft::WRL::ComPtr;
std::wstring extension(const fs::path& path) {
    auto ext=path.extension().wstring();
    for (auto& c:ext) c=wchar_t(std::towlower(c));
    return ext;
}
void check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("无法解码图片或格式不受支持");
}
Picture decode(const fs::path& file,size_t limit) {
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICBitmapDecoder> decoder;
    check(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame));
    UINT w=0,h=0;
    check(frame->GetSize(&w,&h));
    if (!w || !h || w>16384 || h>16384 || size_t(w)*h>limit)
        throw std::runtime_error("图片尺寸超过预览限制");
    ComPtr<IWICFormatConverter> converter;
    check(factory->CreateFormatConverter(&converter));
    check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                nullptr,0,WICBitmapPaletteTypeCustom));
    auto result=std::make_shared<Raster>();
    result->width=w;
    result->height=h;
    result->pixels.resize(size_t(w)*h*4);
    check(converter->CopyPixels(nullptr,w*4,UINT(result->pixels.size()),result->pixels.data()));
    return result;
}
struct Cache {
    struct Entry { fs::path path; fs::file_time_type time; uintmax_t bytes; Picture image; };
    std::list<Entry> entries;
    size_t used=0;
    Picture get(const fs::path& path,size_t limit) {
        auto bytes=fs::file_size(path);
        if (bytes>128*1024*1024) throw std::runtime_error("图片文件超过 128 MiB");
        auto time=fs::last_write_time(path);
        for (auto i=entries.begin();i!=entries.end();++i) {
            if (i->path==path && i->bytes==bytes && i->time==time) {
                if (i->image->pixels.size()/4>limit) throw std::runtime_error("图片尺寸超过预览限制");
                entries.splice(entries.begin(),entries,i);
                return entries.front().image;
            }
        }
        auto image=decode(path,limit);
        constexpr size_t budget=64*1024*1024;
        auto cost=image->pixels.size();
        if (cost<=budget) {
            while (!entries.empty() && (used+cost>budget || entries.size()>=16)) {
                used-=entries.back().image->pixels.size();
                entries.pop_back();
            }
            entries.push_front({path,time,bytes,image});
            used+=cost;
        }
        return image;
    }
};
fs::path localImage(const fs::path& folder,const Block& block) {
    if (block.imagePath.empty() || block.cells.size()!=1 || block.imageEnd!=block.cells.front().text.size()
        || block.imagePath.find_first_of(L":?#")!=std::wstring::npos) return {};
    fs::path relative=block.imagePath;
    if (relative.has_root_path() || !isPicture(relative) || GetDriveTypeW(folder.root_path().c_str())!=DRIVE_FIXED) return {};
    auto file=folder;
    for (auto& segment:relative) {
        if (segment==L".") continue;
        if (segment.empty() || segment==L".." || segment.native().back()=='.' || segment.native().back()==' ') return {};
        file/=segment;
        auto flags=GetFileAttributesW(file.c_str());
        if (flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    }
    return file;
}
}
bool isPicture(const fs::path& file) {
    auto ext=extension(file);
    for (auto s:{L".png",L".jpeg",L".jpg",L".gif",L".bmp",L".tif",L".tiff",L".ico",L".webp",L".jfif"})
        if (ext==s) return true;
    return false;
}

// A window owns one worker with one replaceable request and one completed result.
// No HWND message owns memory. The worker never touches a Browser or a UI COM object.
struct PreviewLoader::State {
    std::mutex mutex;
    std::condition_variable ready;
    std::atomic_size_t sequence=0;
    bool stopping=false;
    HWND target=nullptr;
    std::optional<PreviewRequest> pending;
    std::optional<PreviewResult> completed;
    Cache cache;
    void scan(const PreviewRequest& req,PreviewResult& out,size_t ticket) {
        auto path=fs::absolute(req.path).lexically_normal();
        if (path!=path.root_path() && !path.has_filename()) path=path.parent_path();
        bool directory=fs::is_directory(path);
        if (!directory && !fs::is_regular_file(path)) throw std::runtime_error("文件不存在或无法访问");
        out.folder=directory?path:path.parent_path();
        auto& items=out.items;
        for (auto& entry:fs::directory_iterator(out.folder)) {
            if (sequence!=ticket) return;
            std::error_code ec;
            bool dir=entry.is_directory(ec);
            if (ec || (!dir && !entry.is_regular_file(ec))) continue;
            items.push_back({entry.path(),dir});
            if (items.size()==20000) break;
        }
        std::sort(items.begin(),items.end(),[](const auto& a,const auto& b) {
            if (a.directory!=b.directory) return a.directory>b.directory;
            return _wcsicmp(a.path.c_str(),b.path.c_str())<0;
        });
        auto focus=directory?req.focus:path;
        if (focus.empty()) focus=out.folder/L"README.md";
        for (int i=0;i<int(items.size());++i)
            if (!_wcsicmp(focus.c_str(),items[i].path.c_str())) { out.index=i; break; }
        if (!directory && out.index<0) {
            out.index=int(items.size());
            items.push_back({path,false});
        }
    }
    void read(const PreviewRequest& req,PreviewResult& out,size_t ticket) {
        auto& path=req.path;
        auto bytes=fs::file_size(path);
        out.info=bytes<1024?std::to_wstring(bytes)+L" B":std::to_wstring((bytes+1023)/1024)+L" KB";
        if (isPicture(path)) {
            out.image=cache.get(path,32*1024*1024);
            out.info=std::to_wstring(out.image->width)+L" × "+std::to_wstring(out.image->height)+L" px    ·    "+out.info;
            return;
        }
        auto ext=extension(path);
        auto& doc=out.document;
        doc=Document::read(path,ext==L".md" || ext==L".markdown" || ext==L".mdown",req.page,req.source);
        out.info=doc.encoding+L"    ·    "+out.info;
        if (doc.pages>1) out.info=L"第 "+std::to_wstring(doc.page+1)+L" / "+std::to_wstring(doc.pages)+L" 页    ·    "+out.info;
        size_t remaining=16*1024*1024;
        for (size_t i=0;i<doc.blocks.size() && remaining && out.illustrations.size()<16;++i) {
            if (sequence!=ticket) return;
            if (doc.blocks[i].imagePath.empty()) continue;
            try {
                auto file=localImage(path.parent_path(),doc.blocks[i]);
                if (file.empty()) continue;
                auto image=cache.get(file,remaining);
                remaining-=image->pixels.size()/4;
                out.illustrations.emplace(i,std::move(image));
            } catch (const std::exception&) { /* Keep the alt text for unavailable images. */ }
        }
    }
    void run() {
        auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        for (;;) {
            std::unique_lock lock(mutex);
            ready.wait(lock,[this]{return stopping || pending.has_value();});
            if (stopping) break;
            auto req=std::move(*pending);
            pending.reset();
            size_t ticket=sequence.load();
            lock.unlock();
            if (req.refresh || req.kind==PreviewRequest::clear) cache={};
            if (req.kind==PreviewRequest::clear) continue;
            PreviewResult out;
            out.listing=req.kind==PreviewRequest::list;
            try {
                if (out.listing) scan(req,out,ticket);
                else read(req,out,ticket);
            } catch (const std::exception& e) {
                out.error=out.listing?L"访问失败，请检查路径或权限":wide(e.what());
            }
            lock.lock();
            if (!stopping && sequence==ticket) {
                completed=std::move(out);
                PostMessageW(target,PreviewReady,0,0);
            }
        }
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};
PreviewLoader::~PreviewLoader() {
    if (!state) return;
    std::lock_guard lock(state->mutex);
    state->stopping=true;
    ++state->sequence;
    state->ready.notify_one();
}
void PreviewLoader::submit(HWND window,PreviewRequest request) {
    if (!state) {
        auto created=std::make_shared<State>();
        std::thread([created]{created->run();}).detach();
        state=std::move(created);
    }
    std::lock_guard lock(state->mutex);
    ++state->sequence;
    state->target=window;
    state->completed.reset();
    state->pending=std::move(request);
    state->ready.notify_one();
}
void PreviewLoader::cancel() { if (state) submit(nullptr,{PreviewRequest::clear}); }
std::optional<PreviewResult> PreviewLoader::take() {
    if (!state) return {};
    std::lock_guard lock(state->mutex);
    return std::exchange(state->completed,std::nullopt);
}
