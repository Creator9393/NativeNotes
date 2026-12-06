#pragma once
#include "ImageCodec.h"
#include <memory>

struct PreviewImageRequest {
    ImageInfo info;
    UINT width{},height{};
};
struct PreviewBitmap {
    HBITMAP bitmap{};
    UINT width{},height{};
    ~PreviewBitmap() { if(bitmap) DeleteObject(bitmap); }
};
struct PreviewImageCacheStats {
    size_t decodeAttempts{},entries{},bytes{};
};
inline constexpr UINT previewImagesReadyMessage=WM_APP+0x52;
inline constexpr size_t previewImageCacheBudget=64ull*1024*1024;
PreviewImageRequest scaledPreviewRequest(const ImageInfo& info,int width,int height);
std::shared_ptr<const PreviewBitmap> cachedPreviewBitmap(const PreviewImageRequest& request,bool& unavailable);
void requestVisiblePreviewImages(HWND view,std::vector<PreviewImageRequest> requests);
void clearVisiblePreviewImages(HWND view);
void stopPreviewImageCache();
PreviewImageCacheStats previewImageCacheStats();
