#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "CodeHighlight.h"
#include "CodeLexerDocument.h"
#include "AppState.h"
#include "TextUtil.h"
#include "SciLexer.h"
#include <array>
#include <cctype>
#include <cwctype>
#include <string_view>

namespace {
using Lang=SyntaxLanguage;
using Token=CodeToken;
using Roles=std::array<Token,256>;
using Identifiers=std::array<bool,256>;

bool hasTag(std::string_view tags,std::string_view tag) {
    for(size_t start=0;start<tags.size();) {
        auto end=tags.find(' ',start);
        if(end==std::string_view::npos) end=tags.size();
        if(tags.substr(start,end-start)==tag) return true;
        start=end+1;
    }
    return false;
}
void mapStyles(Lang language,Scintilla::ILexer5& lexer,Roles& roles,Identifiers& identifiers) {
    for(int i=0;i<lexer.NamedStyles() && i<256;++i) {
        const auto* tags=lexer.TagsOfStyle(i);
        if(!tags) continue;
        std::string_view value(tags);
        identifiers[i]=hasTag(value,"identifier");
        if(hasTag(value,"comment")) roles[i]=Token::Comment;
        else if(hasTag(value,"string") || hasTag(value,"regex") || hasTag(value,"template")) roles[i]=Token::String;
        else if(hasTag(value,"numeric")) roles[i]=Token::Number;
        else if(hasTag(value,"keyword") || hasTag(value,"tag") || hasTag(value,"preprocessor")) roles[i]=Token::Keyword;
        else if(hasTag(value,"attribute")) roles[i]=Token::Property;
    }
    auto mark=[&](Token token,std::initializer_list<int> styles){ for(int style:styles) roles[style]=token; };
    auto id=[&](std::initializer_list<int> styles){ for(int style:styles) identifiers[style]=true; };
    // Several of Lexilla's older lexers do not expose semantic style tags.
    // Map their documented style constants rather than guessing from text.
    switch(language) {
    case Lang::Python:
        mark(Token::Function,{SCE_P_DEFNAME}); mark(Token::Property,{SCE_P_CLASSNAME});
        id({SCE_P_IDENTIFIER,SCE_P_ATTRIBUTE}); break;
    case Lang::Rust: mark(Token::Function,{SCE_RUST_MACRO}); break;
    case Lang::Batch:
        mark(Token::Function,{SCE_BAT_COMMAND}); mark(Token::Property,{SCE_BAT_LABEL,SCE_BAT_IDENTIFIER}); break;
    case Lang::PowerShell:
        mark(Token::Comment,{SCE_POWERSHELL_COMMENT,SCE_POWERSHELL_COMMENTSTREAM,SCE_POWERSHELL_COMMENTDOCKEYWORD});
        mark(Token::Keyword,{SCE_POWERSHELL_KEYWORD});
        mark(Token::String,{SCE_POWERSHELL_STRING,SCE_POWERSHELL_CHARACTER,SCE_POWERSHELL_HERE_STRING,SCE_POWERSHELL_HERE_CHARACTER});
        mark(Token::Number,{SCE_POWERSHELL_NUMBER});
        mark(Token::Function,{SCE_POWERSHELL_CMDLET,SCE_POWERSHELL_FUNCTION,SCE_POWERSHELL_ALIAS});
        mark(Token::Property,{SCE_POWERSHELL_VARIABLE}); id({SCE_POWERSHELL_IDENTIFIER}); break;
    case Lang::Json:
        mark(Token::Comment,{SCE_JSON_LINECOMMENT,SCE_JSON_BLOCKCOMMENT});
        mark(Token::Keyword,{SCE_JSON_KEYWORD,SCE_JSON_LDKEYWORD});
        mark(Token::String,{SCE_JSON_STRING,SCE_JSON_STRINGEOL,SCE_JSON_ESCAPESEQUENCE,SCE_JSON_URI});
        mark(Token::Number,{SCE_JSON_NUMBER}); mark(Token::Property,{SCE_JSON_PROPERTYNAME}); break;
    case Lang::Yaml:
        mark(Token::Comment,{SCE_YAML_COMMENT}); mark(Token::Keyword,{SCE_YAML_KEYWORD,SCE_YAML_DOCUMENT});
        mark(Token::String,{SCE_YAML_TEXT,SCE_YAML_REFERENCE}); mark(Token::Number,{SCE_YAML_NUMBER});
        mark(Token::Property,{SCE_YAML_IDENTIFIER}); break;
    case Lang::Css:
        mark(Token::Comment,{SCE_CSS_COMMENT});
        mark(Token::Keyword,{SCE_CSS_TAG,SCE_CSS_CLASS,SCE_CSS_ID,SCE_CSS_DIRECTIVE,SCE_CSS_PSEUDOCLASS,SCE_CSS_UNKNOWN_PSEUDOCLASS,SCE_CSS_PSEUDOELEMENT,SCE_CSS_IMPORTANT,SCE_CSS_GROUP_RULE});
        mark(Token::Property,{SCE_CSS_IDENTIFIER,SCE_CSS_UNKNOWN_IDENTIFIER,SCE_CSS_IDENTIFIER2,SCE_CSS_IDENTIFIER3,SCE_CSS_ATTRIBUTE,SCE_CSS_VARIABLE,SCE_CSS_EXTENDED_IDENTIFIER});
        mark(Token::String,{SCE_CSS_DOUBLESTRING,SCE_CSS_SINGLESTRING,SCE_CSS_VALUE}); break;
    case Lang::Sql:
        mark(Token::Comment,{SCE_SQL_COMMENT,SCE_SQL_COMMENTLINE,SCE_SQL_COMMENTDOC,SCE_SQL_COMMENTLINEDOC,SCE_SQL_COMMENTDOCKEYWORD,SCE_SQL_SQLPLUS_COMMENT});
        mark(Token::Keyword,{SCE_SQL_WORD,SCE_SQL_WORD2,SCE_SQL_SQLPLUS});
        mark(Token::String,{SCE_SQL_STRING,SCE_SQL_CHARACTER,SCE_SQL_QUOTEDIDENTIFIER,SCE_SQL_QOPERATOR});
        mark(Token::Number,{SCE_SQL_NUMBER}); id({SCE_SQL_IDENTIFIER}); break;
    case Lang::Markdown:
        for(int i=SCE_MARKDOWN_HEADER1;i<=SCE_MARKDOWN_HEADER6;++i) roles[i]=Token::Keyword;
        mark(Token::Keyword,{SCE_MARKDOWN_ULIST_ITEM,SCE_MARKDOWN_OLIST_ITEM,SCE_MARKDOWN_BLOCKQUOTE,SCE_MARKDOWN_HRULE,SCE_MARKDOWN_STRONG1,SCE_MARKDOWN_STRONG2});
        mark(Token::String,{SCE_MARKDOWN_CODE,SCE_MARKDOWN_CODE2,SCE_MARKDOWN_CODEBK,SCE_MARKDOWN_FRONT});
        mark(Token::Property,{SCE_MARKDOWN_LINK,SCE_MARKDOWN_FRONT_KEY}); break;
    default: break;
    }
}
bool wordByte(unsigned char c) { return c>=128 || std::isalnum(c) || c=='_'; }
bool horizontalSpace(char c) { return c==' ' || c=='\t'; }
void supplementStyles(Lang language,const std::string& source,const std::vector<unsigned char>& styles,
                      const Identifiers& ids,std::vector<Token>& roles) {
    for(size_t i=0;i<source.size();) {
        auto end=i+1;
        while(end<source.size() && styles[end]==styles[i]) ++end;
        if(ids[styles[i]] && roles[i]==Token::Text) {
            // Lexilla recognizes identifiers. Color calls/definitions when
            // followed by '(', without reinterpreting strings or comments.
            size_t after=end;
            while(after<source.size() && horizontalSpace(source[after])) ++after;
            size_t before=i;
            while(before && horizontalSpace(source[before-1])) --before;
            size_t word=before;
            while(word && wordByte(source[word-1])) --word;
            const auto prior=std::string_view(source).substr(word,before-word);
            if((after<source.size() && source[after]=='(') || prior=="function" || prior=="fn" || prior=="def")
                std::fill(roles.begin()+i,roles.begin()+end,Token::Function);
        }
        i=end;
    }
    if(language!=Lang::Batch && language!=Lang::Yaml && language!=Lang::Css) return;
    for(size_t i=0;i<source.size();) {
        // Batch and YAML leave quoted arguments/scalars partly unclassified.
        if((language==Lang::Batch || language==Lang::Yaml) && roles[i]==Token::Text &&
           (source[i]=='"' || (language==Lang::Yaml && source[i]=='\''))) {
            auto end=i+1;
            while(end<source.size() && source[end]!='\n' && roles[end]!=Token::Comment) {
                if(source[end++]==source[i]) break;
            }
            std::fill(roles.begin()+i,roles.begin()+end,Token::String); i=end; continue;
        }
        const bool numeric=language==Lang::Css?styles[i]==SCE_CSS_VALUE:language==Lang::Batch && roles[i]==Token::Text;
        if(numeric && std::isdigit(static_cast<unsigned char>(source[i])) &&
           (!i || (!wordByte(source[i-1]) && source[i-1]!='#'))) {
            auto end=i+1;
            while(end<source.size() && (std::isdigit(static_cast<unsigned char>(source[end])) || source[end]=='.')) ++end;
            std::fill(roles.begin()+i,roles.begin()+end,Token::Number); i=end; continue;
        }
        ++i;
    }
}

struct ReleaseLexer { void operator()(Scintilla::ILexer5* lexer) const { if(lexer) lexer->Release(); } };
struct CacheEntry { Lang language; size_t hash{},used{},bytes{}; std::shared_ptr<const HighlightedCode> value; };
std::vector<CacheEntry> cache;
CodeCacheStats stats;
size_t revision{};

std::shared_ptr<const HighlightedCode> lexCode(Lang language,const std::wstring& code) {
    auto result=std::make_shared<HighlightedCode>(); result->code=code;
    auto bytes=utf8(code);
    const auto original=bytes.size();
    auto plain=[&]() {
        if(!code.empty()) result->runs={{0,code.size(),Token::Text}};
        if(original) result->byteRuns={{0,original,Token::Text}};
        return result;
    };
    auto name=syntaxLexerName(language);
    if(!name || !createLexer || code.empty()) return plain();
    std::unique_ptr<Scintilla::ILexer5,ReleaseLexer> lexer(static_cast<Scintilla::ILexer5*>(createLexer(name)));
    if(!lexer) return plain();
    for(int list=0;list<2;++list) if(auto words=syntaxKeywordList(language,list)) lexer->WordListSet(list,words);
    if(language==Lang::JavaScript || language==Lang::TypeScript) lexer->PropertySet("lexer.cpp.backquoted.strings","1");
    if(language==Lang::Markdown) lexer->PropertySet("lexer.markdown.header.eolfill","1");
    if(bytes.empty() || bytes.back()!='\n') bytes+='\n';
    CodeLexerDocument document(bytes);
    ++stats.lexed;
    lexer->Lex(0,document.Length(),0,&document);
    if(!document.succeeded()) return plain();
    Roles map{}; Identifiers ids{}; mapStyles(language,*lexer,map,ids);
    std::vector<Token> roles(bytes.size());
    for(size_t i=0;i<roles.size();++i) roles[i]=map[document.styles[i]];
    supplementStyles(language,bytes,document.styles,ids,roles);
    // Keep complete UTF-8 characters (including surrogate pairs) in one run.
    for(size_t i=0,offset=0;i<code.size() && offset<original;) {
        const auto begin=i,byteBegin=offset; const auto token=roles[offset];
        Sci_Position width=1;
        const auto character=document.GetCharacterAndWidth(static_cast<Sci_Position>(offset),&width);
        i+=(character>0xffff && i+1<code.size())?2:1;
        offset+=static_cast<size_t>((std::max)(Sci_Position(1),width));
        if(!result->runs.empty() && result->runs.back().token==token) {
            result->runs.back().end=i;
            result->byteRuns.back().end=offset;
        } else {
            result->runs.push_back({begin,i,token});
            result->byteRuns.push_back({byteBegin,offset,token});
        }
    }
    if(result->runs.empty()) return plain();
    result->runs.back().end=code.size();
    result->byteRuns.back().end=original;
    return result;
}
}

CodeLanguage codeFenceLanguage(const std::wstring& info) {
    auto first=info.find_first_not_of(L" \t");
    if(first==std::wstring::npos) return {};
    auto label=info.substr(first,info.find_first_of(L" \t",first)-first);
    // The display label is clipped in the header; do not retain arbitrary metadata.
    if(label.size()>128) label.resize(128);
    auto word=label;
    for(auto& ch:word) ch=static_cast<wchar_t>(std::towlower(ch));
    struct Alias { const wchar_t* name; Lang language; };
    static constexpr Alias aliases[]={
        {L"py",Lang::Python},{L"python",Lang::Python},{L"python3",Lang::Python},
        {L"js",Lang::JavaScript},{L"javascript",Lang::JavaScript},{L"jsx",Lang::JavaScript},{L"ts",Lang::TypeScript},{L"typescript",Lang::TypeScript},{L"tsx",Lang::TypeScript},
        {L"c",Lang::C},{L"cpp",Lang::Cpp},{L"c++",Lang::Cpp},{L"cc",Lang::Cpp},{L"cxx",Lang::Cpp},{L"h",Lang::Cpp},{L"hpp",Lang::Cpp},
        {L"c#",Lang::CSharp},{L"cs",Lang::CSharp},{L"csharp",Lang::CSharp},{L"java",Lang::Java},{L"rust",Lang::Rust},{L"rs",Lang::Rust},
        {L"json",Lang::Json},{L"jsonc",Lang::Json},{L"yaml",Lang::Yaml},{L"yml",Lang::Yaml},{L"html",Lang::Html},{L"htm",Lang::Html},{L"css",Lang::Css},{L"sql",Lang::Sql},
        {L"powershell",Lang::PowerShell},{L"ps1",Lang::PowerShell},{L"pwsh",Lang::PowerShell},{L"ps",Lang::PowerShell},
        {L"bat",Lang::Batch},{L"batch",Lang::Batch},{L"cmd",Lang::Batch},{L"dos",Lang::Batch},
        {L"bash",Lang::Bash},{L"sh",Lang::Bash},{L"shell",Lang::Bash},{L"zsh",Lang::Bash},
        {L"md",Lang::Markdown},{L"markdown",Lang::Markdown},{L"xml",Lang::Xml},{L"lua",Lang::Lua},{L"php",Lang::Php},{L"ini",Lang::Ini},{L"reg",Lang::Registry},
        {L"cmake",Lang::CMake},{L"asm",Lang::Assembly},{L"scheme",Lang::Scheme},{L"lisp",Lang::Scheme},{L"diff",Lang::Diff},{L"patch",Lang::Diff}
    };
    for(const auto& alias:aliases) if(word==alias.name) return {alias.language,languageLabel(alias.language)};
    return {Lang::Plain,label};
}

std::shared_ptr<const HighlightedCode> highlightCode(Lang language,const std::wstring& code) {
    if(language!=Lang::Plain && !createLexer) return lexCode(language,code);
    const auto hash=std::hash<std::wstring_view>{}(code);
    for(auto& entry:cache) if(entry.language==language && entry.hash==hash && entry.value->code==code) {
        entry.used=++revision; ++stats.hits; return entry.value;
    }
    auto value=lexCode(language,code);
    const size_t bytes=value->code.capacity()*sizeof(wchar_t)+(value->runs.capacity()+value->byteRuns.capacity())*sizeof(CodeRun)+sizeof(CacheEntry);
    // Split readers retain the current code even after eviction; the shared
    // cache itself has a fixed budget and no dependence on theme or HWND.
    if(bytes<=codeCacheBudget) {
        while(!cache.empty() && (stats.bytes+bytes>codeCacheBudget || cache.size()>=384)) {
            auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){return a.used<b.used;});
            stats.bytes-=oldest->bytes; cache.erase(oldest);
        }
        cache.push_back({language,hash,++revision,bytes,value}); stats.bytes+=bytes; stats.entries=cache.size();
    }
    return value;
}
CodeCacheStats codeHighlightCacheStats() { return stats; }
void clearCodeHighlightCache() { cache.clear(); stats={}; revision=0; }
