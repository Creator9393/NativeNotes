#define UNICODE
#define _UNICODE
#include "MarkdownImages.h"
#include "MarkdownPreviewInternal.h"
#include "ImageCodec.h"
#include "TextUtil.h"
#include <cwctype>
#include <string_view>

namespace fs=std::filesystem;
namespace {
std::wstring trimmed(const std::wstring& text) {
    auto first=text.find_first_not_of(L" \t");
    return first==std::wstring::npos?std::wstring{}:text.substr(first,text.find_last_not_of(L" \t")-first+1);
}
bool escaped(const std::wstring& text,size_t at) {
    size_t count=0;
    while(at && text[--at]==L'\\') ++count;
    return count%2!=0;
}
int hex(char ch) {
    if(ch>='0' && ch<='9') return ch-'0';
    if(ch>='a' && ch<='f') return ch-'a'+10;
    if(ch>='A' && ch<='F') return ch-'A'+10;
    return -1;
}
std::wstring markdownDestination(std::wstring target) {
    target=trimmed(target);
    if(!target.empty() && target.front()==L'<') {
        auto end=target.find(L'>',1);
        if(end!=std::wstring::npos) target=target.substr(1,end-1);
    } else {
        // Optional Markdown title following the destination. The user may
        // also use ordinary Windows paths containing spaces.
        for(size_t i=1;i+2<target.size();++i) if(iswspace(target[i-1]) &&
            ((target[i]==L'"' && target.back()==L'"') || (target[i]==L'\'' && target.back()==L'\''))) {
            target=trimmed(target.substr(0,i)); break;
        }
    }
    std::wstring unescaped;
    for(size_t i=0;i<target.size();++i) {
        if(target[i]==L'\\' && i+1<target.size() &&
           std::wstring_view(L"()<>[] \"'").find(target[i+1])!=std::wstring_view::npos) ++i;
        unescaped+=target[i];
    }
    auto encoded=utf8(unescaped);
    std::string decoded;
    for(size_t i=0;i<encoded.size();++i) {
        if(encoded[i]=='%' && i+2<encoded.size() && hex(encoded[i+1])>=0 && hex(encoded[i+2])>=0) {
            decoded+=static_cast<char>(16*hex(encoded[i+1])+hex(encoded[i+2])); i+=2;
        } else decoded+=encoded[i];
    }
    return wideUtf8(decoded);
}
bool readable(const fs::path& path) {
    if(!supportedImageFile(path)) return false;
    std::error_code ec;
    return fs::is_regular_file(path,ec);
}
}

MarkdownImageSpan parseMarkdownImageSpan(const std::wstring& line,size_t start) {
    if(line.compare(start,2,L"![")!=0 || escaped(line,start)) return {start,{},{},false};
    if(line.compare(start,3,L"![[")==0) {
        auto span=parseWikiSpan(line,start);
        if(span.end<=start+3 || line.compare(span.end-2,2,L"]]")!=0) return {start,{},{},false};
        auto raw=line.substr(start+3,span.end-start-5);
        auto divider=raw.find(L'|');
        return {span.end,trimmed(raw.substr(0,divider)),divider==std::wstring::npos?L"":raw.substr(divider+1),true};
    }
    auto link=parseMarkdownInlineLink(line,start+1);
    if(link.end==start+1) return {start,{},{},false};
    return {link.end,markdownDestination(std::move(link.target)),std::move(link.label),false};
}
fs::path resolveMarkdownImage(const fs::path& note,const MarkdownImageSpan& image) {
    if(image.target.empty() || image.target.find(L'\0')!=std::wstring::npos ||
       image.target.find(L"://")!=std::wstring::npos ||
       image.target.compare(0,2,L"\\\\")==0 || image.target.compare(0,2,L"//")==0) return {};
    const fs::path relative(image.target);
    if(relative.is_absolute()) return readable(relative)?relative.lexically_normal():fs::path{};
    if(note.empty() || note.parent_path().empty() || relative.has_root_path()) return {};
    const auto folder=note.parent_path();
    const auto direct=(folder/relative).lexically_normal();
    const auto attached=(folder/L"attachments"/relative).lexically_normal();
    // Newly pasted wiki embeds reference attachments by bare filename.
    if(image.wiki && !relative.has_parent_path() && readable(attached)) return attached;
    if(readable(direct)) return direct;
    if(!relative.has_parent_path() && readable(attached)) return attached;
    return {};
}
