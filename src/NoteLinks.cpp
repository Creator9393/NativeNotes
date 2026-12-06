#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "NoteLinks.h"
#include "UiLanguage.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "Documents.h"
#include "Ids.h"
#include "FileActions.h"
#include "MarkdownPreviewInternal.h"
#include "MarkdownHeading.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "VaultSearchInternal.h"
#include "VaultIndexPolicy.h"
#include "PreviewRecovery.h"
#include "MarkdownImages.h"
#include "../resources/WikiStrings.h"
#include <algorithm>
#include <commctrl.h>
#include <climits>
#include <cwctype>
#include <map>

namespace fs=std::filesystem;
namespace {
std::wstring trimReference(std::wstring_view value) {
    auto first=value.find_first_not_of(L" \t\r\n");
    if(first==std::wstring_view::npos) return {};
    return std::wstring(value.substr(first,value.find_last_not_of(L" \t\r\n")-first+1));
}
}
WikiTarget parseWikiTarget(std::wstring_view target) {
    target=target.substr(0,target.find(L'|'));
    auto separator=target.find_first_of(L"#^");
    WikiTarget reference;
    reference.note=trimReference(target.substr(0,separator));
    if(separator!=std::wstring_view::npos) {
        auto anchor=trimReference(target.substr(separator+1));
        if(target[separator]==L'^') reference.block=std::move(anchor);
        else if(!anchor.empty() && anchor.front()==L'^') reference.block=trimReference(std::wstring_view(anchor).substr(1));
        else reference.heading=std::move(anchor);
    }
    return reference;
}
fs::path noteTargetFile(const std::wstring& target) {
    auto name=parseWikiTarget(target).note;
    if(name.empty()) return {};
    fs::path path(name);
    if(_wcsicmp(path.extension().c_str(),L".md")!=0) path+=L".md";
    return path;
}
namespace {
template<class Visitor> bool visitWikiLinks(const std::wstring& line,Visitor visitor) {
    for(size_t i=0;i<line.size();) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end; continue; }
        if(auto image=parseMarkdownImageSpan(line,i);image.end!=i) { i=image.end; continue; }
        auto span=parseWikiSpan(line,i);
        if(span.end==i) { ++i; continue; }
        if(!span.literal && !span.target.empty() && span.target.size()<=vaultMetadataCharLimit && visitor(span,i))
            return true;
        i=span.end;
    }
    return false;
}
struct QuoteContainer { size_t content{}; int depth{}; };
QuoteContainer quoteContainer(const std::wstring& line,int limit=INT_MAX) {
    QuoteContainer quote;
    while(quote.depth<limit) {
        auto at=quote.content;
        while(at<line.size() && at-quote.content<3 && line[at]==L' ') ++at;
        if(at==line.size() || line[at]!=L'>') break;
        quote.content=at+1;
        if(quote.content<line.size() && (line[quote.content]==L' ' || line[quote.content]==L'\t')) ++quote.content;
        ++quote.depth;
    }
    return quote;
}
bool listPrefix(const std::wstring& line) {
    auto first=line.find_first_not_of(L" \t");
    if(first==std::wstring::npos) return false;
    auto at=first;
    while(at<line.size() && line[at]>=L'0' && line[at]<=L'9') ++at;
    if(at!=first && at<line.size() && (line[at]==L'.' || line[at]==L')')) ++at;
    else if(at==first && (line[first]==L'-' || line[first]==L'+' || line[first]==L'*')) ++at;
    else return false;
    return at<line.size() && (line[at]==L' ' || line[at]==L'\t');
}
template<class Visitor> bool visitMarkdownLines(std::string_view text,Visitor visitor) {
    CodeFence fence;
    int fenceDepth=0,previousDepth=0,number=0;
    size_t offset=0;
    bool previousParagraph=false,listContext=false;
    while(!text.empty()) {
        auto end=text.find_first_of("\r\n");
        auto line=wideUtf8(std::string(text.substr(0,end)));
        const auto start=offset;
        const int lineNumber=number++;
        size_t consumed=text.size();
        if(end!=std::string_view::npos) {
            consumed=end+1;
            if(text[end]=='\r' && consumed<text.size() && text[consumed]=='\n') ++consumed;
        }
        text.remove_prefix(consumed); offset+=consumed;
        const auto quote=quoteContainer(line);
        if(fence.marker) {
            // A fence inside a quote ends at the quote boundary even without
            // a closing fence. A top-level fence treats '>' as literal code.
            if(quote.depth>=fenceDepth) {
                auto content=quoteContainer(line,fenceDepth).content;
                if(closingFence(line.substr(content),fence)) fence={};
                continue;
            }
            fence={}; previousParagraph=listContext=false;
        }
        if(quote.depth!=previousDepth) previousParagraph=listContext=false;
        previousDepth=quote.depth;
        auto body=line.substr(quote.content);
        if(auto opened=openingFence(body);opened.marker) {
            fence=opened; fenceDepth=quote.depth;
            previousParagraph=listContext=false; continue;
        }
        const bool list=listPrefix(body);
        const bool indented=indentedCodeLine(body) || (!body.empty() && body.front()==L'\t');
        if(indented && !previousParagraph && !(listContext && list)) continue;
        if(line.size()<=64*1024 && visitor(line,lineNumber,start)) return true;
        const bool blank=body.find_first_not_of(L" \t")==std::wstring::npos;
        previousParagraph=!blank && !list && !markdownHeading(body).level;
        if(list) listContext=true;
        else if(!blank) listContext=false;
    }
    return false;
}
bool isNote(const IndexedVaultFile& file) {
    return file.searchable && _wcsicmp(file.path.extension().c_str(),L".md")==0;
}
std::wstring key(const fs::path& path) { return pathKey(path.lexically_normal().wstring()); }
INT_PTR CALLBACK brokenNoteDialog(HWND h,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) {
        const auto* path=reinterpret_cast<const std::wstring*>(l);
        SetWindowTextW(h,wikiUiText(IDS_BROKEN_NOTE).c_str());
        auto body=wikiUiText(IDS_BROKEN_NOTE_BODY);
        if(auto token=body.find(L"%s");token!=std::wstring::npos) body.replace(token,2,*path);
        SetDlgItemTextW(h,1202,body.c_str());
        SetDlgItemTextW(h,IDOK,wikiUiText(IDS_CREATE_LINK_NOTE).c_str());
        SetDlgItemTextW(h,IDCANCEL,wikiUiText(IDS_WIKI_CANCEL).c_str());
        // Keep the same body and command IDs; measure localized controls
        // before centering instead of relying on fixed dialog units.
        const int dpi=uiLayout::dpi(h);
        auto scale=[&](int value){return uiLayout::scale(value,dpi);};
        auto font=uiLayout::defaultFont(reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0)));
        if(HDC dc=GetDC(h)) {
            const int margin=scale(16),gap=scale(10),buttonHeight=scale(30);
            int createWidth=uiLayout::buttonWidth(dc,font,wikiUiText(IDS_CREATE_LINK_NOTE).c_str(),116,dpi);
            int cancelWidth=uiLayout::buttonWidth(dc,font,wikiUiText(IDS_WIKI_CANCEL).c_str(),80,dpi);
            RECT area{}; GetClientRect(h,&area);
            int width=(std::max)(int(area.right),createWidth+cancelWidth+gap+margin*2);
            const auto measured=uiLayout::measure(dc,font,body.c_str(),width-2*margin);
            const int bodyHeight=(std::max)(scale(50),int(measured.cy)+scale(8));
            ReleaseDC(h,dc);
            const int buttonY=margin+bodyHeight+margin;
            MoveWindow(GetDlgItem(h,1202),margin,margin,width-margin*2,bodyHeight,FALSE);
            MoveWindow(GetDlgItem(h,IDOK),width-margin-cancelWidth-gap-createWidth,buttonY,createWidth,buttonHeight,FALSE);
            MoveWindow(GetDlgItem(h,IDCANCEL),width-margin-cancelWidth,buttonY,cancelWidth,buttonHeight,FALSE);
            uiLayout::sizeClient(h,width,buttonY+buttonHeight+margin,dpi);
        }
        EnableWindow(GetDlgItem(h,IDOK),!rootFolder.empty() && !path->empty());
        themeOwnedModal(h,dark,IDCANCEL);
        SetFocus(GetDlgItem(h,IDCANCEL));
        return FALSE;
    }
    if(message==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL)) {
        EndDialog(h,LOWORD(w)); return TRUE;
    }
    return paintOwnedModal(h,message,w,l,dark,0);
}
std::wstring plainBacklinkSnippet(std::wstring line,bool trimPrefix) {
    if(trimPrefix) {
        auto skipSpace=[&](size_t at){return line.find_first_not_of(L" \t",at);};
        size_t start=skipSpace(0);
        while(start<line.size() && line[start]==L'>') start=skipSpace(start+1);
        if(start<line.size()) {
            size_t marker=start;
            while(marker<line.size() && line[marker]>=L'0' && line[marker]<=L'9') ++marker;
            if(marker>start && marker+1<line.size() && line[marker]==L'.' && line[marker+1]==L' ')
                start=skipSpace(marker+2);
        }
        if(start<line.size() && start+1<line.size() && (line[start]==L'-' || line[start]==L'+' || line[start]==L'*') &&
           line[start+1]==L' ') start=skipSpace(start+2);
        if(start<line.size() && line.size()-start>=3 && line[start]==L'[' && line[start+2]==L']')
            start=skipSpace(start+3);
        line=line.substr((std::min)(start,line.size()));
    }
    auto text=displayedCell(line);
    for(const std::wstring marker:{L"![[",L"[[",L"]]"}) {
        size_t offset=0;
        while((offset=text.find(marker,offset))!=std::wstring::npos) text.erase(offset,marker.size());
    }
    size_t kept=0;
    for(auto ch:text) {
        if(ch==L'\t') ch=L' ';
        if(ch!=L' ' || !kept || text[kept-1]!=L' ') text[kept++]=ch;
    }
    text.resize(kept);
    auto first=text.find_first_not_of(L" \t");
    return first==std::wstring::npos?std::wstring{}:text.substr(first,text.find_last_not_of(L" \t")-first+1);
}
void goToEditorLine(HWND edit,int line,size_t position) {
    sci(edit,SCI_ENSUREVISIBLE,line);
    sci(edit,SCI_GOTOPOS,position);
    sci(edit,SCI_SCROLLCARET);
}
}
void appendMarkdownWikiLinks(const std::wstring& line,std::vector<std::wstring>& links) {
    if(links.size()>=vaultMetadataLimit) return;
    visitWikiLinks(line,[&](WikiSpan& span,size_t) {
        links.push_back(std::move(span.target));
        return links.size()>=vaultMetadataLimit;
    });
}
std::vector<std::wstring> markdownDocumentLinks(std::string_view text) {
    std::vector<std::wstring> result;
    visitMarkdownLines(text,[&](const std::wstring& line,int,size_t) {
        appendMarkdownWikiLinks(line,result);
        return result.size()>=vaultMetadataLimit;
    });
    return result;
}
size_t markdownBlockMarker(const std::wstring& line) {
    auto end=line.find_last_not_of(L" \t");
    if(end==std::wstring::npos) return end;
    auto marker=line.rfind(L'^',end);
    if(marker==std::wstring::npos || marker==end ||
       (marker && line[marker-1]!=L' ' && line[marker-1]!=L'\t')) return std::wstring::npos;
    for(size_t i=marker+1;i<=end;++i) {
        auto ch=line[i];
        if(!iswalnum(ch) && ch!=L'-' && ch!=L'_') return std::wstring::npos;
    }
    return marker;
}
std::vector<size_t> markdownDocumentBlockLines(std::string_view text) {
    std::vector<size_t> offsets;
    visitMarkdownLines(text,[&](const std::wstring& line,int,size_t offset) {
        if(markdownBlockMarker(line)!=std::wstring::npos) offsets.push_back(offset);
        return false;
    });
    return offsets;
}
std::wstring wikiUiText(UINT id) {
    return uiText(id);
}
std::shared_ptr<const VaultIndexSnapshot> currentVaultIndex() {
    auto index=vaultIndexSnapshot(rootFolder,false);
    return index?index:vaultIndexSnapshot(rootFolder,true);
}
namespace {
template<class F> fs::path indexedNotePathWithFallback(const VaultIndexSnapshot& index,const std::wstring& target,
                                                        const fs::path& source,F fallback) {
    auto name=noteTargetFile(target);
    if(name.empty()) return source;
    auto lookup=[&](const fs::path& path)->fs::path {
        auto found=index.files.find(key(path));
        return found!=index.files.end() && isNote(*found->second)?found->second->path:fs::path{};
    };
    if(name.is_absolute()) return lookup(name);
    if(!source.empty()) if(auto found=lookup(source.parent_path()/name);!found.empty()) return found;
    if(auto found=lookup(fs::path(index.root)/name);!found.empty()) return found;
    if(name.has_parent_path()) return {};
    return fallback(name);
}
struct CaseInsensitiveName {
    bool operator()(const std::wstring& a,const std::wstring& b) const { return _wcsicmp(a.c_str(),b.c_str())<0; }
};
}
fs::path indexedNotePath(const VaultIndexSnapshot& index,const std::wstring& target,const fs::path& source) {
    return indexedNotePathWithFallback(index,target,source,[&](const fs::path& name){
        fs::path best;
        for(const auto& item:index.files) {
            const auto& file=*item.second;
            if(isNote(file) && _wcsicmp(file.path.filename().c_str(),name.c_str())==0 &&
               (best.empty() || _wcsicmp(file.path.c_str(),best.c_str())<0)) best=file.path;
        }
        return best;
    });
}
std::vector<BacklinkRow> noteBacklinks(const VaultIndexSnapshot& index,const fs::path& note,bool* truncated) {
    if(truncated) *truncated=false;
    std::vector<BacklinkRow> rows;
    if(note.empty()) return rows;
    const auto targetPath=key(note);
    // Resolve a bare filename once via an ordered lookup. Repeated unresolved
    // links no longer trigger a full traversal of every indexed note.
    std::map<std::wstring,const fs::path*,CaseInsensitiveName> filenames;
    std::vector<const IndexedVaultFile*> sources;
    for(const auto& item:index.files) {
        const auto& file=*item.second;
        if(!isNote(file)) continue;
        auto [found,added]=filenames.emplace(file.path.filename().wstring(),&file.path);
        if(!added && _wcsicmp(file.path.c_str(),found->second->c_str())<0) found->second=&file.path;
        if(item.first!=targetPath && !file.links.empty()) sources.push_back(&file);
    }
    // Deterministic display order, even when the result limit is reached.
    std::sort(sources.begin(),sources.end(),[](const auto* a,const auto* b) {
        return _wcsicmp(a->path.c_str(),b->path.c_str())<0;
    });
    auto lookupName=[&](const fs::path& name) {
        auto found=filenames.find(name.wstring());
        return found==filenames.end()?fs::path{}:*found->second;
    };
    bool more=false;
    for(const auto* source:sources) {
        const auto& file=*source;
        std::unordered_set<std::wstring> matches,tested;
        for(const auto& target:file.links) {
            if(!target.empty() && tested.insert(target).second &&
               key(indexedNotePathWithFallback(index,target,file.path,lookupName))==targetPath) matches.insert(target);
        }
        if(matches.empty()) continue;
        visitMarkdownLines(file.text,[&](const std::wstring& line,int number,size_t offset) {
            visitWikiLinks(line,[&](const WikiSpan& span,size_t i) {
                if(!matches.count(span.target)) return false;
                if(rows.size()>=backlinkDisplayLimit) { more=true; return true; }
                auto from=i>50?i-50:0;
                auto end=(std::min)(line.size(),span.end+90);
                rows.push_back({file.path,(from?L"…":L"")+plainBacklinkSnippet(line.substr(from,end-from),from==0)+(end<line.size()?L"…":L""),
                                offset+utf8(line.substr(0,i)).size(),number});
                return true;
            });
            return more;
        });
        if(more) break;
    }
    if(truncated) *truncated=more;
    return rows;
}
fs::path createMissingLinkNote(const fs::path& root,const std::wstring& target) {
    auto name=noteTargetFile(target);
    if(root.empty() || name.empty() || name.has_parent_path() || name.has_root_path()) return {};
    const auto leaf=name.wstring();
    if(leaf.find_first_of(L"<>:\"/\\|?*")!=std::wstring::npos || leaf.front()==L' ' ||
       std::any_of(leaf.begin(),leaf.end(),[](wchar_t ch){return ch<32;})) return {};
    auto path=root/name;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return {};
    bool disk=GetFileType(file)==FILE_TYPE_DISK;
    CloseHandle(file);
    return disk?path:fs::path{};
}
void scrollPreviewToPosition(LONG position) {
    if(!preview || active<0 || position<0) return;
    POINTL point{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),position);
    POINT scroll{};
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    scroll.y=(std::max)(0L,scroll.y+point.y-12);
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    documents[active].previewScroll=scroll;
    documents[active].previewScrollValid=true;
}
bool jumpToNoteHeading(const std::wstring& heading) {
    if(active<0 || heading.empty()) return false;
    HWND edit=documents[active].edit;
    auto length=sci(edit,SCI_GETLENGTH);
    std::string text(static_cast<size_t>(length)+1,'\0');
    sci(edit,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data()));
    text.resize(length);
    return visitMarkdownLines(text,[&](const std::wstring& line,int number,size_t offset) {
        auto title=markdownHeading(line).text;
        if(title.empty() || _wcsicmp(title.c_str(),heading.c_str())!=0) return false;
        goToEditorLine(edit,number,offset);
        if(readMode) {
            LONG position=previewHeadingPosition(offset);
            if(position>=0) scrollPreviewToPosition(position);
        }
        return true;
    });
}
bool jumpToNoteBlock(const std::wstring& id) {
    if(active<0 || id.empty()) return false;
    auto edit=documents[active].edit;
    auto length=sci(edit,SCI_GETLENGTH);
    std::string text(static_cast<size_t>(length)+1,'\0');
    sci(edit,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data()));
    text.resize(length);
    return visitMarkdownLines(text,[&](const std::wstring& line,int number,size_t offset) {
        auto marker=markdownBlockMarker(line);
        if(marker==std::wstring::npos || trimReference(std::wstring_view(line).substr(marker+1))!=id) return false;
        goToEditorLine(edit,number,offset);
        if(readMode) {
            LONG position=previewBlockPosition(id);
            if(position<0) {
                // Recovery may have rendered only this block as literal text.
                auto found=findPreviewText(preview,trimReference(line),0);
                position=found.cpMin;
            }
            if(position>=0) scrollPreviewToPosition(position);
        }
        return true;
    });
}
void openInternalPreviewLink(std::wstring path,std::wstring heading,bool broken,std::wstring block) {
    const bool anchored=!heading.empty() || !block.empty();
    auto jump=[&] {
        if(!block.empty()) {
            if(!jumpToNoteBlock(block)) showNoteToast(mainWindow,wikiUiText(IDS_BLOCK_NOT_FOUND));
        } else if(!heading.empty() && !jumpToNoteHeading(heading))
            showNoteToast(mainWindow,wikiUiText(IDS_HEADING_NOT_FOUND));
    };
    if(path.empty() && !broken && anchored && active>=0) { jump(); return; }
    std::error_code ec;
    if(broken || !fs::is_regular_file(path,ec)) {
        auto name=parseWikiTarget(path).note;
        auto selected=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_BROKEN_NOTE),mainWindow,
                                      brokenNoteDialog,reinterpret_cast<LPARAM>(&name));
        if(selected==IDOK) {
            auto created=createMissingLinkNote(rootFolder,name);
            if(created.empty() || !loadFile(created.wstring())) showNoteToast(mainWindow,wikiUiText(IDS_LINK_CREATE_FAILED));
            else PostMessageW(mainWindow,WM_APP+1,0,0);
        }
        return;
    }
    const bool openInReading=readMode && anchored &&
        std::none_of(documents.begin(),documents.end(),[&](const auto& doc){
            return _wcsicmp(doc.path.c_str(),path.c_str())==0;
        });
    if(!loadFile(path) || !anchored) return;
    if(openInReading && !readMode) SendMessageW(mainWindow,WM_COMMAND,ID_READ,0);
    jump();
}
void navigateBacklink(const BacklinkRow& row) {
    if(!loadFile(row.path.wstring()) || active<0) return;
    auto edit=documents[active].edit;
    auto line=(std::min)(static_cast<LRESULT>(row.line),sci(edit,SCI_GETLINECOUNT)-1);
    auto start=sci(edit,SCI_POSITIONFROMLINE,line);
    auto end=sci(edit,SCI_GETLINEENDPOSITION,line);
    auto offset=std::clamp(static_cast<LRESULT>(row.byteOffset),start,end);
    goToEditorLine(edit,static_cast<int>(line),offset);
    if(readMode) {
        LONG position=-1;
        for(const auto& action:previewActions) if(action.wiki && action.sourceByte>=static_cast<size_t>(start) &&
            action.sourceByte<=static_cast<size_t>(end)) { position=action.range.cpMin; break; }
        if(position<0) position=static_cast<LONG>(SendMessageW(preview,EM_LINEINDEX,line,0));
        scrollPreviewToPosition(position);
    }
}
