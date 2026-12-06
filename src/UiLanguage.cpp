#include "UiLanguage.h"
#include <atomic>
#include <map>
#include <mutex>
#include <utility>

DisplayLanguage displayLanguagePreference=DisplayLanguage::System;

DisplayLanguage resolveDisplayLanguage(DisplayLanguage choice,LANGID windowsLanguage) {
    if(choice==DisplayLanguage::Korean || choice==DisplayLanguage::English) return choice;
    return PRIMARYLANGID(windowsLanguage)==LANG_KOREAN?DisplayLanguage::Korean:DisplayLanguage::English;
}

namespace {
std::atomic<DisplayLanguage>& activeLanguage() {
    static std::atomic<DisplayLanguage> value{resolveDisplayLanguage(DisplayLanguage::System,GetUserDefaultUILanguage())};
    return value;
}

struct ResourceLanguage {
    LANGID wanted{};
    bool found{};
};
BOOL CALLBACK hasLanguage(HMODULE,LPCWSTR,LPCWSTR,WORD language,LONG_PTR data) {
    auto& state=*reinterpret_cast<ResourceLanguage*>(data);
    if(language==state.wanted) { state.found=true; return FALSE; }
    return TRUE;
}
std::wstring readTranslation(UINT id,LANGID language) {
    if(id>0xffff) return {};
    auto module=GetModuleHandleW(nullptr);
    auto type=MAKEINTRESOURCEW(6); // RT_STRING
    auto block=MAKEINTRESOURCEW((id>>4)+1);
    ResourceLanguage state{language};
    // FindResourceEx may fall back across languages. Only call it after
    // confirming that this exact language exists for the resource block.
    EnumResourceLanguagesW(module,type,block,hasLanguage,reinterpret_cast<LONG_PTR>(&state));
    if(!state.found) return {};
    HRSRC resource=FindResourceExW(module,type,block,language);
    if(!resource) return {};
    const DWORD size=SizeofResource(module,resource);
    if(size%sizeof(WORD)!=0) return {};
    auto bytes=static_cast<const WORD*>(LockResource(LoadResource(module,resource)));
    if(!bytes) return {};
    auto end=bytes+size/sizeof(WORD);
    for(UINT index=0;index<16 && bytes<end;++index) {
        const WORD count=*bytes++;
        if(count>end-bytes) return {};
        if(index==(id&15)) {
            static_assert(sizeof(wchar_t)==sizeof(WORD));
            return std::wstring(reinterpret_cast<const wchar_t*>(bytes),count);
        }
        bytes+=count;
    }
    return {};
}
}

DisplayLanguage activeDisplayLanguage() { return activeLanguage().load(); }
void setActiveDisplayLanguage(DisplayLanguage choice) {
    activeLanguage().store(resolveDisplayLanguage(choice,GetUserDefaultUILanguage()));
}

std::wstring chooseUiTranslation(DisplayLanguage choice,std::wstring korean,std::wstring english) {
    choice=resolveDisplayLanguage(choice,GetUserDefaultUILanguage());
    if(choice==DisplayLanguage::Korean && !korean.empty()) return korean;
    if(!english.empty()) return english;
    return korean;
}

const std::wstring& uiTextForLanguage(UINT id,DisplayLanguage choice) {
    static std::map<std::pair<DisplayLanguage,UINT>,std::wstring> cache;
    static std::mutex mutex;
    choice=resolveDisplayLanguage(choice,GetUserDefaultUILanguage());
    std::lock_guard<std::mutex> lock(mutex);
    const auto key=std::make_pair(choice,id);
    auto found=cache.find(key);
    if(found!=cache.end()) return found->second;
    auto korean=readTranslation(id,MAKELANGID(LANG_KOREAN,SUBLANG_DEFAULT));
    auto english=readTranslation(id,MAKELANGID(LANG_ENGLISH,SUBLANG_ENGLISH_US));
    return cache.emplace(key,chooseUiTranslation(choice,std::move(korean),std::move(english))).first->second;
}
const std::wstring& uiText(UINT id) { return uiTextForLanguage(id,activeDisplayLanguage()); }
const wchar_t* tr(UINT id) { return uiText(id).c_str(); }

std::wstring uiFormat(UINT id,std::initializer_list<std::wstring_view> args) {
    const auto& format=uiText(id);
    std::wstring result;
    for(size_t i=0;i<format.size();) {
        if(i+2<format.size() && format[i]==L'{' && format[i+1]>=L'0' && format[i+1]<=L'9' &&
           format[i+2]==L'}') {
            const auto index=static_cast<size_t>(format[i+1]-L'0');
            if(index<args.size()) { result+=args.begin()[index]; i+=3; continue; }
        }
        result+=format[i++];
    }
    return result;
}
