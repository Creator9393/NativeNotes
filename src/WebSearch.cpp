#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "WebSearch.h"
#include "TextUtil.h"
#include <cwctype>

std::vector<WebSearchSite> defaultWebSearchSites() {
    return {
        {uiText(IDS_DOC_SEARCH_SITE_GOOGLE),L"https://www.google.com/search?q={q}"},
        {uiText(IDS_DOC_SEARCH_SITE_NAVER_DICT),L"https://dict.naver.com/search?query={q}"},
        {uiText(IDS_DOC_SEARCH_SITE_WIKIPEDIA),L"https://ko.wikipedia.org/w/index.php?search={q}"}
    };
}
std::vector<WebSearchSite> webSearchSites=defaultWebSearchSites();

bool validWebSearchSite(const WebSearchSite& site) {
    if(site.name.empty() || site.name.size()>100 || site.url.size()>2048 ||
       site.url.find(L"{q}")==std::wstring::npos) return false;
    auto lower=site.url;
    for(auto& ch:lower) ch=static_cast<wchar_t>(towlower(ch));
    return lower.rfind(L"https://",0)==0 || lower.rfind(L"http://",0)==0;
}

std::wstring webSearchUrl(const WebSearchSite& site,const std::wstring& selected) {
    if(!validWebSearchSite(site) || selected.empty()) return {};
    static constexpr wchar_t hex[]=L"0123456789ABCDEF";
    std::wstring encoded;
    for(unsigned char byte:utf8(selected)) {
        if((byte>='A' && byte<='Z') || (byte>='a' && byte<='z') ||
           (byte>='0' && byte<='9') || byte=='-' || byte=='_' || byte=='.' || byte=='~')
            encoded.push_back(static_cast<wchar_t>(byte));
        else { encoded.push_back(L'%'); encoded.push_back(hex[byte>>4]); encoded.push_back(hex[byte&15]); }
    }
    auto result=site.url;
    size_t pos=0;
    while((pos=result.find(L"{q}",pos))!=std::wstring::npos) {
        result.replace(pos,3,encoded); pos+=encoded.size();
    }
    return result;
}
