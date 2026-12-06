#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewImages.h"
#include "PreviewImageCache.h"
#include "ThemePalette.h"
#include "PreviewTheme.h"
#include "AppState.h"
#include "NoteLinks.h"
#include "../resources/ImageStrings.h"
#include <uxtheme.h>
#include <algorithm>
#include <cmath>

namespace {
namespace fs=std::filesystem;
std::map<HWND,std::vector<PreviewImage>> byReader;
struct MetadataEntry { ImageFileStamp stamp; std::optional<ImageInfo> info; size_t used{}; };
std::map<std::wstring,MetadataEntry> metadata;
size_t metadataRevision{};

std::optional<ImageInfo> cachedMetadata(const fs::path& path) {
    auto stamp=imageFileStamp(path);
    if(!stamp) return {};
    auto key=stamp->path.wstring();
    auto found=metadata.find(key);
    if(found!=metadata.end() && found->second.stamp.modified==stamp->modified && found->second.stamp.size==stamp->size) {
        found->second.used=++metadataRevision; return found->second.info;
    }
    auto info=readImageInfo(*stamp);
    metadata[key]={*stamp,info,++metadataRevision};
    if(metadata.size()>2048) {
        auto oldest=std::min_element(metadata.begin(),metadata.end(),[](const auto& a,const auto& b) {
            return a.second.used<b.second.used;
        });
        metadata.erase(oldest);
    }
    return info;
}
// A transparent one-pixel PNG reserves the native layout size without
// embedding the actual image bytes or decoding off-screen attachments.
constexpr char placeholderPng[]=
    "89504E470D0A1A0A0000000D49484452000000010000000108060000001F15C489000000017352474200AECE1CE9"
    "0000000467414D410000B18F0BFC6105000000097048597300000EC300000EC301C76FA8640000000B494441541857636000020000050001AAD5C8510000000049454E44AE426082";
struct VisibleImage { const PreviewImage* image; RECT rect; };
std::vector<VisibleImage> visibleImages(HWND reader) {
    std::vector<VisibleImage> result;
    const auto& images=readerImages(reader);
    if(images.empty()) return result;
    RECT client{}; GetClientRect(reader,&client);
    if(IsRectEmpty(&client)) return result;
    POINTL top{0,0},bottom{client.right-1,client.bottom-1};
    LONG first=static_cast<LONG>(SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
    LONG last=static_cast<LONG>(SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&bottom)));
    // Include the entire first/last visual line, including an image with
    // its top above the viewport or a horizontally clipped inline image.
    first=std::max(0L,first); last=std::max(first,last);
    auto start=SendMessageW(reader,EM_LINEINDEX,SendMessageW(reader,EM_EXLINEFROMCHAR,0,first),0);
    if(start>=0) first=static_cast<LONG>(start);
    auto end=SendMessageW(reader,EM_LINEINDEX,SendMessageW(reader,EM_EXLINEFROMCHAR,0,last)+1,0);
    if(end>=0) last=static_cast<LONG>(end); else last=GetWindowTextLengthW(reader);
    auto it=std::lower_bound(images.begin(),images.end(),first,[](const auto& image,LONG cp) { return image.position<cp; });
    if(it!=images.begin()) --it;
    for(;it!=images.end();++it) {
        auto rect=previewImageRect(reader,*it);
        RECT visible{};
        if(IntersectRect(&visible,&rect,&client)) result.push_back({&*it,rect});
        if(it->position>last) break;
    }
    return result;
}
void fill(HDC dc,const RECT& rect,COLORREF color) {
    auto brush=CreateSolidBrush(color); if(brush) { FillRect(dc,&rect,brush); DeleteObject(brush); }
}
void paintImage(HDC dc,const VisibleImage& image,const PreviewImageRequest& request) {
    const auto rect=image.rect;
    auto background=activePaletteTone(Tone::Body);
    bool unavailable=false;
    auto bitmap=cachedPreviewBitmap(request,unavailable);
    fill(dc,rect,bitmap?background:activePaletteTone(Tone::Surface));
    if(bitmap) {
        HDC memory=CreateCompatibleDC(dc);
        if(memory) {
            auto previous=SelectObject(memory,bitmap->bitmap);
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            AlphaBlend(dc,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
                       memory,0,0,bitmap->width,bitmap->height,blend);
            SelectObject(memory,previous); DeleteDC(memory);
        }
    } else {
        auto text=wikiUiText(unavailable?IDS_IMAGE_UNAVAILABLE:IDS_IMAGE_LOADING);
        const auto name=image.image->alt.empty()?image.image->info.file.path.filename().wstring():image.image->alt;
        if(!name.empty()) text+=L" · "+name;
        auto label=rect; InflateRect(&label,-6,-2);
        auto old=SelectObject(dc,previewImageLabelFont());
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,activePaletteTone(Tone::Muted));
        DrawTextW(dc,text.c_str(),-1,&label,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,old);
    }
    if(rect.right-rect.left>=3 && rect.bottom-rect.top>=3) {
        auto border=CreateSolidBrush(activePaletteTone(Tone::Muted));
        if(border) { FrameRect(dc,&rect,border); DeleteObject(border); }
    }
}
}

PreviewImageBuilder::PreviewImageBuilder(HWND reader,const fs::path& path,int num,int den):note(path) {
    RECT area{}; GetClientRect(reader,&area);
    available=std::max(1L,area.right-area.left-52);
    effectiveDpi=previewZoomedDpi(previewDpi(reader),num,den);
}
const ImageInfo* PreviewImageBuilder::lookup(const MarkdownImageSpan& image) {
    auto key=std::make_pair(image.wiki,image.target);
    auto found=resolved.find(key);
    if(found==resolved.end()) {
        auto path=resolveMarkdownImage(note,image);
        found=resolved.emplace(std::move(key),path.empty()?std::optional<ImageInfo>{}:cachedMetadata(path)).first;
    }
    return found->second?&*found->second:nullptr;
}
bool PreviewImageBuilder::canRender(const MarkdownImageSpan& image) { return lookup(image)!=nullptr; }
bool PreviewImageBuilder::append(std::string& rtf,const MarkdownImageSpan& image,int maximumWidth) {
    const auto* info=lookup(image);
    if(!info) return false;
    const auto width=maximumWidth>0?std::min(available,maximumWidth):available;
    // Keep goals within RichEdit's practical twip range, including at
    // high zoom, and preserve the aspect ratio of very tall pictures.
    const double nativeLimit=(std::min)(4096.0,30000.0*effectiveDpi/1440.0);
    const auto scale=std::min({1.0,static_cast<double>(width)/info->width,nativeLimit/info->height,nativeLimit/info->width});
    const auto pixelsWide=std::max(1,static_cast<int>(std::floor(info->width*scale)));
    const auto pixelsHigh=std::max(1,static_cast<int>(std::floor(info->height*scale)));
    const auto goalWidth=std::max(1,MulDiv(pixelsWide,1440,effectiveDpi));
    const auto goalHeight=std::max(1,MulDiv(pixelsHigh,1440,effectiveDpi));
    rtf+="{\\pict\\pngblip\\picw1\\pich1\\picwgoal"+std::to_string(goalWidth)+
         "\\pichgoal"+std::to_string(goalHeight)+" "+placeholderPng+"}";
    pending.push_back({-1,*info,goalWidth,goalHeight,image.alt});
    return true;
}
void PreviewImageBuilder::erase(size_t first,size_t end) {
    if(first<=end && end<=pending.size()) pending.erase(pending.begin()+first,pending.begin()+end);
}
void PreviewImageBuilder::finish(HWND reader,const std::wstring& raw) {
    std::vector<LONG> positions;
    for(size_t i=0;i<raw.size();++i) if(raw[i]==L'\ufffc') positions.push_back(static_cast<LONG>(i));
    // Do not associate pictures with the wrong file if native import or
    // recovery did not preserve the expected number of placeholder runs.
    if(pending.size()!=positions.size()) return;
    for(size_t i=0;i<pending.size();++i) pending[i].position=positions[i];
    if(!pending.empty()) byReader[reader]=std::move(pending);
}
const std::vector<PreviewImage>& readerImages(HWND reader) {
    static const std::vector<PreviewImage> empty;
    auto found=byReader.find(reader);
    return found==byReader.end()?empty:found->second;
}
RECT previewImageRect(HWND reader,const PreviewImage& image) {
    if(image.position<0) return {};
    const auto position=previewNativePosition(reader,image.position),after=previewNativePosition(reader,image.position+1);
    const auto dpi=previewEffectiveDpi(reader);
    LONG width=std::max(1,MulDiv(image.widthTwips,dpi,1440));
    const LONG height=std::max(1,MulDiv(image.heightTwips,dpi,1440));
    if(after.y==position.y && after.x>position.x && std::abs(after.x-position.x-width)<=2) width=after.x-position.x;
    return {position.x,position.y,position.x+width,position.y+height};
}
std::filesystem::path previewImageAt(HWND reader,POINT point) {
    for(const auto& image:visibleImages(reader)) if(PtInRect(&image.rect,point)) return image.image->info.file.path;
    return {};
}
void clearPreviewImages(HWND reader) {
    byReader.erase(reader); clearVisiblePreviewImages(reader);
}
void hidePreviewImages(HWND reader) { clearVisiblePreviewImages(reader); }
void stopPreviewImages() {
    byReader.clear(); metadata.clear(); metadataRevision=0; stopPreviewImageCache();
}
void paintPreviewImages(HWND reader,HDC dc) {
    if(!dc || readerImages(reader).empty()) return;
    auto visible=visibleImages(reader);
    std::vector<PreviewImageRequest> requests;
    requests.reserve(visible.size());
    for(const auto& image:visible)
        requests.push_back(scaledPreviewRequest(image.image->info,image.rect.right-image.rect.left,image.rect.bottom-image.rect.top));
    requestVisiblePreviewImages(reader,requests);
    const int saved=SaveDC(dc);
    RECT area{}; GetClientRect(reader,&area); IntersectClipRect(dc,area.left,area.top,area.right,area.bottom);
    for(size_t i=0;i<visible.size();++i) paintImage(dc,visible[i],requests[i]);
    if(saved) RestoreDC(dc,saved);
}
bool paintBufferedPreviewImages(HWND reader,bool includesCode) {
    if((readerImages(reader).empty() && !includesCode) || !GetUpdateRect(reader,nullptr,FALSE)) return false;
    PAINTSTRUCT ps{}; HDC dc=BeginPaint(reader,&ps);
    RECT client{}; GetClientRect(reader,&client);
    HDC buffer=nullptr;
    BufferedPaintInit();
    BP_PAINTPARAMS params{sizeof(params),BPPF_NOCLIP};
    auto paint=BeginBufferedPaint(dc,&client,BPBF_COMPATIBLEBITMAP,&params,&buffer);
    SendMessageW(reader,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(paint?buffer:dc),PRF_CLIENT|PRF_ERASEBKGND);
    if(paint) EndBufferedPaint(paint,TRUE);
    BufferedPaintUnInit(); EndPaint(reader,&ps);
    return true;
}
