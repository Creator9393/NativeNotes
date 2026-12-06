#pragma once
#include "ImageCodec.h"
#include "MarkdownImages.h"
#include "PreviewNative.h"
#include <richedit.h>
#include <map>

struct PreviewImage {
    LONG position{-1};
    ImageInfo info;
    LONG widthTwips{},heightTwips{};
    std::wstring alt;
};
// One render pass reserves native RichEdit picture space. Only a tiny
// placeholder is streamed; file pixels are decoded later by the viewport.
class PreviewImageBuilder {
    std::filesystem::path note;
    int available{},effectiveDpi{};
    std::map<std::pair<bool,std::wstring>,std::optional<ImageInfo>> resolved;
    std::vector<PreviewImage> pending;
    const ImageInfo* lookup(const MarkdownImageSpan& image);
public:
    PreviewImageBuilder(HWND reader,const std::filesystem::path& path,int zoomNumerator=0,int zoomDenominator=0);
    bool canRender(const MarkdownImageSpan& image);
    bool append(std::string& rtf,const MarkdownImageSpan& image,int maximumWidth=0);
    size_t count() const { return pending.size(); }
    void erase(size_t first,size_t end);
    void finish(HWND reader,const std::wstring& raw);
    int dpi() const { return effectiveDpi; }
};
const std::vector<PreviewImage>& readerImages(HWND reader);
RECT previewImageRect(HWND reader,const PreviewImage& image);
std::filesystem::path previewImageAt(HWND reader,POINT point);
void clearPreviewImages(HWND reader);
void hidePreviewImages(HWND reader);
void stopPreviewImages();
void paintPreviewImages(HWND reader,HDC dc);
bool paintBufferedPreviewImages(HWND reader,bool includesCode=false);
