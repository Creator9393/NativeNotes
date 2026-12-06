#define UNICODE
#define _UNICODE
#include "PreviewImport.h"
#include "PreviewTableResize.h"
#include "PreviewTheme.h"
#include "NoteLinks.h"
#include "../resources/PreviewStrings.h"

namespace {
DWORD CALLBACK streamRead(DWORD_PTR cookie,LPBYTE buffer,LONG requested,LONG* copied) {
    auto* stream=reinterpret_cast<PreviewStream*>(cookie);
    size_t available=stream->text->size()-stream->offset;
    size_t count=available<static_cast<size_t>(requested)?available:static_cast<size_t>(requested);
    if(count) memcpy(buffer,stream->text->data()+stream->offset,count);
    stream->offset+=count; *copied=static_cast<LONG>(count); return 0;
}
DWORD streamRtf(HWND reader,const std::string& rtf) {
    SetWindowTextW(reader,L"");
    PreviewStream state{&rtf,0};
    EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&state),0,streamRead};
    SendMessageW(reader,EM_STREAMIN,SF_RTF,reinterpret_cast<LPARAM>(&stream));
    return stream.dwError;
}
void discardRecoveredMetadata(PreviewRtfDocument& rendered) {
    const auto& blocks=rendered.checkpoints;
    auto erase=[](auto& items,size_t from,size_t end) { items.erase(items.begin()+from,items.begin()+end); };
    for(auto i=blocks.size()-1;i>0;--i) if(blocks[i-1].raw) {
        const auto& first=blocks[i-1];
        const auto& last=blocks[i];
        erase(rendered.actions,first.actions,last.actions);
        erase(rendered.tags,first.tags,last.tags);
        erase(rendered.tables,first.tables,last.tables);
        erase(rendered.headings,first.headings,last.headings);
        rendered.images.erase(first.images,last.images);
        rendered.codes.erase(first.codes,last.codes);
        rendered.inlineCodes.erase(first.inlineCodes,last.inlineCodes);
    }
}
void showRawFallback(HWND reader,const std::wstring& source) {
    // Keep the note readable even if the native RTF importer rejects it.
    SetWindowTextW(reader,source.c_str());
    CHARRANGE all{0,-1}; SendMessageW(reader,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&all));
    CHARFORMAT2W text{}; text.cbSize=sizeof(text); text.dwMask=CFM_COLOR;
    text.crTextColor=previewRtfColor(PreviewRtfColor::Text);
    SendMessageW(reader,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&text));
    CHARRANGE start{}; SendMessageW(reader,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&start));
}
}

PreviewImportResult importPreviewRtf(HWND reader,const std::wstring& source,PreviewRtfDocument& rendered,
                                     const std::filesystem::path& session,int fontSize,int zoomNumerator,int zoomDenominator,
                                     int& baseFontSize,std::wstring& warning) {
    SendMessageW(reader,EM_SETBKGNDCOLOR,0,previewBodyBackground());
    SendMessageW(reader,EM_SETREADONLY,FALSE,0);
    SendMessageW(reader,EM_EXLIMITTEXT,0,0x7ffffffe);
    SendMessageW(reader,EM_SETZOOM,0,0);
    auto stream=[&](const std::string& rtf) { return streamRtf(reader,rtf); };
    auto log=[&](const char* stage,PreviewFailure failure) { logPreviewFailure(session,source,stage,failure); };
    auto retryWarning=[&](DWORD error) {
        log("rtf-retry",{0,0,"document",error}); warning=wikiUiText(IDS_PREVIEW_RETRY_WARNING);
    };
    PreviewImportResult result;
    // RichEdit can reject a transient import or one malformed native row.
    // Preserve the retry and per-block recovery paths (and their logs).
    if(auto firstError=stream(rendered.rtf)) {
        auto retryError=stream(rendered.rtf);
        if(!retryError) retryWarning(firstError);
        else {
            size_t firstLine=0;
            result.emergency=!recoverPreviewRtf(reader,rendered.rtf,source,rendered.checkpoints,retryError,stream,log,result.rawRanges,firstLine);
            if(result.emergency) {
                log("rtf-unavailable",{0,0,"document",retryError});
                warning=wikiUiText(IDS_PREVIEW_IMPORT_WARNING);
            } else if(!firstLine) retryWarning(retryError);
            else {
                wchar_t message[160]{};
                swprintf_s(message,wikiUiText(IDS_PREVIEW_BLOCK_WARNING).c_str(),firstLine);
                warning=message;
                discardRecoveredMetadata(rendered);
            }
        }
    }
    baseFontSize=fontSize;
    if(result.emergency) showRawFallback(reader,source);
    SendMessageW(reader,EM_EMPTYUNDOBUFFER,0,0);
    SendMessageW(reader,EM_SETREADONLY,TRUE,0);
    SendMessageW(reader,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(20,20));
    if(zoomNumerator>0 && zoomDenominator>0) SendMessageW(reader,EM_SETZOOM,zoomNumerator,zoomDenominator);
    return result;
}

void bindPreviewMetadata(HWND reader,PreviewRtfDocument& rendered,const PreviewImportResult& imported,
                          std::vector<PreviewAction>& actions,std::vector<PreviewTable>& tables) {
    auto raw=rendered.images.count() || rendered.codes.count()?nativePreviewRawText(reader):std::wstring{};
    rendered.codes.finish(raw);
    rendered.inlineCodes.finish(reader);
    rendered.images.finish(reader,raw);
    // Native offsets aren't known until streaming completes. Keep the
    // same exclusions for literal code, object placeholders and raw blocks.
    auto findStyled=[&](const std::wstring& label,LONG from) {
        for(;;) {
            CHARRANGE found{-1,-1};
            if(label.find(L'\ufffc')!=std::wstring::npos) {
                auto at=raw.find(label,static_cast<size_t>(max(0L,from)));
                if(at!=std::wstring::npos) found={static_cast<LONG>(at),static_cast<LONG>(at+label.size())};
            } else found=findPreviewText(reader,label,from);
            if(found.cpMin<0) return found;
            if(auto end=previewCodeEndAt(reader,found);end>=0) { from=end; continue; }
            auto range=std::find_if(imported.rawRanges.begin(),imported.rawRanges.end(),[&](const auto& span) {
                return found.cpMin<span.cpMax && found.cpMax>span.cpMin;
            });
            if(range==imported.rawRanges.end()) return found;
            from=range->cpMax;
        }
    };
    LONG tableSearchFrom=0;
    for(const auto& table:rendered.tables) {
        auto search=tableSearchFrom;
        PreviewTable bound{{},{},table.edges,table.index,table.firstColumn,table.dpi,{},table.rowCount,table.firstRow};
        for(size_t i=0;i<table.cells.size();++i) {
            auto match=findStyled(table.cells[i],search);
            while(match.cpMin>=0 && !i && !previewNativeRow(reader,match.cpMin,table.edges.size()))
                match=findStyled(table.cells[i],match.cpMax);
            if(match.cpMin<0) { search=tableSearchFrom; break; }
            if(!i) bound.first=match;
            bound.last=match;
            if(i>=table.lastRow) bound.lastRowPositions.push_back(match.cpMax-1);
            search=match.cpMax;
        }
        if(search>tableSearchFrom) { tables.push_back(std::move(bound)); tableSearchFrom=search; }
    }
    LONG searchFrom=0;
    for(const auto& action:rendered.actions) {
        auto found=findStyled(action.label,searchFrom);
        if(found.cpMin<0) continue;
        if(!action.literal) actions.push_back({found,action.sourceByte,action.checkbox,action.url,action.internal,action.broken,action.wiki,action.heading,action.block});
        searchFrom=found.cpMax;
    }
}
