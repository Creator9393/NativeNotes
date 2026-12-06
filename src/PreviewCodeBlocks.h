#pragma once
#include "PreviewTheme.h"
#include "MarkdownPreview.h"

struct PreviewCodeBlock {
    CHARRANGE header{},body{},range{};
    std::wstring language;
    std::shared_ptr<const HighlightedCode> code;
    int widthTwips{},fontSize{};
    ULONGLONG copiedUntil{};
};
class PreviewCodeBuilder {
    HWND reader;
    int fontSize;
    std::vector<PreviewCodeBlock> pending;
public:
    PreviewCodeBuilder(HWND reader,int fontSize):reader(reader),fontSize(fontSize) {}
    void append(std::string& rtf,const std::vector<std::wstring>& lines,bool trailingNewline,
                const CodeLanguage& language,int widthTwips);
    size_t count() const { return pending.size(); }
    void erase(size_t first,size_t end);
    void finish(const std::wstring& nativeText);
};
const std::vector<PreviewCodeBlock>& readerCodeBlocks(HWND reader);
LONG previewCodeEndAt(HWND reader,CHARRANGE match);
RECT previewCodeCopyButton(HWND reader,const PreviewCodeBlock& block);
bool previewCodeCopyHit(HWND reader,POINT point);
using CodeClipboardSink=bool(*)(HWND,const std::wstring&);
bool copyCodeToClipboard(HWND owner,const std::wstring& code);
bool copyPreviewCodeAt(HWND reader,POINT point,CodeClipboardSink copy=copyCodeToClipboard);
constexpr UINT_PTR previewCodeCopyTimer=0x4e43;
void previewCodeTimer(HWND reader);
void clearPreviewCodeBlocks(HWND reader);
void paintPreviewCodeControls(HWND reader,HDC dc);
void configurePreviewCodeWrap(HWND reader,bool wrap);
