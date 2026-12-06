#pragma once
#include "MarkdownPreview.h"
#include "PreviewTheme.h"

struct PreviewCodeBlock;
struct PreviewInlineCode {
    CHARRANGE range{};
    COLORREF surrounding=CLR_INVALID;
};
class PreviewInlineCodeBuilder {
    struct Pending { std::wstring text; COLORREF surrounding; };
    std::vector<Pending> pending;
public:
    void add(const std::wstring& text,COLORREF surrounding);
    size_t count() const { return pending.size(); }
    void erase(size_t first,size_t end);
    void finish(HWND reader);
};

const std::vector<PreviewInlineCode>& readerInlineCodes(HWND reader);
void clearPreviewInlineCodes(HWND reader);
bool hasPreviewCodeAppearance(HWND reader);

// The header and body share one box. Coordinates are native reader-client
// coordinates; the rectangle is not clipped to the visible viewport.
RECT previewCodeHeaderRect(HWND reader,const PreviewCodeBlock& block);
RECT previewCodeBoxRect(HWND reader,const PreviewCodeBlock& block);
void paintPreviewCodeBackdrops(HWND reader,HDC dc);
