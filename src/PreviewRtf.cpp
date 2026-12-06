#define UNICODE
#define _UNICODE
#include "PreviewRtf.h"
#include "MarkdownBlocks.h"
#include "MarkdownPreviewInternal.h"
#include "MarkdownTags.h"
#include "PreviewTheme.h"
#include "PreviewNative.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "Documents.h"
#include "../resources/PreviewStrings.h"
#include <algorithm>

namespace {
struct CalloutPaint { UINT label{}; PreviewRtfColor ink{},fill{}; };
CalloutPaint calloutPaint(MarkdownCallout kind) {
    using C=PreviewRtfColor;
    switch(kind) {
    case MarkdownCallout::Note: return {IDS_CALLOUT_NOTE,C::NoteInk,C::NoteFill};
    case MarkdownCallout::Tip: return {IDS_CALLOUT_TIP,C::TipInk,C::TipFill};
    case MarkdownCallout::Warning: return {IDS_CALLOUT_WARNING,C::WarningInk,C::WarningFill};
    case MarkdownCallout::Important: return {IDS_CALLOUT_IMPORTANT,C::NoteInk,C::NoteFill};
    case MarkdownCallout::Caution: return {IDS_CALLOUT_CAUTION,C::WarningInk,C::WarningFill};
    default: return {0,dark?C::Heading:C::QuoteEdge,C::QuoteFill};
    }
}

class Composer {
    HWND reader;
    const Document& document;
    const std::wstring& source;
    const std::vector<size_t>& anchorLines;
    int fontSize;
    PreviewRtfDocument& result;
    size_t previousWide{},previousByte{},tableIndex{};
    RECT imageArea{};

    size_t byteAtLine(size_t start) {
        if(start>=previousWide) previousByte+=utf8(source.substr(previousWide,start-previousWide)).size();
        else previousByte=utf8(source.substr(0,start)).size();
        previousWide=start;
        return previousByte;
    }
    int codeWidth() const {
        RECT area{}; GetClientRect(reader,&area);
        return MulDiv(max(120,area.right-area.left-48),1440,previewDpi(reader));
    }
    void renderLine(const std::wstring& line,size_t sourceStart,bool tagsEnabled=true,int imageWidth=0,COLORREF surrounding=CLR_INVALID,bool tintBold=true) {
        if(!anchorLines.empty() && std::binary_search(anchorLines.begin(),anchorLines.end(),byteAtLine(sourceStart)))
            rtfBlockInline(result.rtf,line,tagsEnabled,&result.images,imageWidth,&result.inlineCodes,surrounding,tintBold);
        else rtfInline(result.rtf,line,tagsEnabled,&result.images,imageWidth,&result.inlineCodes,surrounding,tintBold);
    }
    void collectActions(const std::wstring& line,size_t sourceStart,bool quoted=false) {
        const auto sourceByte=byteAtLine(sourceStart);
        for(auto& tag:markdownTags(line)) result.tags.push_back(std::move(tag.name));
        const auto list=quoted?MarkdownListLine{}:markdownListLine(line);
        if(list.checkbox) result.actions.push_back({line[list.checkboxAt+3]==L' '?L"☐":L"☑",L"",sourceByte+list.checkboxAt+3,true});
        for(size_t i=0;i<line.size();) {
            std::wstring label,target;
            if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end; continue; }
            if(auto image=parseMarkdownImageSpan(line,i);image.end!=i) {
                result.actions.push_back({result.images.canRender(image)?std::wstring(1,L'\ufffc'):line.substr(i,image.end-i),
                                          L"",0,false,false,false,false,true});
                i=image.end; continue;
            }
            const auto linkStart=i;
            auto span=parseWikiSpan(line,i);
            bool wiki=span.end!=i;
            if(wiki) {
                if(span.literal && span.end-i>3 && line.compare(i,3,L"![[")==0)
                    result.actions.push_back({line.substr(i,span.end-i),L"",0,false,false,false,false,true});
                i=span.end;
                if(span.literal) continue;
                label=std::move(span.label); target=std::move(span.target);
                if(label.empty() && target.empty()) continue;
            } else if(auto link=parseMarkdownInlineLink(line,i);link.end!=i) {
                label=std::move(link.label); target=std::move(link.target); i=link.end;
            }
            if(label.empty() && target.empty()) { ++i; continue; }
            auto link=resolveNoteLink(target,wiki);
            auto reference=wiki?parseWikiTarget(target):WikiTarget{};
            result.actions.push_back({label,link.path,sourceByte+utf8(line.substr(0,linkStart)).size(),
                false,link.internal,link.broken,wiki,false,std::move(reference.heading),std::move(reference.block)});
        }
    }
    PreviewRtfCheckpoint& checkpoint(size_t sourceStart) {
        result.checkpoints.push_back({result.rtf.size(),sourceStart,result.actions.size(),result.tags.size(),result.tables.size(),result.headings.size()});
        auto& block=result.checkpoints.back();
        block.images=result.images.count(); block.codes=result.codes.count(); block.inlineCodes=result.inlineCodes.count();
        return block;
    }
    void appendQuote(const MarkdownQuoteBlock& quote,PreviewRtfCheckpoint& block) {
        auto& out=result.rtf;
        const auto callout=calloutPaint(quote.callout);
        block.kind=callout.label?"callout":quote.depth>1?"nested-quote":"quote";
        const auto fill=rtfColorNumber(callout.fill),ink=rtfColorNumber(callout.ink);
        const auto quoteBackground=previewRtfColor(callout.fill);
        const auto indent=300*min(quote.depth-1,12);
        const auto width=max(600,codeWidth()-indent);
        // Borderless cells still display RichEdit's gray table guides. Paint those edges in the fill color.
        out+="\\trowd\\trgaph120\\trleft"+std::to_string(indent)+
             "\\clbrdrt\\brdrs\\brdrw10\\brdrcf"+fill+"\\clbrdrb\\brdrs\\brdrw10\\brdrcf"+
             fill+"\\clbrdrr\\brdrs\\brdrw10\\brdrcf"+fill+"\\clbrdrl\\brdrs\\brdrw48\\brdrcf"+ink;
        if(!dark) out+="\\clcbpat"+fill;
        out+="\\cellx"+std::to_string(indent+width)+"\\pard\\intbl\\sb70\\sa70 ";
        // RichEdit forces light ink in dark shaded cells. Use run backgrounds so native link colors survive.
        if(dark) out+="\\tx"+std::to_string(max(120,width-300))+"{\\highlight"+fill+" ";
        const int imageWidth=max(1,MulDiv(width,result.images.dpi(),1440)-24);
        for(size_t i=0;i<quote.lines.size();++i) {
            const auto& line=quote.lines[i];
            if(i) out+=dark?"\\tab\\line ":"\\line ";
            auto text=source.substr(line.content,line.end-line.content);
            if(line.title) {
                const auto label=wikiUiText(callout.label);
                // Reserve the generated header in metadata order so it
                // isn't mistaken for a link or other action in the body.
                result.actions.push_back({label,L"",0,false,false,false,false,true});
                out+="{\\b\\cf"+ink+" ";
                rtfText(out,label);
                out+='}';
                if(!text.empty()) {
                    out+=dark?"\\tab\\line ":"\\line ";
                    out+="{\\b\\cf"+ink+" ";
                    collectActions(text,line.content,true);
                    renderLine(text,line.source,true,imageWidth,quoteBackground,false);
                    out+='}';
                }
                continue;
            }
            if(!line.code) collectActions(text,line.content,true);
            if(text.empty()) out+=' ';
            else {
                out+="{";
                if(line.code) rtfText(out,text);
                else renderLine(text,line.source,true,imageWidth,quoteBackground);
                out+='}';
            }
        }
        if(dark) out+="\\tab }";
        out+="\\cell\\row ";
    }
    void appendTable(const MarkdownTableBlock& parsed,PreviewRtfCheckpoint& block) {
        block.kind="table";
        const auto& rows=parsed.rows;
        for(auto start:parsed.rowStarts) collectActions(markdownSourceLine(source,start).text,start);
        RECT area{}; GetClientRect(reader,&area);
        const auto dpi=previewDpi(reader);
        auto edges=tableColumnEdges(rows,max(1,area.right-area.left-40),dpi);
        if(tableIndex<document.tableEdges.size() && document.tableEdges[tableIndex].size()==edges.size()) edges=document.tableEdges[tableIndex];
        PendingPreviewTable table{{},0,edges,tableIndex++,0,dpi,rows.size(),0};
        for(size_t rowIndex=0;rowIndex<rows.size();++rowIndex) {
            const auto& row=rows[rowIndex];
            auto lastRow=table.cells.size();
            for(size_t column=0;column<row.size();++column) {
                auto label=displayedCell(row[column],true,&result.images);
                if(label.empty()) continue;
                if(table.cells.empty()) { table.firstColumn=static_cast<int>(column); table.firstRow=rowIndex; }
                table.cells.push_back(std::move(label));
            }
            if(table.cells.size()>lastRow) table.lastRow=lastRow;
        }
        if(!table.cells.empty()) result.tables.push_back(std::move(table));
        for(size_t i=0;i<rows.size();++i) rtfTableRow(result.rtf,rows[i],i==0,edges,&result.images,&result.inlineCodes);
    }
    void appendText(const MarkdownTextBlock& text,size_t start,PreviewRtfCheckpoint& block) {
        const auto& line=text.line;
        const auto& heading=text.heading;
        const auto& list=text.list;
        auto& out=result.rtf;
        collectActions(line,start);
        const auto indent=360+list.indent*180;
        const int listImageWidth=max(1,imageArea.right-52-MulDiv(indent,result.images.dpi(),1440));
        if(heading.level) {
            block.kind="heading";
            auto font=previewHeadingHalfPoints(fontSize,heading.level);
            result.headings.push_back(byteAtLine(start));
            out+="\\pard\\sb"+std::to_string(previewHeadingSpaceBefore)+"\\sa100{\\cf"+
                 rtfColorNumber(PreviewRtfColor::Heading)+"\\b\\fs"+std::to_string(font)+" ";
            renderLine(heading.text,start,false,0,CLR_INVALID,false); out+="}\\par ";
        } else if(list.valid) {
            // Task, ordered and unordered list paragraphs share the native
            // indent, first-line hang and trailing paragraph spacing.
            out+="\\pard\\li"+std::to_string(indent)+"\\fi-240\\sa60 ";
            if(list.checkbox) {
                block.kind="task";
                const auto checkAt=list.checkboxAt;
                if(checkAt>list.marker) rtfText(out,line.substr(list.marker,checkAt-list.marker));
                rtfText(out,line[checkAt+3]==L' '?L"☐  ":L"☑  ");
            } else if(list.unordered) {
                const wchar_t* bullets[]={L"•  ",L"◦  ",L"▪  "};
                rtfText(out,bullets[text.bulletDepth%3]);
            } else rtfText(out,line.substr(list.marker,list.content-list.marker));
            renderLine(line.substr(list.content),start,true,listImageWidth); out+="\\par ";
        } else {
            out+="\\pard\\sa100 "; renderLine(line,start); out+="\\par ";
        }
    }
public:
    Composer(HWND reader,const Document& document,const std::wstring& source,const std::vector<size_t>& anchors,
             int fontSize,PreviewRtfDocument& result)
        :reader(reader),document(document),source(source),anchorLines(anchors),fontSize(fontSize),result(result) {}
    void compose() {
        result.rtf=previewRtfHeader(fontSize);
        GetClientRect(reader,&imageArea);
        MarkdownBlockParser parser(source);
        ParsedMarkdownBlock parsed;
        while(parser.next(parsed)) {
            auto& block=checkpoint(parsed.source);
            if(auto code=std::get_if<MarkdownCodeBlock>(&parsed.content)) {
                block.kind=code->fenced?"fenced-code":"indented-code";
                result.codes.append(result.rtf,code->lines,code->trailingNewline,codeFenceLanguage(code->info),codeWidth());
            } else if(auto quote=std::get_if<MarkdownQuoteBlock>(&parsed.content)) appendQuote(*quote,block);
            else if(auto table=std::get_if<MarkdownTableBlock>(&parsed.content)) appendTable(*table,block);
            else if(auto text=std::get_if<MarkdownTextBlock>(&parsed.content)) appendText(*text,parsed.source,block);
        }
        checkpoint(source.size());
        finishPreviewRtf(result.rtf);
    }
};
}

PreviewRtfDocument composePreviewRtf(HWND reader,const Document& document,const std::wstring& source,
                                    const std::vector<size_t>& anchorLines,int fontSize,int zoomNumerator,int zoomDenominator) {
    PreviewRtfDocument result(reader,document.path,fontSize,zoomNumerator,zoomDenominator);
    Composer(reader,document,source,anchorLines,fontSize,result).compose();
    return result;
}
