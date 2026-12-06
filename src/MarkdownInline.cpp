#define UNICODE
#define _UNICODE
#include "AppState.h"
#include "MarkdownTags.h"
#include "MarkdownPreviewInternal.h"
#include "NoteLinks.h"
#include "VaultIndexPolicy.h"
#include "PreviewImages.h"
#include "PreviewCodeAppearance.h"
#include <cwctype>

void rtfText(std::string& out,const std::wstring& text) {
    for(wchar_t ch:text) {
        if(ch==L'\\'||ch==L'{'||ch==L'}') { out+='\\'; out+=static_cast<char>(ch); }
        else if(ch>=32 && ch<127) out+=static_cast<char>(ch);
        else if(ch==L'\t') out+="\\tab ";
        else if(ch>=128) { out+="\\u"+std::to_string(static_cast<short>(ch))+"?"; }
    }
}
InternalLink resolveNoteLink(const std::wstring& target,bool wiki) {
    if(target.rfind(L"https://",0)==0 || target.rfind(L"http://",0)==0 || target.rfind(L"mailto:",0)==0) return {target,false,false};
    const auto reference=wiki?parseWikiTarget(target):WikiTarget{target.substr(0,target.find(L'#')),{},{}};
    auto name=reference.note;
    if(name.empty()) {
        if(wiki && active>=0 && (!reference.heading.empty() || !reference.block.empty()))
            return {documents[active].path,true,false};
        if(!wiki && !target.empty() && target.front()==L'#' && active>=0 && !documents[active].path.empty())
            return {documents[active].path,true,false};
        return {target,true,true};
    }
    std::filesystem::path relative=wiki?noteTargetFile(name):std::filesystem::path(name);
    if(relative.extension().empty()) relative+=L".md";
    if(_wcsicmp(relative.extension().c_str(),L".md")!=0) return {target,true,true};
    std::error_code ec;
    auto current=active>=0?std::filesystem::path(documents[active].path).parent_path():std::filesystem::path{};
    for(const auto& base:{current,std::filesystem::path(rootFolder)}) {
        if(base.empty() && !relative.is_absolute()) continue;
        auto candidate=relative.is_absolute()?relative:base/relative;
        if(std::filesystem::is_regular_file(candidate,ec)) return {candidate.lexically_normal().wstring(),true,false};
        ec.clear();
    }
    if(auto index=currentVaultIndex()) {
        auto source=active>=0?documents[active].path:std::wstring{};
        auto found=indexedNotePath(*index,name,source);
        if(!found.empty() && std::filesystem::is_regular_file(found,ec)) return {found.wstring(),true,false};
    } else if(relative.parent_path().empty() && !rootFolder.empty() &&
              vaultIndexState()==VaultIndexState::Ready && !vaultRootTooBroad(rootFolder)) {
        size_t inspected=0;
        auto options=std::filesystem::directory_options::skip_permission_denied;
        for(auto it=std::filesystem::recursive_directory_iterator(rootFolder,options,ec);!ec && it!=std::filesystem::recursive_directory_iterator() && inspected++<10000;it.increment(ec)) {
            auto attrs=GetFileAttributesW(it->path().c_str());
            if(it.depth()>12 || (attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_REPARSE_POINT)) ||
               (attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_DIRECTORY) && vaultExcludedDirectory(it->path(),attrs))) {
                it.disable_recursion_pending(); continue;
            }
            if(it->is_regular_file(ec) && _wcsicmp(it->path().filename().c_str(),relative.filename().c_str())==0)
                return {it->path().wstring(),true,false};
            ec.clear();
        }
    }
    return {name,true,true};
}
static void rtfLink(std::string& out,const std::wstring& label,const std::wstring& target,bool wiki=false) {
    auto link=resolveNoteLink(target,wiki);
    out+="{\\cf"+rtfColorNumber(link.broken?PreviewRtfColor::BrokenLink:PreviewRtfColor::Link);
    out+=wiki?" ":"\\ul ";
    rtfText(out,label);
    out+='}';
}
InlineCodeSpan parseInlineCodeSpan(const std::wstring& line,size_t start) {
    if(start>=line.size() || line[start]!=L'\x60') return {start,start,start,false};
    auto first=start+1;
    while(first<line.size() && line[first]==L'\x60') ++first;
    for(auto at=line.find(L'\x60',first);at!=std::wstring::npos;) {
        auto end=at+1;
        while(end<line.size() && line[end]==L'\x60') ++end;
        if(end-at==first-start) return {end,first,at,true};
        at=line.find(L'\x60',end);
    }
    return {first,first,first,false};
}
static std::wstring displayedCode(const std::wstring& line,const InlineCodeSpan& code) {
    auto literal=line.substr(code.first,code.last-code.first);
    // CommonMark code-span padding keeps a literal backtick run separate
    // from the surrounding delimiters without changing the displayed text.
    if(literal.size()>=2 && literal.front()==L' ' && literal.back()==L' ' &&
       literal.find_first_not_of(L' ')!=std::wstring::npos)
        literal=literal.substr(1,literal.size()-2);
    return literal;
}
static bool escapedDelimiter(const std::wstring& line,size_t at) {
    size_t slashes=0;
    while(at && line[at-1]==L'\\') { --at; ++slashes; }
    return (slashes&1)!=0;
}
static size_t closingBold(const std::wstring& line,size_t start) {
    for(size_t i=start;i<line.size();) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end; continue; }
        if(line.compare(i,2,L"**")==0) return i;
        ++i;
    }
    return std::wstring::npos;
}
static size_t strongEnd(const std::wstring& line,size_t start) {
    if(line.compare(start,2,L"**")==0) return closingBold(line,start+2);
    if(line.compare(start,2,L"__")!=0 || start+2>=line.size() || line[start+2]==L'_' ||
       iswspace(line[start+2]) || escapedDelimiter(line,start) ||
       (start && (line[start-1]==L'_' || iswalnum(line[start-1])))) return std::wstring::npos;
    for(size_t i=start+2;i<line.size();) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end; continue; }
        if(i>start+2 && line.compare(i,2,L"__")==0 && line[i-1]!=L'_' && !iswspace(line[i-1]) &&
           !escapedDelimiter(line,i) && (i+2==line.size() || (line[i+2]!=L'_' && !iswalnum(line[i+2]))))
            return i;
        ++i;
    }
    return std::wstring::npos;
}
static size_t italicEnd(const std::wstring& line,size_t start) {
    const auto marker=line[start];
    if(start+1>=line.size() || line[start+1]==marker || iswspace(line[start+1]) ||
       (marker==L'_' && start && iswalnum(line[start-1]))) return std::wstring::npos;
    for(size_t i=start+1;i<line.size();++i) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end-1; continue; }
        if(line[i]==marker && i>start+1 && line[i-1]!=marker && !iswspace(line[i-1]) &&
           (i+1==line.size() || (line[i+1]!=marker && (marker!=L'_' || !iswalnum(line[i+1]))))) return i;
    }
    return std::wstring::npos;
}
WikiSpan parseWikiSpan(const std::wstring& line,size_t start) {
    bool embed=line.compare(start,3,L"![[")==0;
    if(!embed && line.compare(start,2,L"[[")!=0) return {start,true,{},{}};
    size_t content=start+(embed?3:2);
    auto close=line.find(L"]]",content);
    auto nested=line.find(L"[[",content);
    if(close==std::wstring::npos || nested<close) return {content,true,{},{}};
    if(embed) return {close+2,true,{},{}};
    auto inside=line.substr(content,close-content);
    auto divider=inside.find(L'|');
    auto target=inside.substr(0,divider);
    return {close+2,false,divider==std::wstring::npos?target:inside.substr(divider+1),target};
}
MarkdownInlineLink parseMarkdownInlineLink(const std::wstring& line,size_t start) {
    if(line.compare(start,1,L"[")!=0 || (start && line[start-1]==L'\\')) return {start,{},{}};
    auto close=line.find(L']',start+1);
    if(close==std::wstring::npos || close+1>=line.size() || line[close+1]!=L'(') return {start,{},{}};
    unsigned depth=1;
    for(size_t end=close+2;end<line.size();++end) {
        if(line[end]==L'\\' && end+1<line.size()) { ++end; continue; }
        if(line[end]==L'(') ++depth;
        else if(line[end]==L')' && --depth==0)
            return {end+1,line.substr(start+1,close-start-1),line.substr(close+2,end-close-2)};
    }
    return {start,{},{}};
}
namespace {
struct StrikeSpan { size_t end,first,last; };
StrikeSpan strikeSpan(const std::wstring& line,size_t start) {
    const StrikeSpan invalid{start,start,start};
    if(start>=line.size() || line[start]!=L'~' || (start && line[start-1]==L'~') || escapedDelimiter(line,start))
        return invalid;
    size_t first=start+1;
    while(first<line.size() && line[first]==L'~') ++first;
    // GFM permits matched runs of one or two tildes, not longer runs.
    const auto count=first-start;
    if(count>2 || first==line.size() || iswspace(line[first])) return invalid;
    for(size_t i=first;i<line.size();) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) { i=code.end; continue; }
        if(auto wiki=parseWikiSpan(line,i);wiki.end!=i) { i=wiki.end; continue; }
        if(auto link=parseMarkdownInlineLink(line,i);link.end!=i) { i=link.end; continue; }
        if(line[i]==L'~') {
            auto after=i+1;
            while(after<line.size() && line[after]==L'~') ++after;
            if(after-i==count && i>first && !iswspace(line[i-1]) && !escapedDelimiter(line,i))
                return {after,first,i};
            i=after;
        } else ++i;
    }
    return invalid;
}
}
std::wstring displayedCell(const std::wstring& cell,bool tagsEnabled,PreviewImageBuilder* images) {
    std::wstring text;
    auto tags=tagsEnabled?markdownTags(cell):std::vector<MarkdownTag>{};
    size_t nextTag=0;
    for(size_t i=0;i<cell.size();) {
        if(auto code=parseInlineCodeSpan(cell,i);code.end!=i) {
            text+=code.closed?displayedCode(cell,code):cell.substr(i,code.end-i);
            i=code.end; continue;
        }
        if(cell[i]==L'*' || cell[i]==L'_') {
            auto end=strongEnd(cell,i);
            if(end!=std::wstring::npos) { text+=displayedCell(cell.substr(i+2,end-i-2),tagsEnabled,images); i=end+2; continue; }
        }
        if(auto strike=strikeSpan(cell,i);strike.end!=i) {
            text+=displayedCell(cell.substr(strike.first,strike.last-strike.first),tagsEnabled,images);
            i=strike.end; continue;
        }
        if(auto image=parseMarkdownImageSpan(cell,i);image.end!=i) {
            text+=images && images->canRender(image)?std::wstring(1,L'\ufffc'):cell.substr(i,image.end-i);
            i=image.end; continue;
        }
        auto wiki=parseWikiSpan(cell,i);
        if(wiki.end!=i) {
            text+=wiki.literal?cell.substr(i,wiki.end-i):wiki.label;
            i=wiki.end; continue;
        }
        if(auto link=parseMarkdownInlineLink(cell,i);link.end!=i) { text+=link.label; i=link.end; continue; }
        if((cell[i]==L'*' || cell[i]==L'_') && (!i || cell[i-1]!=cell[i])) {
            auto end=italicEnd(cell,i);
            if(end!=std::wstring::npos) { text+=displayedCell(cell.substr(i+1,end-i-1),tagsEnabled,images); i=end+1; continue; }
        }
        while(nextTag<tags.size() && tags[nextTag].first<i) ++nextTag;
        if(nextTag<tags.size() && tags[nextTag].first==i) {
            auto end=tags[nextTag++].end;
            text+=L'\u00a0'+cell.substr(i,end-i)+L'\u00a0'; i=end; continue;
        }
        text+=cell[i++];
    }
    return text;
}
namespace {
void rtfInlineStyled(std::string& out,const std::wstring& line,bool tagsEnabled,PreviewImageBuilder* images,int imageWidth,
                     PreviewInlineCodeBuilder* inlineCodes,COLORREF surrounding,bool tintBold,bool tintActive) {
    auto tags=tagsEnabled?markdownTags(line):std::vector<MarkdownTag>{};
    size_t nextTag=0;
    for(size_t i=0;i<line.size();) {
        if(auto code=parseInlineCodeSpan(line,i);code.end!=i) {
            if(code.closed) {
                auto literal=displayedCode(line,code);
                if(inlineCodes) inlineCodes->add(literal,surrounding);
                // Code in bold body text retains the normal code ink.
                out+="{";
                if(tintActive) out+="\\cf"+rtfColorNumber(PreviewRtfColor::Text);
                out+="\\highlight"+std::to_string(previewInlineRtfColor)+" "; rtfText(out,literal); out+='}';
            }
            else rtfText(out,line.substr(i,code.end-i));
            i=code.end; continue;
        }
        if(line[i]==L'*' || line[i]==L'_') {
            auto end=strongEnd(line,i);
            if(end!=std::wstring::npos) {
                out+="{\\b";
                if(tintBold) out+="\\cf"+rtfColorNumber(PreviewRtfColor::BoldText);
                out+=' ';
                rtfInlineStyled(out,line.substr(i+2,end-i-2),tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold,tintActive||tintBold);
                out+='}'; i=end+2; continue;
            }
        }
        if(auto strike=strikeSpan(line,i);strike.end!=i) {
            out+="{\\strike ";
            rtfInlineStyled(out,line.substr(strike.first,strike.last-strike.first),tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold,tintActive);
            out+='}'; i=strike.end; continue;
        }
        if(auto image=parseMarkdownImageSpan(line,i);image.end!=i) {
            if(!images || !images->append(out,image,imageWidth)) rtfText(out,line.substr(i,image.end-i));
            i=image.end; continue;
        }
        auto wiki=parseWikiSpan(line,i);
        if(wiki.end!=i) {
            if(wiki.literal) rtfText(out,line.substr(i,wiki.end-i));
            else rtfLink(out,wiki.label,wiki.target,true);
            i=wiki.end; continue;
        }
        if(auto link=parseMarkdownInlineLink(line,i);link.end!=i) {
            rtfLink(out,link.label,link.target); i=link.end; continue;
        }
        if((line[i]==L'*' || line[i]==L'_') && (!i || line[i-1]!=line[i])) {
            auto end=italicEnd(line,i);
            if(end!=std::wstring::npos) { out+="{\\i "; rtfInlineStyled(out,line.substr(i+1,end-i-1),tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold,tintActive); out+='}'; i=end+1; continue; }
        }
        while(nextTag<tags.size() && tags[nextTag].first<i) ++nextTag;
        if(nextTag<tags.size() && tags[nextTag].first==i) {
            const auto& tag=tags[nextTag++];
            out+="{\\cf"+rtfColorNumber(PreviewRtfColor::TagInk)+"\\highlight"+rtfColorNumber(PreviewRtfColor::TagFill)+" \\~";
            rtfText(out,line.substr(i,tag.end-i));
            out+="\\~}"; i=tag.end; continue;
        }
        rtfText(out,line.substr(i,1)); ++i;
    }
}
}
void rtfInline(std::string& out,const std::wstring& line,bool tagsEnabled,PreviewImageBuilder* images,int imageWidth,
               PreviewInlineCodeBuilder* inlineCodes,COLORREF surrounding,bool tintBold) {
    rtfInlineStyled(out,line,tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold,false);
}
void rtfBlockInline(std::string& out,const std::wstring& line,bool tagsEnabled,PreviewImageBuilder* images,int imageWidth,
                    PreviewInlineCodeBuilder* inlineCodes,COLORREF surrounding,bool tintBold) {
    auto marker=markdownBlockMarker(line);
    if(marker==std::wstring::npos) { rtfInline(out,line,tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold); return; }
    rtfInline(out,line.substr(0,marker),tagsEnabled,images,imageWidth,inlineCodes,surrounding,tintBold);
    // RichEdit's protected run does not alter the ink or visible text. It
    // distinguishes an actual block anchor from the same text in a code block.
    out+="{\\protect ";
    rtfText(out,line.substr(marker)); out+='}';
}
