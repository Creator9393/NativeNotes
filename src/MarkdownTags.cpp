#define UNICODE
#define _UNICODE
#include "MarkdownTags.h"
#include "MarkdownHeading.h"
#include "MarkdownPreviewInternal.h"
#include "TextUtil.h"
#include <cwctype>
#include <sstream>

namespace {
WORD characterType(wchar_t ch) {
    WORD type{};
    GetStringTypeW(CT_CTYPE1,&ch,1,&type);
    return type;
}
bool tagCharacter(wchar_t ch) {
    return ch==L'_' || ch==L'-' || ch==L'/' || (characterType(ch)&(C1_ALPHA|C1_DIGIT));
}
bool tokenBoundary(wchar_t ch) {
    return std::iswspace(ch) || ch==L'(' || ch==L'[' || ch==L'<' || ch==L'"' || ch==L'\'' || ch==L'|';
}
bool insideUrl(const std::wstring& line,size_t hash) {
    auto first=hash;
    while(first && !tokenBoundary(line[first-1])) --first;
    auto prefix=line.substr(first,hash-first);
    for(auto& letter:prefix) letter=static_cast<wchar_t>(std::towlower(letter));
    return prefix.find(L"://")!=std::wstring::npos || prefix.find(L"www.")!=std::wstring::npos ||
           prefix.find(L"mailto:")!=std::wstring::npos || prefix.find(L"tel:")!=std::wstring::npos;
}
}
std::vector<MarkdownTag> markdownTags(const std::wstring& line,bool draft) {
    std::vector<MarkdownTag> tags;
    if(markdownHeading(line).level || indentedCodeLine(line)) return tags;
    const auto firstText=line.find_first_not_of(L" \t");
    for(size_t i=0;i<line.size();) {
        if(line[i]==L'\\' && i+1<line.size()) { i+=2; continue; }
        if(line[i]==L'\x60') {
            auto start=i++;
            while(i<line.size() && line[i]==L'\x60') ++i;
            auto tick=line.find(L'\x60',i);
            while(tick!=std::wstring::npos) {
                auto end=tick+1;
                while(end<line.size() && line[end]==L'\x60') ++end;
                if(end-tick==i-start) { i=end; break; }
                tick=line.find(L'\x60',end);
            }
            if(draft && tick==std::wstring::npos) return tags;
            continue;
        }
        auto wiki=parseWikiSpan(line,i);
        if(wiki.end!=i) { i=wiki.end; continue; }
        if(line[i]==L'[') {
            auto close=line.find(L']',i+1);
            if(close!=std::wstring::npos && close+1<line.size() && line[close+1]==L'(') {
                auto end=line.find(L')',close+2);
                if(end!=std::wstring::npos) { i=end+1; continue; }
                if(draft) break;
            }
        }
        const auto at=i++;
        if(line[at]!=L'#' || (at && (line[at-1]==L'#' || tagCharacter(line[at-1]))) || insideUrl(line,at)) continue;
        bool alphanumeric=false, nonDigit=false;
        while(i<line.size() && tagCharacter(line[i])) {
            WORD type=characterType(line[i++]);
            alphanumeric|=(type&(C1_ALPHA|C1_DIGIT))!=0;
            nonDigit|=(type&C1_DIGIT)==0;
        }
        if((alphanumeric && nonDigit) || (draft && i==line.size() && at!=firstText))
            tags.push_back({at,i,line.substr(at+1,i-at-1)});
    }
    return tags;
}
bool markdownTagInFence(const std::string& text,size_t bytePosition) {
    if(text.find("~~~") == std::string::npos && text.find("\x60\x60\x60") == std::string::npos) return false;
    CodeFence fence;
    for(size_t start=0;start<=bytePosition && start<text.size();) {
        auto end=text.find('\n',start);
        if(end==std::string::npos) end=text.size();
        auto line=wideUtf8(text.substr(start,end-start));
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        bool code=markdownTagCodeLine(line,fence);
        if(bytePosition<=end) return code;
        start=end+1;
    }
    return false;
}
std::vector<std::wstring> markdownDocumentTags(const std::string& text) {
    std::vector<std::wstring> result;
    std::wistringstream input(wideUtf8(text));
    CodeFence fence;
    std::wstring line;
    while(std::getline(input,line)) {
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        if(markdownTagCodeLine(line,fence)) continue;
        for(auto& tag:markdownTags(line)) result.push_back(std::move(tag.name));
    }
    return result;
}
