#pragma once
#include "ImageCodec.h"
#include <string>

struct ImageAttachment {
    std::filesystem::path path;
    UINT errorMessage{};
};
ImageAttachment savePngAttachment(const std::filesystem::path& note,const std::vector<BYTE>& png,const SYSTEMTIME& time);
ImageAttachment saveBitmapAttachment(const std::filesystem::path& note,HBITMAP bitmap,const SYSTEMTIME& time);
ImageAttachment copyImageAttachment(const std::filesystem::path& note,const std::filesystem::path& source);
std::string imageEmbedLink(const std::filesystem::path& attachment);
bool canPasteImageIntoEditor(HWND editor,HWND focus);
bool pasteImageData(HWND editor,HWND focus,const std::vector<BYTE>& png,HBITMAP bitmap,const SYSTEMTIME& time);
// True when an image format was present, even if saving failed.
bool pasteClipboardImage(HWND editor);
bool insertImageEmbed(HWND editor,const std::filesystem::path& attachment,LRESULT first,LRESULT last);
extern std::wstring imageViewerPath;
bool validImageViewerPath(const std::wstring& path);
void loadImageViewerSetting();
bool saveImageViewerSetting(const std::wstring& path);
bool openAttachmentImage(HWND owner,const std::filesystem::path& path);
