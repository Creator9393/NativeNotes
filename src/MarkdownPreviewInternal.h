#pragma once
#include "MarkdownPreview.h"
#include "WikiLink.h"
#include "MarkdownBlocks.h"

extern size_t hoveredWiki;

void rtfText(std::string& out,const std::wstring& text);
InternalLink resolveNoteLink(const std::wstring& target,bool wiki=false);

class PreviewImageBuilder;
class PreviewInlineCodeBuilder;
void rtfInline(std::string& out,const std::wstring& line,bool tagsEnabled=true,PreviewImageBuilder* images=nullptr,int imageWidth=0,
               PreviewInlineCodeBuilder* inlineCodes=nullptr,COLORREF surrounding=CLR_INVALID,bool tintBold=true);
void rtfBlockInline(std::string& out,const std::wstring& line,bool tagsEnabled=true,PreviewImageBuilder* images=nullptr,int imageWidth=0,
                    PreviewInlineCodeBuilder* inlineCodes=nullptr,COLORREF surrounding=CLR_INVALID,bool tintBold=true);
struct MarkdownInlineLink { size_t end; std::wstring label,target; };
MarkdownInlineLink parseMarkdownInlineLink(const std::wstring& line,size_t start);

std::wstring displayedCell(const std::wstring& cell,bool tagsEnabled=false,PreviewImageBuilder* images=nullptr);
void rtfTableRow(std::string& out,const std::vector<std::wstring>& cells,bool header,const std::vector<int>& edges,PreviewImageBuilder* images=nullptr,
                 PreviewInlineCodeBuilder* inlineCodes=nullptr);

