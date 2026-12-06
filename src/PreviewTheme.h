#pragma once
#include "CodeHighlight.h"
#include "ThemePalette.h"

// RTF's indexed color table is part of the reader format. Keep the existing
// order, including the shared syntax colors, in the Theme layer.
enum class PreviewRtfColor : int {
    Text=1, Heading, Code, BrokenLink, QuoteFill, QuoteEdge, TagInk, TagFill, Border, Link,
    NoteInk, NoteFill, TipInk, TipFill, WarningInk, WarningFill,
    CodeText, CodeKeyword, CodeString, CodeNumber, CodeComment, CodeFunction, CodeProperty, InlineCode,
    BoldText, Count
};
inline constexpr int firstPreviewCodeRtfColor=static_cast<int>(PreviewRtfColor::CodeText);
inline constexpr int previewInlineRtfColor=static_cast<int>(PreviewRtfColor::InlineCode);
inline constexpr int previewHeadingSpaceBefore=160;
inline std::string rtfColorNumber(PreviewRtfColor color) { return std::to_string(static_cast<int>(color)); }
COLORREF previewRtfColor(PreviewRtfColor color);
std::string previewRtfHeader(int fontSize);
int previewHeadingHalfPoints(int fontSize,size_t level);
COLORREF previewBodyBackground();
COLORREF previewCodeBackground();
COLORREF previewInlineCodeBackground();
COLORREF previewCodeInk(CodeToken token);
COLORREF previewSearchBackground();
COLORREF previewTableGuideInk();
COLORREF previewFocusScrollbarBackground();
COLORREF previewFocusScrollbarInk();

enum class PreviewFont { Document, Label };
HFONT createPreviewFont(PreviewFont role,int pixelHeight);
HFONT previewImageLabelFont();
