#pragma once
#include <windows.h>
#include <string>
#include <cstdint>

enum class SyntaxLanguage : int8_t { Auto=-1, Markdown, Plain, C, Cpp, CSharp, Java, JavaScript, TypeScript,
    Python, Lua, Php, Batch, PowerShell, Html, Css, Xml, Json, Yaml, Sql, Ini, Registry, CMake,
    Rust, Assembly, Scheme, Diff, Bash };
struct Document;
SyntaxLanguage detectLanguage(const std::wstring& path);
SyntaxLanguage effectiveLanguage(const Document& document);
const wchar_t* languageLabel(SyntaxLanguage language);
HMENU createLanguageMenu();
void setMainLanguageMenu(HMENU menu);
void updateLanguageMenuChecks();
bool setDocumentLanguage(int index,SyntaxLanguage language);

const char* lexerForPath(const std::wstring& path);
// The reading preview uses the same Lexilla language and word lists, without an editor window.
const char* syntaxLexerName(SyntaxLanguage language);
const char* syntaxKeywordList(SyntaxLanguage language,int list=0);
void configureDocumentLexer(HWND edit,const std::wstring& path,SyntaxLanguage overrideLanguage=SyntaxLanguage::Auto);
void applySyntaxStyles(HWND edit,const std::wstring& path,bool dark,SyntaxLanguage overrideLanguage=SyntaxLanguage::Auto);
