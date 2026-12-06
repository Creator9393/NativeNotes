#pragma once
#include <string>
#include <vector>

struct WebSearchSite {
    std::wstring name;
    std::wstring url;
};

extern std::vector<WebSearchSite> webSearchSites;
std::vector<WebSearchSite> defaultWebSearchSites();
bool validWebSearchSite(const WebSearchSite& site);
std::wstring webSearchUrl(const WebSearchSite& site,const std::wstring& selected);
