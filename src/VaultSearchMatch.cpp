#define NOMINMAX
#include "VaultSearchInternal.h"
#include "TextUtil.h"
#include <algorithm>
#include <cwctype>

static bool wordCharacter(wchar_t ch) { return std::iswalnum(ch)!=0 || ch==L'_'; }
static bool wholeWordAt(const std::wstring& line,size_t first,size_t last) {
    return (first==0 || !wordCharacter(line[first-1])) && (last>=line.size() || !wordCharacter(line[last]));
}
static void recordMatch(VaultPacket& packet,VaultGroup& group,const std::wstring& line,
                        const std::filesystem::path& path,int lineNumber,size_t lineStart,size_t first,size_t length,
                        std::shared_ptr<std::wstring>& sharedLine) {
    ++packet.count; ++group.count;
    if(packet.count>maxShown) return;
    if(!sharedLine) sharedLine=std::make_shared<std::wstring>(line);
    size_t snippetStart=first>20?first-20:0;
    size_t snippetEnd=std::min(line.size(),first+length+40);
    size_t snippetLength=snippetEnd-snippetStart;
    std::wstring snippet=line.substr(snippetStart,snippetLength);
    std::replace(snippet.begin(),snippet.end(),L'\t',L' ');
    auto prefix=std::to_wstring(lineNumber)+L": ";
    VaultHit hit;
    hit.path=path.wstring(); hit.line=lineNumber;
    hit.display=prefix+(snippetStart?L"…":L"")+snippet+(snippetEnd<line.size()?L"…":L"");
    hit.matchText=line.substr(first,length); hit.fullLine=sharedLine;
    hit.matchOffset=first; hit.matchLength=length;
    hit.byteStart=lineStart+utf8(line.substr(0,first)).size();
    hit.byteLength=utf8(hit.matchText).size();
    hit.highlight=prefix.size()+(snippetStart?1:0)+first-snippetStart;
    hit.highlightLength=length;
    group.shown.push_back(std::move(hit));
}
bool scanLine(VaultPacket& packet,VaultGroup& group,const VaultRequest& request,
                     const std::filesystem::path& path,const std::wstring& line,int lineNumber,
                     size_t lineStart,const std::wregex* expression) {
    std::shared_ptr<std::wstring> sharedLine;
    if(expression) {
        for(auto it=std::wsregex_iterator(line.begin(),line.end(),*expression);it!=std::wsregex_iterator();++it) {
            if(canceled(request.generation)) return false;
            size_t first=static_cast<size_t>(it->position()), length=it->length();
            if(length && (!request.wholeWord || wholeWordAt(line,first,first+length)))
                recordMatch(packet,group,line,path,lineNumber,lineStart,first,length,sharedLine);
        }
    } else {
        for(size_t from=0;from<line.size();) {
            if(canceled(request.generation)) return false;
            auto it=std::search(line.begin()+from,line.end(),request.term.begin(),request.term.end(),
                [&](wchar_t left,wchar_t right) {
                    return request.caseSensitive?left==right:std::towlower(left)==std::towlower(right);
                });
            if(it==line.end()) break;
            size_t first=static_cast<size_t>(it-line.begin()),last=first+request.term.size();
            if(!request.wholeWord || wholeWordAt(line,first,last))
                recordMatch(packet,group,line,path,lineNumber,lineStart,first,request.term.size(),sharedLine);
            from=std::max(last,first+1);
        }
    }
    return true;
}
