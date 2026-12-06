#pragma once
#include <windows.h>
#include <initializer_list>
#include <string>
#include <string_view>

enum class DisplayLanguage { System=0,Korean=1,English=2 };

extern DisplayLanguage displayLanguagePreference;
DisplayLanguage resolveDisplayLanguage(DisplayLanguage choice,LANGID windowsLanguage);
DisplayLanguage activeDisplayLanguage();
void setActiveDisplayLanguage(DisplayLanguage choice);

// Language is selected once on startup. Cached strings remain valid for
// controls retaining a pointer, including tooltip callbacks.
const std::wstring& uiTextForLanguage(UINT id,DisplayLanguage choice);
const std::wstring& uiText(UINT id);
const wchar_t* tr(UINT id);
std::wstring uiFormat(UINT id,std::initializer_list<std::wstring_view> args);

std::wstring chooseUiTranslation(DisplayLanguage choice,std::wstring korean,std::wstring english);
bool saveDisplayLanguagePreference(DisplayLanguage choice);
