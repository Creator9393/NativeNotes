#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "ThemePalette.h"
#include "SyntaxHighlight.h"
#include "AppState.h"
#include "SplitView.h"
#include "Theme.h"
#include "Documents.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "StatusBar.h"
#include "Folding.h"
#include "MarkdownEditorLexer.h"
#include "LargeDocument.h"
#include <filesystem>
#include <initializer_list>
#include <cwctype>

namespace {
HMENU mainLanguageMenu{};

SyntaxLanguage languageForPath(const std::wstring& path) {
    if(path.empty()) return SyntaxLanguage::Markdown;
    auto file=std::filesystem::path(path).filename().wstring();
    for(auto& c:file) c=static_cast<wchar_t>(std::towlower(c));
    if(file==L"cmakelists.txt") return SyntaxLanguage::CMake;
    auto ext=std::filesystem::path(file).extension().wstring();
    if(ext==L".md" || ext==L".markdown") return SyntaxLanguage::Markdown;
    if(ext==L".c") return SyntaxLanguage::C;
    if(ext==L".cpp" || ext==L".cc" || ext==L".cxx" || ext==L".h" || ext==L".hpp" || ext==L".hxx") return SyntaxLanguage::Cpp;
    if(ext==L".cs") return SyntaxLanguage::CSharp;
    if(ext==L".java") return SyntaxLanguage::Java;
    if(ext==L".js" || ext==L".jsx" || ext==L".mjs" || ext==L".cjs") return SyntaxLanguage::JavaScript;
    if(ext==L".ts" || ext==L".tsx") return SyntaxLanguage::TypeScript;
    if(ext==L".py" || ext==L".pyw") return SyntaxLanguage::Python;
    if(ext==L".lua") return SyntaxLanguage::Lua;
    if(ext==L".php" || ext==L".phtml") return SyntaxLanguage::Php;
    if(ext==L".bat" || ext==L".cmd") return SyntaxLanguage::Batch;
    if(ext==L".ps1" || ext==L".psm1" || ext==L".psd1") return SyntaxLanguage::PowerShell;
    if(ext==L".html" || ext==L".htm" || ext==L".xhtml") return SyntaxLanguage::Html;
    if(ext==L".css") return SyntaxLanguage::Css;
    if(ext==L".xml" || ext==L".xsd" || ext==L".xsl" || ext==L".xslt") return SyntaxLanguage::Xml;
    if(ext==L".json" || ext==L".jsonc") return SyntaxLanguage::Json;
    if(ext==L".yaml" || ext==L".yml") return SyntaxLanguage::Yaml;
    if(ext==L".sql") return SyntaxLanguage::Sql;
    if(ext==L".ini" || ext==L".cfg" || ext==L".conf" || ext==L".properties") return SyntaxLanguage::Ini;
    if(ext==L".reg") return SyntaxLanguage::Registry;
    if(ext==L".cmake") return SyntaxLanguage::CMake;
    if(ext==L".rs") return SyntaxLanguage::Rust;
    if(ext==L".asm" || ext==L".s" || ext==L".inc") return SyntaxLanguage::Assembly;
    if(ext==L".scm" || ext==L".ss" || ext==L".rkt") return SyntaxLanguage::Scheme;
    if(ext==L".diff" || ext==L".patch") return SyntaxLanguage::Diff;
    return SyntaxLanguage::Plain;
}

const char* lexerName(SyntaxLanguage language) {
    switch(language) {
    case SyntaxLanguage::Markdown: return "markdown";
    case SyntaxLanguage::Plain: return nullptr;
    case SyntaxLanguage::C: case SyntaxLanguage::Cpp: case SyntaxLanguage::CSharp: case SyntaxLanguage::Java:
    case SyntaxLanguage::JavaScript: case SyntaxLanguage::TypeScript: return "cpp";
    case SyntaxLanguage::Python: return "python";
    case SyntaxLanguage::Lua: return "lua";
    case SyntaxLanguage::Php: return "phpscript";
    case SyntaxLanguage::Batch: return "batch";
    case SyntaxLanguage::PowerShell: return "powershell";
    case SyntaxLanguage::Html: return "hypertext";
    case SyntaxLanguage::Css: return "css";
    case SyntaxLanguage::Xml: return "xml";
    case SyntaxLanguage::Json: return "json";
    case SyntaxLanguage::Yaml: return "yaml";
    case SyntaxLanguage::Sql: return "sql";
    case SyntaxLanguage::Ini: return "props";
    case SyntaxLanguage::Registry: return "registry";
    case SyntaxLanguage::CMake: return "cmake";
    case SyntaxLanguage::Rust: return "rust";
    case SyntaxLanguage::Assembly: return "asm";
    case SyntaxLanguage::Scheme: return "lisp";
    case SyntaxLanguage::Diff: return "diff";
    case SyntaxLanguage::Bash: return "bash";
    }
    return nullptr;
}

const char* keywords(SyntaxLanguage language) {
    switch(language) {
    case SyntaxLanguage::C: return "auto break case char const continue default do double else enum extern float for goto if inline int long register return short signed sizeof static struct switch typedef union unsigned void volatile while _Bool";
    case SyntaxLanguage::Cpp: return "alignas auto bool break case catch char class const constexpr continue decltype default delete do double else enum explicit extern false float for friend goto if inline int long mutable namespace new noexcept nullptr operator private protected public return short signed sizeof static struct switch template this throw true try typedef typename union unsigned using virtual void volatile while";
    case SyntaxLanguage::CSharp: return "abstract as async await base bool break byte case catch char checked class const continue decimal default delegate do double else enum event explicit extern false finally fixed float for foreach goto if implicit in int interface internal is lock long namespace new null object operator out override params private protected public readonly ref return sbyte sealed short sizeof stackalloc static string struct switch this throw true try typeof uint ulong unchecked unsafe ushort using var virtual void volatile while";
    case SyntaxLanguage::Java: return "abstract assert boolean break byte case catch char class const continue default do double else enum extends false final finally float for goto if implements import instanceof int interface long native new null package private protected public return short static strictfp super switch synchronized this throw throws transient true try void volatile while";
    case SyntaxLanguage::JavaScript: case SyntaxLanguage::TypeScript: return "async await break case catch class const continue debugger default delete do else export extends false finally for from function if import in instanceof let new null of return static super switch this throw true try typeof undefined var void while yield interface type enum implements public private protected readonly declare namespace as keyof";
    case SyntaxLanguage::Python: return "and as assert async await break class continue def del elif else except False finally for from global if import in is lambda None nonlocal not or pass raise return True try while with yield match case";
    case SyntaxLanguage::Lua: return "and break do else elseif end false for function goto if in local nil not or repeat return then true until while";
    case SyntaxLanguage::Php: return "abstract and array as break callable case catch class clone const continue declare default do echo else elseif empty endfor endforeach endif endswitch endwhile eval exit extends false final finally fn for foreach function global if implements include include_once instanceof interface is null namespace new or print private protected public require require_once return static switch throw trait true try unset use var while xor yield";
    case SyntaxLanguage::Batch: return "call cd chdir cls copy del dir echo else endlocal erase exit for goto if md mkdir move pause popd pushd rem ren rename rmdir set setlocal shift start type";
    case SyntaxLanguage::PowerShell: return "begin break catch class continue data do dynamicparam else elseif end enum exit filter finally for foreach from function if in param process return switch throw trap try until using while";
    case SyntaxLanguage::Sql: return "add all alter and as asc begin between by case check column commit constraint create cross database default delete desc distinct drop else end exists false foreign from full group having in index inner insert into is join key left like limit not null offset on or order outer primary references right rollback select set table then top true union unique update values view when where with";
    case SyntaxLanguage::Rust: return "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while";
    case SyntaxLanguage::Bash: return "alias break case cd continue declare do done echo elif else esac eval exec exit export fi for function if in local printf read readonly return set shift source test then trap type typeset umask unset until wait while";
    case SyntaxLanguage::Json: return "true false null";
    case SyntaxLanguage::Yaml: return "true false null yes no on off True False Null TRUE FALSE NULL";
    case SyntaxLanguage::Assembly: return "mov add sub mul div cmp jmp je jne call ret push pop lea xor and or test inc dec nop db dw dd section global extern";
    case SyntaxLanguage::Scheme: return "define lambda let let* letrec if cond else begin and or not quote set! car cdr cons list null? pair? display";
    default: return nullptr;
    }
}

void paintStyles(HWND edit,std::initializer_list<int> styles,COLORREF color) {
    for(int style:styles) sci(edit,SCI_STYLESETFORE,style,color);
}
}

SyntaxLanguage detectLanguage(const std::wstring& path) { return languageForPath(path); }
SyntaxLanguage effectiveLanguage(const Document& document) {
    return document.languageOverride==SyntaxLanguage::Auto?detectLanguage(document.path):document.languageOverride;
}

const wchar_t* languageLabel(SyntaxLanguage language) {
    static constexpr UINT labels[]={IDS_MUI_SYNTAX_MARKDOWN,IDS_MUI_SYNTAX_PLAIN,IDS_MUI_SYNTAX_C,IDS_MUI_SYNTAX_CPP,IDS_MUI_SYNTAX_CSHARP,IDS_MUI_SYNTAX_JAVA,IDS_MUI_SYNTAX_JAVASCRIPT,IDS_MUI_SYNTAX_TYPESCRIPT,
        IDS_MUI_SYNTAX_PYTHON,IDS_MUI_SYNTAX_LUA,IDS_MUI_SYNTAX_PHP,IDS_MUI_SYNTAX_BATCH,IDS_MUI_SYNTAX_POWERSHELL,IDS_MUI_SYNTAX_HTML,IDS_MUI_SYNTAX_CSS,IDS_MUI_SYNTAX_XML,IDS_MUI_SYNTAX_JSON,IDS_MUI_SYNTAX_YAML,IDS_MUI_SYNTAX_SQL,
        IDS_MUI_SYNTAX_INI,IDS_MUI_SYNTAX_REGISTRY,IDS_MUI_SYNTAX_CMAKE,IDS_MUI_SYNTAX_RUST,IDS_MUI_SYNTAX_ASSEMBLY,IDS_MUI_SYNTAX_SCHEME,IDS_MUI_SYNTAX_DIFF,IDS_MUI_SYNTAX_BASH};
    int index=static_cast<int>(language);
    return index>=0 && index<static_cast<int>(std::size(labels))?tr(labels[index]):tr(IDS_MUI_SYNTAX_AUTO);
}

namespace {
int languageId(SyntaxLanguage language) { return ID_LANGUAGE_BASE+static_cast<int>(language)+1; }
void appendLanguageGroup(HMENU root,const wchar_t* title,std::initializer_list<SyntaxLanguage> languages,SyntaxLanguage current) {
    HMENU group=CreatePopupMenu();
    for(auto language:languages)
        AppendMenuW(group,MF_STRING|(language==current?MF_CHECKED:0),languageId(language),languageLabel(language));
    AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(group),title);
}
}

HMENU createLanguageMenu() {
    HMENU root=CreatePopupMenu();
    auto current=active>=0 && active<static_cast<int>(documents.size())?effectiveLanguage(documents[active]):SyntaxLanguage::Markdown;
    auto selection=active>=0 && active<static_cast<int>(documents.size())?documents[active].languageOverride:SyntaxLanguage::Auto;
    AppendMenuW(root,MF_STRING|(selection==SyntaxLanguage::Auto?MF_CHECKED:0),languageId(SyntaxLanguage::Auto),tr(IDS_MUI_SYNTAX_AUTO_EXTENSION));
    AppendMenuW(root,MF_SEPARATOR,0,nullptr);
    appendLanguageGroup(root,tr(IDS_MUI_SYNTAX_GROUP_C),{SyntaxLanguage::C,SyntaxLanguage::Cpp,SyntaxLanguage::CSharp,SyntaxLanguage::Java,SyntaxLanguage::JavaScript,SyntaxLanguage::TypeScript},current);
    appendLanguageGroup(root,tr(IDS_MUI_SYNTAX_GROUP_SCRIPT),{SyntaxLanguage::Python,SyntaxLanguage::Lua,SyntaxLanguage::Php,SyntaxLanguage::Batch,SyntaxLanguage::PowerShell},current);
    appendLanguageGroup(root,tr(IDS_MUI_SYNTAX_GROUP_WEB),{SyntaxLanguage::Html,SyntaxLanguage::Css,SyntaxLanguage::Xml,SyntaxLanguage::Json,SyntaxLanguage::Yaml,SyntaxLanguage::Sql},current);
    appendLanguageGroup(root,tr(IDS_MUI_SYNTAX_GROUP_SYSTEM),{SyntaxLanguage::Ini,SyntaxLanguage::Registry,SyntaxLanguage::CMake},current);
    appendLanguageGroup(root,tr(IDS_MUI_CATEGORY_OTHER),{SyntaxLanguage::Rust,SyntaxLanguage::Assembly,SyntaxLanguage::Scheme,SyntaxLanguage::Diff},current);
    appendLanguageGroup(root,tr(IDS_MUI_SYNTAX_GROUP_MARKDOWN),{SyntaxLanguage::Markdown,SyntaxLanguage::Plain},current);
    return root;
}

void setMainLanguageMenu(HMENU menu) { mainLanguageMenu=menu; }

void updateLanguageMenuChecks() {
    if(!mainLanguageMenu || active<0 || active>=static_cast<int>(documents.size())) return;
    auto current=effectiveLanguage(documents[active]);
    CheckMenuItem(mainLanguageMenu,languageId(SyntaxLanguage::Auto),MF_BYCOMMAND|
                  (documents[active].languageOverride==SyntaxLanguage::Auto?MF_CHECKED:MF_UNCHECKED));
    for(int i=static_cast<int>(SyntaxLanguage::Markdown);i<=static_cast<int>(SyntaxLanguage::Diff);++i)
        CheckMenuItem(mainLanguageMenu,languageId(static_cast<SyntaxLanguage>(i)),MF_BYCOMMAND|
                      (i==static_cast<int>(current)?MF_CHECKED:MF_UNCHECKED));
}

bool setDocumentLanguage(int index,SyntaxLanguage language) {
    if(index<0 || index>=static_cast<int>(documents.size()) || language<SyntaxLanguage::Auto || language>SyntaxLanguage::Diff) return false;
    auto& document=documents[index];
    if(document.languageOverride==language) return true;
    document.languageOverride=language;
    configureDocumentLexer(document.edit,document.path,language);
    themeEditor(document.edit,document.readMode);
    synchronizeDocumentMetadata(index,true);
    if(index==active) updateStatus();
    updateLanguageMenuChecks();
    writeSession();
    return true;
}

const char* lexerForPath(const std::wstring& path) { return lexerName(languageForPath(path)); }
const char* syntaxLexerName(SyntaxLanguage language) { return lexerName(language); }
const char* syntaxKeywordList(SyntaxLanguage language,int list) {
    if(list==0) {
        if(language==SyntaxLanguage::Html || language==SyntaxLanguage::Xml)
            return "html head body title meta link script style div span p a img ul ol li table tr th td section article header footer nav main form input button label video audio canvas h1 h2 h3 h4 h5 h6 pre code br hr id class href src alt type name value lang charset content rel width height style data role";
        if(language==SyntaxLanguage::Css)
            return "color background background-color border border-color border-width margin padding width height display position top left right bottom font font-size font-family font-weight text-align text-decoration line-height opacity overflow visibility content z-index";
        return keywords(language);
    }
    if(list==1 && (language==SyntaxLanguage::Html || language==SyntaxLanguage::Xml)) return keywords(SyntaxLanguage::JavaScript);
    if(list==1 && language==SyntaxLanguage::PowerShell)
        return "get-childitem get-content get-item write-host write-output read-host set-content test-path new-item remove-item copy-item select-object where-object foreach-object get-date";
    return nullptr;
}

void configureDocumentLexer(HWND edit,const std::wstring& path,SyntaxLanguage overrideLanguage) {
    if(!edit || !createLexer) return;
    if(largeDocument(edit)) {
        sci(edit,SCI_SETILEXER,0,0);
        sci(edit,SCI_SHOWLINES,0,sci(edit,SCI_GETLINECOUNT)-1);
        sci(edit,SCI_CLEARDOCUMENTSTYLE);
        return;
    }
    auto language=overrideLanguage==SyntaxLanguage::Auto?languageForPath(path):overrideLanguage;
    auto name=lexerName(language);
    auto lexer=name?createLexer(name):nullptr;
    if(language==SyntaxLanguage::Markdown) lexer=wrapMarkdownEditorLexer(lexer);
    sci(edit,SCI_SETILEXER,0,reinterpret_cast<LPARAM>(lexer));
    for(int list=0;list<2;++list) {
        auto words=syntaxKeywordList(language,list);
        sci(edit,SCI_SETKEYWORDS,list,reinterpret_cast<LPARAM>(words?words:""));
    }
    configureFolding(edit,language==SyntaxLanguage::Markdown);
    sci(edit,SCI_COLOURISE,0,-1);
}

void applySyntaxStyles(HWND edit,const std::wstring& path,bool isDark,SyntaxLanguage overrideLanguage) {
    auto language=overrideLanguage==SyntaxLanguage::Auto?languageForPath(path):overrideLanguage;
    if(language==SyntaxLanguage::Markdown || language==SyntaxLanguage::Plain) return;
    const COLORREF comment=themeColor(Tone::Comment,isDark?RGB(125,145,130):RGB(91,111,95),isDark);
    const COLORREF string=themeColor(Tone::String,isDark?RGB(204,169,130):RGB(137,85,38),isDark);
    const COLORREF keyword=themeColor(Tone::Keyword,isDark?RGB(152,187,226):RGB(37,82,139),isDark);
    const COLORREF number=themeColor(Tone::Number,isDark?RGB(185,170,216):RGB(117,76,150),isDark);
    switch(language) {
    case SyntaxLanguage::C: case SyntaxLanguage::Cpp: case SyntaxLanguage::CSharp: case SyntaxLanguage::Java:
    case SyntaxLanguage::JavaScript: case SyntaxLanguage::TypeScript:
        paintStyles(edit,{SCE_C_COMMENT,SCE_C_COMMENTLINE,SCE_C_COMMENTDOC,SCE_C_COMMENTLINEDOC},comment);
        paintStyles(edit,{SCE_C_STRING,SCE_C_CHARACTER,SCE_C_STRINGRAW,SCE_C_VERBATIM,SCE_C_REGEX},string);
        paintStyles(edit,{SCE_C_WORD,SCE_C_WORD2},keyword);
        paintStyles(edit,{SCE_C_NUMBER},number); break;
    case SyntaxLanguage::Python:
        paintStyles(edit,{SCE_P_COMMENTLINE,SCE_P_COMMENTBLOCK},comment);
        paintStyles(edit,{SCE_P_STRING,SCE_P_CHARACTER,SCE_P_TRIPLE,SCE_P_TRIPLEDOUBLE,SCE_P_FSTRING},string);
        paintStyles(edit,{SCE_P_WORD,SCE_P_WORD2},keyword); paintStyles(edit,{SCE_P_NUMBER},number); break;
    case SyntaxLanguage::Lua:
        paintStyles(edit,{SCE_LUA_COMMENT,SCE_LUA_COMMENTLINE,SCE_LUA_COMMENTDOC},comment);
        paintStyles(edit,{SCE_LUA_STRING,SCE_LUA_CHARACTER,SCE_LUA_LITERALSTRING},string);
        paintStyles(edit,{SCE_LUA_WORD,SCE_LUA_WORD2},keyword); paintStyles(edit,{SCE_LUA_NUMBER},number); break;
    case SyntaxLanguage::Php:
        paintStyles(edit,{SCE_HPHP_COMMENT,SCE_HPHP_COMMENTLINE,SCE_H_COMMENT},comment);
        paintStyles(edit,{SCE_HPHP_HSTRING,SCE_HPHP_SIMPLESTRING,SCE_H_DOUBLESTRING,SCE_H_SINGLESTRING},string);
        paintStyles(edit,{SCE_HPHP_WORD,SCE_H_TAG,SCE_H_ATTRIBUTE},keyword);
        paintStyles(edit,{SCE_HPHP_NUMBER,SCE_H_NUMBER},number); break;
    case SyntaxLanguage::Batch:
        paintStyles(edit,{SCE_BAT_COMMENT},comment);
        paintStyles(edit,{SCE_BAT_WORD,SCE_BAT_COMMAND},keyword); break;
    case SyntaxLanguage::PowerShell:
        paintStyles(edit,{SCE_POWERSHELL_COMMENT,SCE_POWERSHELL_COMMENTSTREAM},comment);
        paintStyles(edit,{SCE_POWERSHELL_STRING,SCE_POWERSHELL_HERE_STRING,SCE_POWERSHELL_CHARACTER},string);
        paintStyles(edit,{SCE_POWERSHELL_KEYWORD,SCE_POWERSHELL_CMDLET},keyword);
        paintStyles(edit,{SCE_POWERSHELL_NUMBER},number); break;
    case SyntaxLanguage::Html: case SyntaxLanguage::Xml:
        paintStyles(edit,{SCE_H_COMMENT,SCE_H_SGML_COMMENT},comment);
        paintStyles(edit,{SCE_H_DOUBLESTRING,SCE_H_SINGLESTRING,SCE_H_VALUE},string);
        paintStyles(edit,{SCE_H_TAG,SCE_H_ATTRIBUTE,SCE_H_XMLSTART,SCE_H_XMLEND},keyword);
        paintStyles(edit,{SCE_H_NUMBER},number); break;
    case SyntaxLanguage::Css:
        paintStyles(edit,{SCE_CSS_COMMENT},comment);
        paintStyles(edit,{SCE_CSS_DOUBLESTRING,SCE_CSS_SINGLESTRING,SCE_CSS_VALUE},string);
        paintStyles(edit,{SCE_CSS_TAG,SCE_CSS_CLASS,SCE_CSS_ID,SCE_CSS_DIRECTIVE},keyword); break;
    case SyntaxLanguage::Json:
        paintStyles(edit,{SCE_JSON_LINECOMMENT,SCE_JSON_BLOCKCOMMENT},comment);
        paintStyles(edit,{SCE_JSON_STRING,SCE_JSON_PROPERTYNAME},string);
        paintStyles(edit,{SCE_JSON_KEYWORD},keyword); paintStyles(edit,{SCE_JSON_NUMBER},number); break;
    case SyntaxLanguage::Yaml:
        paintStyles(edit,{SCE_YAML_COMMENT},comment);
        paintStyles(edit,{SCE_YAML_TEXT,SCE_YAML_REFERENCE},string);
        paintStyles(edit,{SCE_YAML_IDENTIFIER,SCE_YAML_KEYWORD},keyword); paintStyles(edit,{SCE_YAML_NUMBER},number); break;
    case SyntaxLanguage::Sql:
        paintStyles(edit,{SCE_SQL_COMMENT,SCE_SQL_COMMENTLINE,SCE_SQL_COMMENTDOC},comment);
        paintStyles(edit,{SCE_SQL_STRING,SCE_SQL_CHARACTER,SCE_SQL_QUOTEDIDENTIFIER},string);
        paintStyles(edit,{SCE_SQL_WORD,SCE_SQL_WORD2},keyword); paintStyles(edit,{SCE_SQL_NUMBER},number); break;
    case SyntaxLanguage::Ini:
        paintStyles(edit,{SCE_PROPS_COMMENT},comment);
        paintStyles(edit,{SCE_PROPS_SECTION,SCE_PROPS_KEY},keyword); break;
    case SyntaxLanguage::Registry:
        paintStyles(edit,{SCE_REG_COMMENT},comment);
        paintStyles(edit,{SCE_REG_STRING,SCE_REG_VALUENAME},string);
        paintStyles(edit,{SCE_REG_ADDEDKEY,SCE_REG_VALUETYPE},keyword);
        paintStyles(edit,{SCE_REG_HEXDIGIT},number); break;
    case SyntaxLanguage::CMake:
        paintStyles(edit,{SCE_CMAKE_COMMENT},comment);
        paintStyles(edit,{SCE_CMAKE_STRINGDQ,SCE_CMAKE_STRINGLQ,SCE_CMAKE_STRINGRQ},string);
        paintStyles(edit,{SCE_CMAKE_COMMANDS,SCE_CMAKE_PARAMETERS},keyword);
        paintStyles(edit,{SCE_CMAKE_NUMBER},number); break;
    case SyntaxLanguage::Rust:
        paintStyles(edit,{SCE_RUST_COMMENTBLOCK,SCE_RUST_COMMENTLINE,SCE_RUST_COMMENTBLOCKDOC,SCE_RUST_COMMENTLINEDOC},comment);
        paintStyles(edit,{SCE_RUST_STRING,SCE_RUST_STRINGR,SCE_RUST_CHARACTER},string);
        paintStyles(edit,{SCE_RUST_WORD,SCE_RUST_WORD2},keyword); paintStyles(edit,{SCE_RUST_NUMBER},number); break;
    case SyntaxLanguage::Assembly:
        paintStyles(edit,{SCE_ASM_COMMENT,SCE_ASM_COMMENTBLOCK},comment);
        paintStyles(edit,{SCE_ASM_STRING,SCE_ASM_CHARACTER},string);
        paintStyles(edit,{SCE_ASM_CPUINSTRUCTION,SCE_ASM_DIRECTIVE},keyword); paintStyles(edit,{SCE_ASM_NUMBER},number); break;
    case SyntaxLanguage::Scheme:
        paintStyles(edit,{SCE_LISP_COMMENT,SCE_LISP_MULTI_COMMENT},comment);
        paintStyles(edit,{SCE_LISP_STRING},string);
        paintStyles(edit,{SCE_LISP_KEYWORD,SCE_LISP_KEYWORD_KW},keyword); paintStyles(edit,{SCE_LISP_NUMBER},number); break;
    case SyntaxLanguage::Diff:
        paintStyles(edit,{SCE_DIFF_COMMENT,SCE_DIFF_HEADER,SCE_DIFF_POSITION},comment);
        paintStyles(edit,{SCE_DIFF_COMMAND,SCE_DIFF_CHANGED},keyword);
        paintStyles(edit,{SCE_DIFF_ADDED,SCE_DIFF_PATCH_ADD},themeColor(Tone::Added,isDark?RGB(145,185,152):RGB(58,115,72),isDark));
        paintStyles(edit,{SCE_DIFF_DELETED,SCE_DIFF_PATCH_DELETE},themeColor(Tone::Removed,isDark?RGB(196,145,145):RGB(150,70,70),isDark)); break;
    default: break;
    }
}

