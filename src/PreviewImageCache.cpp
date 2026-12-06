#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewImageCache.h"
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <cstring>

namespace {
struct Key {
    std::wstring path;
    uint64_t modified{},size{};
    UINT width{},height{};
    bool operator<(const Key& other) const {
        return std::tie(path,modified,size,width,height)<std::tie(other.path,other.modified,other.size,other.width,other.height);
    }
};
Key keyFor(const PreviewImageRequest& value) {
    return {value.info.file.path.wstring(),value.info.file.modified,value.info.file.size,value.width,value.height};
}
std::shared_ptr<PreviewBitmap> decode(const PreviewImageRequest& request) {
    ImagePixels pixels;
    if(!decodeScaledImage(request.info,request.width,request.height,pixels)) return {};
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=pixels.width; info.bmiHeader.biHeight=-static_cast<LONG>(pixels.height);
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* bits=nullptr;
    auto result=std::make_shared<PreviewBitmap>();
    result->bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!result->bitmap || !bits) return {};
    result->width=pixels.width; result->height=pixels.height;
    memcpy(bits,pixels.bytes.data(),pixels.bytes.size());
    return result;
}
struct Entry {
    std::shared_ptr<const PreviewBitmap> bitmap;
    size_t bytes{},used{};
};
class ImageCache {
    std::map<HWND,std::vector<PreviewImageRequest>> visible;
    std::map<Key,Entry> entries;
    std::set<Key> wanted,attempted;
    size_t revision{},bytes{},attempts{};
    std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    bool stopping=false;

    std::optional<PreviewImageRequest> next() {
        for(const auto& view:visible) for(const auto& request:view.second) {
            auto key=keyFor(request);
            if(!entries.count(key) && attempted.insert(key).second) return request;
        }
        return {};
    }
    void trim() {
        while(bytes>previewImageCacheBudget || entries.size()>256) {
            auto victim=entries.end();
            for(auto it=entries.begin();it!=entries.end();++it) {
                if(victim==entries.end() ||
                   (wanted.count(victim->first) && !wanted.count(it->first)) ||
                   (wanted.count(victim->first)==wanted.count(it->first) && it->second.used<victim->second.used))
                    victim=it;
            }
            if(victim==entries.end()) break;
            bytes-=victim->second.bytes;
            entries.erase(victim);
        }
    }
    void run() {
        std::unique_lock lock(mutex);
        for(;;) {
            if(stopping) break;
            auto request=next();
            if(!request) { wake.wait(lock); continue; }
            ++attempts;
            lock.unlock();
            std::shared_ptr<PreviewBitmap> bitmap;
            try { bitmap=decode(*request); } catch(...) { bitmap.reset(); }
            auto key=keyFor(*request);
            lock.lock();
            if(stopping) break;
            const size_t count=bitmap?static_cast<size_t>(bitmap->width)*bitmap->height*4:0;
            entries.emplace(key,Entry{std::move(bitmap),count,++revision});
            bytes+=count; trim();
            for(const auto& view:visible) if(std::any_of(view.second.begin(),view.second.end(),[&](const auto& item) {
                auto candidate=keyFor(item);
                return !(candidate<key) && !(key<candidate);
            })) PostMessageW(view.first,previewImagesReadyMessage,0,0);
        }
    }
public:
    ~ImageCache() { stop(); }
    void set(HWND view,std::vector<PreviewImageRequest> requests) {
        std::lock_guard lock(mutex);
        if(requests.empty()) visible.erase(view); else visible[view]=std::move(requests);
        wanted.clear();
        for(const auto& item:visible) for(const auto& request:item.second) wanted.insert(keyFor(request));
        for(auto it=attempted.begin();it!=attempted.end();) {
            if(!wanted.count(*it)) it=attempted.erase(it); else ++it;
        }
        if(!visible.empty() && !worker.joinable()) worker=std::thread([this]{run();});
        wake.notify_one();
    }
    std::shared_ptr<const PreviewBitmap> get(const PreviewImageRequest& request,bool& unavailable) {
        std::lock_guard lock(mutex);
        auto found=entries.find(keyFor(request));
        unavailable=found!=entries.end() && !found->second.bitmap;
        if(found==entries.end()) return {};
        found->second.used=++revision;
        return found->second.bitmap;
    }
    PreviewImageCacheStats stats() {
        std::lock_guard lock(mutex); return {attempts,entries.size(),bytes};
    }
    void stop() {
        {
            std::lock_guard lock(mutex);
            stopping=true; visible.clear(); wanted.clear(); attempted.clear();
        }
        wake.notify_all();
        if(worker.joinable()) worker.join();
        std::lock_guard lock(mutex);
        entries.clear(); bytes=attempts=revision=0; stopping=false;
    }
};
ImageCache& cache() { static ImageCache value; return value; }
}

PreviewImageRequest scaledPreviewRequest(const ImageInfo& info,int width,int height) {
    double scale=std::min({1.0,static_cast<double>((std::max)(1,width))/info.width,
        static_cast<double>((std::max)(1,height))/info.height,
        std::sqrt(static_cast<double>(imageScaledPixelLimit)/(static_cast<double>(info.width)*info.height))});
    return {info,(std::max)(1u,static_cast<UINT>(std::floor(info.width*scale))),
                 (std::max)(1u,static_cast<UINT>(std::floor(info.height*scale)))};
}
std::shared_ptr<const PreviewBitmap> cachedPreviewBitmap(const PreviewImageRequest& request,bool& unavailable) {
    return cache().get(request,unavailable);
}
void requestVisiblePreviewImages(HWND view,std::vector<PreviewImageRequest> requests) { cache().set(view,std::move(requests)); }
void clearVisiblePreviewImages(HWND view) { cache().set(view,{}); }
void stopPreviewImageCache() { cache().stop(); }
PreviewImageCacheStats previewImageCacheStats() { return cache().stats(); }
