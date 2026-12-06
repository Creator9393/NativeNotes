#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "MarkdownEditorLexer.h"
#include "MarkdownTags.h"
#include "MarkdownPreviewInternal.h"
#include "WikiLink.h"
#include "TextUtil.h"
#include "ILexer.h"
#include "SciLexer.h"
#include <algorithm>

namespace {
using Scintilla::IDocument;
// Scintilla moves these document-owned states with inserted/deleted lines.
// Only a prose line or a closing fence is a safe restart boundary.
enum FenceState : int { Prose=0x4d4401, OpenFence, FenceBody, CloseFence, ListProse, IndentedCode };
bool outside(int state) { return state==Prose || state==CloseFence || state==ListProse || state==IndentedCode; }
bool known(int state) { return state>=Prose && state<=IndentedCode; }
// Four-space/tab indentation outside a list is code, not a task. Keep
// the list context on the line state so editing a preceding list marker
// also updates the meaning of following indented lines incrementally.
int proseState(const std::wstring& line,int previous) {
    if(line.find_first_not_of(L" \t")==std::wstring::npos)
        return previous==ListProse || previous==IndentedCode?previous:Prose;
    const auto item=markdownListLine(line);
    if(item.indent>=4 && previous!=ListProse) return IndentedCode;
    return item.valid?ListProse:Prose;
}
struct SourceLine {
    Sci_Position first{},end{};
    std::string bytes;
    size_t contentEnd{};
    std::wstring text() const { return wideUtf8(bytes.substr(0,contentEnd)); }
};
SourceLine sourceLine(IDocument* doc,Sci_Position line) {
    SourceLine result;
    result.first=doc->LineStart(line); result.end=doc->LineStart(line+1);
    if(result.end>result.first) {
        result.bytes.resize(result.end-result.first);
        doc->GetCharRange(result.bytes.data(),result.first,result.end-result.first);
    }
    result.contentEnd=result.bytes.size();
    while(result.contentEnd && (result.bytes[result.contentEnd-1]=='\r' || result.bytes[result.contentEnd-1]=='\n')) --result.contentEnd;
    return result;
}
void style(IDocument* doc,Sci_Position first,Sci_Position end,int value) {
    if(end<=first) return;
    doc->StartStyling(first); doc->SetStyleFor(end-first,static_cast<char>(value));
}
bool stableBoundary(int oldState,int newState) { return oldState==newState || !known(oldState); }

// Normalize the fence body exactly as the reader does, then translate the
// shared lexical byte runs back to the original UTF-8/CRLF editor offsets.
struct CodeLine {
    size_t offset{},length{},sourceOffset{},sourceEnd{};
};
void styleCode(IDocument* doc,Sci_Position first,Sci_Position end,const std::string& code,
               const std::vector<CodeLine>& lines,SyntaxLanguage language) {
    if(end<=first) return;
    if(language==SyntaxLanguage::Plain) { style(doc,first,end,markdownCodeStyle(CodeToken::Text)); return; }
    auto highlighted=highlightCode(language,wideUtf8(code));
    std::vector<char> styles(end-first,static_cast<char>(markdownCodeStyle(CodeToken::Text)));
    const auto& runs=highlighted->byteRuns;
    if(!runs.empty() && runs.back().end==code.size()) {
        size_t r=0;
        for(const auto& line:lines) {
            auto endOffset=line.offset+line.length;
            while(r<runs.size() && runs[r].end<=line.offset) ++r;
            while(r<runs.size() && runs[r].first<endOffset) {
                const auto& run=runs[r];
                auto from=line.sourceOffset+std::max(run.first,line.offset)-line.offset;
                auto to=line.sourceOffset+std::min(run.end,endOffset)-line.offset;
                std::fill(styles.begin()+from,styles.begin()+to,static_cast<char>(markdownCodeStyle(run.token)));
                if(run.end>endOffset) break;
                ++r;
            }
            // An LF in the normalized body corresponds to one or two EOL
            // bytes in the original document. Preserve its semantic style.
            if(line.sourceEnd>line.sourceOffset+line.length && r<runs.size() && runs[r].first<=endOffset)
                std::fill(styles.begin()+line.sourceOffset+line.length,styles.begin()+line.sourceEnd,
                          static_cast<char>(markdownCodeStyle(runs[r].token)));
        }
    }
    // Scintilla compares the style bytes and only notifies for changed ink.
    // Unchanged blocks reuse the bounded shared lexical cache.
    doc->StartStyling(first); doc->SetStyles(end-first,styles.data());
}

class MarkdownEditorLexer final : public Scintilla::ILexer5 {
    Scintilla::ILexer5* lexer;

    void styleProse(IDocument* doc,Sci_Position firstLine,Sci_Position afterLine) {
        const auto start=doc->LineStart(firstLine),end=doc->LineStart(afterLine);
        if(end<=start) return;
        int initial=start>0?doc->StyleAt(start-1):SCE_MARKDOWN_DEFAULT;
        if(markdownFencedCodeStyle(initial) || initial==markdownTagStyle || initial==SCE_MARKDOWN_LINK ||
           initial==markdownLinkStyle || initial==markdownCheckboxStyle)
            initial=SCE_MARKDOWN_LINE_BEGIN;
        lexer->Lex(start,end-start,initial,doc);
        for(auto line=firstLine;line<afterLine;++line) {
            const auto source=sourceLine(doc,line);
            const auto first=source.first,last=source.end;
            if(last<=first) break;
            auto text=source.text();
            // Lexilla styles a bare bracket span as a link. Remove that style,
            // then put it back only for links recognized by the preview parser.
            const bool carriedLink=doc->StyleAt(last-1)==SCE_MARKDOWN_LINK;
            auto bracketStyle=[](int value){
                return value==SCE_MARKDOWN_LINK || value==markdownLinkStyle || value==markdownCheckboxStyle;
            };
            for(auto pos=first;pos<last;) {
                if(!bracketStyle(doc->StyleAt(pos))) { ++pos; continue; }
                auto from=pos++;
                while(pos<last && bracketStyle(doc->StyleAt(pos))) ++pos;
                style(doc,from,pos,SCE_MARKDOWN_DEFAULT);
            }
            if(carriedLink && last<end) lexer->Lex(last,end-last,SCE_MARKDOWN_DEFAULT,doc);
            if(doc->GetLineState(line)==IndentedCode) continue;
            if(source.bytes.find('[')!=std::string::npos) for(size_t i=0;i<text.size();) {
                if(auto code=parseInlineCodeSpan(text,i);code.end!=i) { i=code.end; continue; }
                const auto begin=i;
                auto wiki=parseWikiSpan(text,i);
                auto link=wiki.end==i?parseMarkdownInlineLink(text,i):MarkdownInlineLink{i,{},{}};
                if(wiki.end!=i) i=wiki.end;
                else if(link.end!=i) i=link.end;
                else { ++i; continue; }
                if(wiki.end!=begin && wiki.literal) continue;
                auto from=first+static_cast<Sci_Position>(utf8(text.substr(0,begin)).size());
                auto to=first+static_cast<Sci_Position>(utf8(text.substr(0,i)).size());
                auto ink=doc->StyleAt(from);
                if(ink==SCE_MARKDOWN_CODE || ink==SCE_MARKDOWN_CODE2 || ink==SCE_MARKDOWN_CODEBK) continue;
                style(doc,from,to,markdownLinkStyle);
            }
            for(const auto& tag:markdownTags(text)) {
                auto from=first+static_cast<Sci_Position>(utf8(text.substr(0,tag.first)).size());
                auto to=first+static_cast<Sci_Position>(utf8(text.substr(0,tag.end)).size());
                const auto ink=doc->StyleAt(from);
                if(ink==SCE_MARKDOWN_CODE || ink==SCE_MARKDOWN_CODE2 || ink==SCE_MARKDOWN_CODEBK) continue;
                style(doc,from,to,markdownTagStyle);
            }
            // A task marker is never a link. Highlight only the three
            // bracket bytes after the list prefix, including when the
            // user has just typed the closing bracket at end of line.
            auto task=markdownListLine(text);
            if(!task.checkbox && !text.empty() && text.back()==L']') {
                auto terminal=markdownListLine(text+L' ');
                if(terminal.checkbox && terminal.checkboxAt+5==text.size()) task=terminal;
            }
            if(task.checkbox) {
                auto from=first+static_cast<Sci_Position>(utf8(text.substr(0,task.checkboxAt+2)).size());
                auto ink=doc->StyleAt(from);
                if(ink!=SCE_MARKDOWN_CODE && ink!=SCE_MARKDOWN_CODE2 && ink!=SCE_MARKDOWN_CODEBK &&
                   ink!=markdownLinkStyle)
                    style(doc,from,from+static_cast<Sci_Position>(utf8(text.substr(task.checkboxAt+2,3)).size()),markdownCheckboxStyle);
            }
        }
    }

    bool styleFence(IDocument* doc,Sci_Position& line,const CodeFence& fence,const SourceLine& opener,const std::wstring& text) {
        style(doc,opener.first,opener.end,markdownFenceStyle);
        doc->SetLineState(line++,OpenFence);
        const auto bodyStart=opener.end;
        std::string normalized;
        std::vector<CodeLine> lines;
        auto language=codeFenceLanguage(text.substr(fence.indent+fence.length)).syntax;
        while(doc->LineStart(line)<doc->Length()) {
            const auto body=sourceLine(doc,line);
            // Check only possible closing markers; most code lines need no
            // individual UTF-16 conversion before the shared lexer runs.
            auto marker=body.bytes.find_first_not_of(' ');
            if(marker<=3 && marker<body.contentEnd && body.bytes[marker]==fence.marker && closingFence(body.text(),fence)) {
                styleCode(doc,bodyStart,body.first,normalized,lines,language);
                style(doc,body.first,body.end,markdownFenceStyle);
                return stableBoundary(doc->SetLineState(line++,CloseFence),CloseFence);
            }
            size_t indent=0;
            while(indent<fence.indent && indent<body.contentEnd && body.bytes[indent]==' ') ++indent;
            lines.push_back({normalized.size(),body.contentEnd-indent,static_cast<size_t>(body.first-bodyStart)+indent,
                             static_cast<size_t>(body.end-bodyStart)});
            normalized.append(body.bytes,indent,body.contentEnd-indent);
            if(body.contentEnd<body.bytes.size()) normalized+='\n';
            doc->SetLineState(line++,FenceBody);
        }
        styleCode(doc,bodyStart,doc->Length(),normalized,lines,language);
        return true;
    }
public:
    explicit MarkdownEditorLexer(Scintilla::ILexer5* lexer) : lexer(lexer) {}
    int SCI_METHOD Version() const override { return lexer->Version(); }
    void SCI_METHOD Release() override { lexer->Release(); delete this; }
    void SCI_METHOD Lex(Sci_PositionU start,Sci_Position length,int,IDocument* doc) override {
        const auto requestedEnd=static_cast<Sci_Position>(start)+length;
        auto line=doc->LineFromPosition(start);
        // An edit inside a multiline comment/string must resume from its
        // fence opener, not a mid-code lexer state. For a structural fence
        // edit keep going until the old and new outside states synchronize.
        while(line>0 && !outside(doc->GetLineState(line-1))) --line;
        while(doc->LineStart(line)<doc->Length()) {
            auto source=sourceLine(doc,line);
            auto text=source.text();
            auto fence=openingFence(text);
            bool stable=false;
            if(fence.marker) stable=styleFence(doc,line,fence,source,text);
            else {
                const auto first=line;
                auto context=line>0?doc->GetLineState(line-1):Prose;
                do {
                    const auto state=proseState(text,context);
                    stable=stableBoundary(doc->SetLineState(line++,state),state);
                    context=state;
                    if(doc->LineStart(line)>=doc->Length() || (stable && doc->LineStart(line)>=requestedEnd)) break;
                    source=sourceLine(doc,line); text=source.text();
                } while(!openingFence(text).marker);
                styleProse(doc,first,line);
            }
            if(stable && doc->LineStart(line)>=requestedEnd) break;
        }
        doc->StartStyling(doc->LineStart(line));
    }
    const char * SCI_METHOD PropertyNames() override { return lexer->PropertyNames(); }
    int SCI_METHOD PropertyType(const char *name) override { return lexer->PropertyType(name); }
    const char * SCI_METHOD DescribeProperty(const char *name) override { return lexer->DescribeProperty(name); }
    Sci_Position SCI_METHOD PropertySet(const char *key, const char *val) override { return lexer->PropertySet(key, val); }
    const char * SCI_METHOD DescribeWordListSets() override { return lexer->DescribeWordListSets(); }
    Sci_Position SCI_METHOD WordListSet(int n, const char *wl) override { return lexer->WordListSet(n, wl); }
    void SCI_METHOD Fold(Sci_PositionU startPos, Sci_Position lengthDoc, int initStyle, Scintilla::IDocument *pAccess) override { lexer->Fold(startPos, lengthDoc, initStyle, pAccess); }
    void * SCI_METHOD PrivateCall(int operation, void *pointer) override { return lexer->PrivateCall(operation, pointer); }
    int SCI_METHOD LineEndTypesSupported() override { return lexer->LineEndTypesSupported(); }
    int SCI_METHOD AllocateSubStyles(int styleBase, int numberStyles) override { return lexer->AllocateSubStyles(styleBase, numberStyles); }
    int SCI_METHOD SubStylesStart(int styleBase) override { return lexer->SubStylesStart(styleBase); }
    int SCI_METHOD SubStylesLength(int styleBase) override { return lexer->SubStylesLength(styleBase); }
    int SCI_METHOD StyleFromSubStyle(int subStyle) override { return lexer->StyleFromSubStyle(subStyle); }
    int SCI_METHOD PrimaryStyleFromStyle(int style) override { return lexer->PrimaryStyleFromStyle(style); }
    void SCI_METHOD FreeSubStyles() override { lexer->FreeSubStyles(); }
    void SCI_METHOD SetIdentifiers(int style, const char *identifiers) override { lexer->SetIdentifiers(style, identifiers); }
    int SCI_METHOD DistanceToSecondaryStyles() override { return lexer->DistanceToSecondaryStyles(); }
    const char * SCI_METHOD GetSubStyleBases() override { return lexer->GetSubStyleBases(); }
    int SCI_METHOD NamedStyles() override { return lexer->NamedStyles(); }
    const char * SCI_METHOD NameOfStyle(int style) override { return lexer->NameOfStyle(style); }
    const char * SCI_METHOD TagsOfStyle(int style) override { return lexer->TagsOfStyle(style); }
    const char * SCI_METHOD DescriptionOfStyle(int style) override { return lexer->DescriptionOfStyle(style); }
    int SCI_METHOD GetIdentifier() override { return lexer->GetIdentifier(); }
    const char * SCI_METHOD GetName() override { return lexer->GetName(); }
    const char * SCI_METHOD PropertyGet(const char *key) override { return lexer->PropertyGet(key); }
};
}
void* wrapMarkdownEditorLexer(void* lexer) {
    return lexer?new MarkdownEditorLexer(static_cast<Scintilla::ILexer5*>(lexer)):nullptr;
}
