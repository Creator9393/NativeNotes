#define UNICODE
#define _UNICODE
#include "AppState.h"
#include "MarkdownPreviewInternal.h"
#include "PreviewImages.h"
#include "PreviewTheme.h"
#include <algorithm>

std::vector<int> tableColumnEdges(const std::vector<std::vector<std::wstring>>& rows,int availablePixels,int dpi) {
    if(rows.empty()) return {};
    const size_t count=rows.front().size();
    const int minimum=MulDiv(72,dpi,96), padding=MulDiv(32,dpi,96);
    std::vector<int> widths(count,minimum), floors(count,minimum);
    HDC dc=GetDC(preview);
    HFONT font=createPreviewFont(PreviewFont::Document,MulDiv(editorFontSize,dpi,72));
    HGDIOBJ previous=SelectObject(dc,font);
    for(const auto& row:rows) for(size_t i=0;i<count && i<row.size();++i) {
        auto shown=displayedCell(row[i]);
        SIZE size{};
        GetTextExtentPoint32W(dc,shown.c_str(),static_cast<int>(shown.size()),&size);
        // RichEdit uses a fallback font for Hangul, which can be wider than the measuring font.
        int wideCount=0;
        for(wchar_t ch:shown) if((ch>=0xAC00 && ch<=0xD7A3) || (ch>=0x2E80 && ch<=0x9FFF)) ++wideCount;
        if(wideCount) {
            auto narrow=shown;
            narrow.erase(std::remove_if(narrow.begin(),narrow.end(),[](wchar_t ch) {
                return (ch>=0xAC00 && ch<=0xD7A3) || (ch>=0x2E80 && ch<=0x9FFF);
            }),narrow.end());
            SIZE narrowSize{};
            GetTextExtentPoint32W(dc,narrow.c_str(),static_cast<int>(narrow.size()),&narrowSize);
            size.cx=max(size.cx,narrowSize.cx+wideCount*MulDiv(editorFontSize,dpi,72));
        }
        widths[i]=max(widths[i],min(MulDiv(360,dpi,96),size.cx+padding));
        if(size.cx+padding<=MulDiv(130,dpi,96)) floors[i]=max(floors[i],size.cx+padding);
    }
    SelectObject(dc,previous); DeleteObject(font); ReleaseDC(preview,dc);
    int total=0; for(int width:widths) total+=width;
    int floorTotal=0; for(int floor:floors) floorTotal+=floor;
    if(floorTotal>availablePixels) { std::fill(floors.begin(),floors.end(),minimum); floorTotal=minimum*static_cast<int>(count); }
    int limit=max(floorTotal,availablePixels);
    if(total>limit) {
        int flexible=total-floorTotal;
        int excess=total-limit;
        if(flexible>0) for(size_t i=0;i<count;++i) {
            int room=widths[i]-floors[i];
            widths[i]-=min(room,(excess*room+flexible-1)/flexible);
        }
    }
    std::vector<int> edges; edges.reserve(count);
    int cumulative=0;
    for(int width:widths) { cumulative+=MulDiv(width,1440,dpi); edges.push_back(cumulative); }
    return edges;
}
void rtfTableRow(std::string& out,const std::vector<std::wstring>& cells,bool header,const std::vector<int>& edges,PreviewImageBuilder* images,
                 PreviewInlineCodeBuilder* inlineCodes) {
    out+="\\trowd\\trgaph80\\trleft0";
    for(size_t i=0;i<cells.size();++i) {
        if(header) out+="\\clcbpat"+rtfColorNumber(PreviewRtfColor::Code);
        out+="\\clbrdrb\\brdrs\\brdrw10\\brdrcf"+rtfColorNumber(PreviewRtfColor::Border)+"\\cellx"+std::to_string(edges[i]);
    }
    for(size_t i=0;i<cells.size();++i) {
        out+="\\pard\\intbl\\cf"+rtfColorNumber(PreviewRtfColor::Text)+" ";
        if(header) out+="\\b ";
        int width=images && i<edges.size()?max(1,MulDiv(edges[i]-(i?edges[i-1]:0),images->dpi(),1440)-16):0;
        rtfInline(out,cells[i],true,images,width,inlineCodes,header?previewCodeBackground():CLR_INVALID,!header);
        if(header) out+="\\b0 ";
        out+="\\cell ";
    }
    out+="\\row ";
}
