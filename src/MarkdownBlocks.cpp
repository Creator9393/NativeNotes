#define UNICODE
#define _UNICODE
#include "MarkdownBlocks.h"
#include <cwchar>
#include <utility>

namespace {
size_t orderedPrefix(const std::wstring& line) {
    size_t digits=0; while(digits<line.size() && line[digits]>=L'0' && line[digits]<=L'9') ++digits;
    return digits && digits+1<line.size() && line[digits]==L'.' && line[digits+1]==L' '?digits+2:0;
}
struct QuotePrefix { size_t content{}; int depth{}; };
QuotePrefix quotePrefix(const std::wstring& line) {
    auto marker=line.find_first_not_of(L' ');
    if(marker>3 || marker>=line.size() || line[marker]!=L'>') return {};
    QuotePrefix result{};
    while(marker<line.size() && line[marker]==L'>') {
        ++result.depth;
        ++marker;
        if(marker<line.size() && (line[marker]==L' ' || line[marker]==L'\t')) ++marker;
    }
    result.content=marker;
    return result;
}
struct CalloutMarker { MarkdownCallout kind=MarkdownCallout::None; size_t title{}; };
CalloutMarker calloutAt(const std::wstring& line,size_t start) {
    if(line.compare(start,2,L"[!")!=0) return {};
    auto close=line.find(L']',start+2);
    if(close==std::wstring::npos) return {};
    auto name=line.substr(start+2,close-start-2);
    auto title=line.find_first_not_of(L" \t",close+1);
    if(title==std::wstring::npos) title=line.size();
    if(_wcsicmp(name.c_str(),L"note")==0) return {MarkdownCallout::Note,title};
    if(_wcsicmp(name.c_str(),L"tip")==0) return {MarkdownCallout::Tip,title};
    if(_wcsicmp(name.c_str(),L"warning")==0) return {MarkdownCallout::Warning,title};
    if(_wcsicmp(name.c_str(),L"important")==0) return {MarkdownCallout::Important,title};
    if(_wcsicmp(name.c_str(),L"caution")==0) return {MarkdownCallout::Caution,title};
    return {};
}
std::wstring trimCell(std::wstring value) {
    auto first=value.find_first_not_of(L" \t");
    if(first==std::wstring::npos) return {};
    auto last=value.find_last_not_of(L" \t");
    return value.substr(first,last-first+1);
}
}

MarkdownSourceLine markdownSourceLine(const std::wstring& source,size_t start) {
    auto end=source.find(L'\n',start);
    if(end==std::wstring::npos) end=source.size();
    auto text=source.substr(start,end-start);
    if(!text.empty() && text.back()==L'\r') text.pop_back();
    return {start,end,end+1,std::move(text)};
}
MarkdownListLine markdownListLine(const std::wstring& line) {
    MarkdownListLine item{};
    while(item.marker<line.size() && (line[item.marker]==L' ' || line[item.marker]==L'\t')) {
        item.indent+=line[item.marker]==L'\t'?4:1; ++item.marker;
    }
    size_t ordered=orderedPrefix(line.substr(item.marker));
    size_t at=item.marker+ordered;
    if(line.compare(at,3,L"- [")==0 && line.size()>=at+6 && line[at+4]==L']' && line[at+5]==L' ') {
        item.valid=item.checkbox=true; item.checkboxAt=at; item.content=at+6;
    } else if(ordered) {
        item.valid=true; item.content=at;
    } else if(at+1<line.size() && (line[at]==L'-' || line[at]==L'+' || line[at]==L'*' || line[at]==L'•') && line[at+1]==L' ') {
        item.valid=item.unordered=true; item.content=at+2;
    }
    return item;
}

std::vector<std::wstring> tableCells(const std::wstring& line) {
    std::vector<std::wstring> cells; std::wstring cell;
    size_t i=0, end=line.size();
    if(i<end && line[i]==L'|') ++i;
    if(end>i && line[end-1]==L'|' && (end<2 || line[end-2]!=L'\\')) --end;
    for(;i<end;++i) {
        if(line[i]==L'\\' && i+1<end && line[i+1]==L'|') { cell+=L'|'; ++i; }
        else if(line[i]==L'|') { cells.push_back(trimCell(cell)); cell.clear(); }
        else cell+=line[i];
    }
    cells.push_back(trimCell(cell));
    return cells;
}
bool tableDivider(const std::wstring& line,size_t columns) {
    auto cells=tableCells(line);
    if(columns<2 || columns>63 || cells.size()!=columns) return false;
    for(auto& cell:cells) {
        size_t start=(!cell.empty() && cell.front()==L':')?1:0;
        size_t end=cell.size()>(start) && cell.back()==L':'?cell.size()-1:cell.size();
        if(end-start<3) return false;
        for(size_t i=start;i<end;++i) if(cell[i]!=L'-') return false;
    }
    return true;
}
CodeFence openingFence(const std::wstring& line) {
    size_t indent=0;
    while(indent<line.size() && indent<4 && line[indent]==L' ') ++indent;
    if(indent>3 || indent>=line.size() || (line[indent]!=L'`' && line[indent]!=L'~')) return {};
    size_t end=indent;
    while(end<line.size() && line[end]==line[indent]) ++end;
    if(end-indent<3 || (line[indent]==L'`' && line.find(L'`',end)!=std::wstring::npos)) return {};
    return {line[indent],end-indent,indent};
}
bool closingFence(const std::wstring& line,const CodeFence& fence) {
    size_t indent=0;
    while(indent<line.size() && indent<4 && line[indent]==L' ') ++indent;
    if(indent>3 || indent>=line.size() || line[indent]!=fence.marker) return false;
    size_t end=indent;
    while(end<line.size() && line[end]==fence.marker) ++end;
    if(end-indent<fence.length) return false;
    return line.find_first_not_of(L" \t",end)==std::wstring::npos;
}
bool indentedCodeLine(const std::wstring& line) {
    return line.size()>=4 && line.compare(0,4,L"    ")==0;
}
bool markdownTagCodeLine(const std::wstring& line,CodeFence& fence) {
    if(fence.marker) {
        if(closingFence(line,fence)) fence={};
        return true;
    }
    fence=openingFence(line);
    return fence.marker!=0;
}

void MarkdownBlockParser::resetListContext() {
    previousParagraph=false; listContext=false; listIndents.clear();
}
bool MarkdownBlockParser::next(ParsedMarkdownBlock& block) {
    if(at>source.size()) return false;
    block.source=at;
    auto line=markdownSourceLine(source,at);
    auto& text=line.text;
    if(afterHeading && text.find_first_not_of(L" \t")==std::wstring::npos) {
        // Preserve a source checkpoint for the skipped heading spacing,
        // including a blank final line. The importer uses these boundaries.
        block.content=MarkdownSkippedBlock{}; at=line.next; return true;
    }
    afterHeading=false;
    if(auto fence=openingFence(text);fence.marker) {
        MarkdownCodeBlock code; code.fenced=true; code.info=text.substr(fence.indent+fence.length);
        size_t next=line.next;
        while(next<source.size()) {
            const auto body=markdownSourceLine(source,next);
            if(closingFence(body.text,fence)) { next=body.next; break; }
            size_t remove=0;
            while(remove<fence.indent && remove<body.text.size() && body.text[remove]==L' ') ++remove;
            code.lines.push_back(body.text.substr(remove));
            code.trailingNewline=body.end<source.size(); next=body.next;
        }
        block.content=std::move(code); resetListContext(); at=next; return true;
    }
    auto list=markdownListLine(text);
    if(indentedCodeLine(text) && !previousParagraph && !(listContext && list.valid)) {
        MarkdownCodeBlock code;
        size_t next=at,blanks=0;
        while(next<=source.size()) {
            const auto body=markdownSourceLine(source,next);
            if(body.text.find_first_not_of(L" \t")==std::wstring::npos) ++blanks;
            else if(indentedCodeLine(body.text)) {
                code.lines.insert(code.lines.end(),blanks,L""); blanks=0;
                code.lines.push_back(body.text.substr(4));
                code.trailingNewline=body.end<source.size();
            } else break;
            next=body.next;
        }
        block.content=std::move(code); resetListContext(); at=next; return true;
    }
    if(auto prefix=quotePrefix(text);prefix.depth) {
        const auto callout=calloutAt(text,prefix.content);
        MarkdownQuoteBlock quote; quote.depth=prefix.depth; quote.callout=callout.kind;
        size_t next=at;
        CodeFence quotedFence;
        for(bool first=true;next<=source.size();first=false) {
            const auto row=markdownSourceLine(source,next);
            const auto marker=quotePrefix(row.text);
            if(marker.depth!=quote.depth || (!first && calloutAt(row.text,marker.content).kind!=MarkdownCallout::None)) break;
            const bool title=first && quote.callout!=MarkdownCallout::None;
            const size_t content=title?callout.title:marker.content;
            const bool code=!title && markdownTagCodeLine(row.text.substr(content),quotedFence);
            quote.lines.push_back({next,next+content,next+row.text.size(),title,code});
            next=row.next;
        }
        block.content=std::move(quote); resetListContext(); at=next; return true;
    }
    if(text.find(L'|')!=std::wstring::npos && line.end<source.size()) {
        auto columns=tableCells(text);
        const auto divider=markdownSourceLine(source,line.next);
        if(tableDivider(divider.text,columns.size())) {
            MarkdownTableBlock table; table.rows.push_back(std::move(columns)); table.rowStarts.push_back(at);
            size_t next=divider.next;
            while(next<=source.size()) {
                const auto row=markdownSourceLine(source,next);
                auto cells=tableCells(row.text);
                if(row.text.find(L'|')==std::wstring::npos || cells.size()!=table.rows.front().size()) break;
                table.rows.push_back(std::move(cells)); table.rowStarts.push_back(next);
                next=row.next;
            }
            block.content=std::move(table); resetListContext(); at=next; return true;
        }
    }
    auto heading=markdownHeading(text);
    if(list.valid) {
        while(!listIndents.empty() && list.indent<listIndents.back()) listIndents.pop_back();
        if(listIndents.empty() || list.indent>listIndents.back()) listIndents.push_back(list.indent);
    }
    auto depth=list.valid?listIndents.size()-1:0;
    previousParagraph=!text.empty() && heading.level==0 && !list.valid;
    if(list.valid) listContext=true;
    else if(!text.empty()) { listContext=false; listIndents.clear(); }
    afterHeading=heading.level!=0;
    block.content=MarkdownTextBlock{std::move(text),std::move(heading),list,depth}; at=line.next;
    return true;
}
