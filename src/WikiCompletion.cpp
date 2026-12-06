#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "ThemePalette.h"
#include "WikiCompletion.h"
#include "TagSearch.h"
#include "MarkdownTags.h"
#include "MarkdownEditorLexer.h"
#include "LargeDocument.h"
#include "NoteLinks.h"
#include "AppState.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include "SyntaxHighlight.h"
#include "TextUtil.h"
#include "VaultSearchInternal.h"
#include "WikiLink.h"
#include <algorithm>

std::vector<std::wstring> wikiCompletionOptions(const VaultIndexSnapshot& index,const std::wstring& query,
                                                const std::filesystem::path& source) {
    std::vector<std::wstring> options;
    const auto fragment=query.find(L'#');
    const auto filter=pathKey(fragment==std::wstring::npos?query:query.substr(fragment+1));
    auto add=[&](const std::wstring& value) {
        if(value.find_first_of(L"[]|\x1e\x1f\r\n") == std::wstring::npos &&
           pathKey(value).find(filter)!=std::wstring::npos) options.push_back(value);
    };
    if(fragment==std::wstring::npos) {
        std::unordered_map<std::wstring,size_t> counts;
        for(const auto& entry:index.files) {
            const auto& file=*entry.second;
            if(file.searchable && _wcsicmp(file.path.extension().c_str(),L".md")==0)
                ++counts[pathKey(file.path.stem().wstring())];
        }
        for(const auto& entry:index.files) {
            const auto& file=*entry.second;
            if(!file.searchable || _wcsicmp(file.path.extension().c_str(),L".md")!=0) continue;
            auto stem=file.path.stem().wstring();
            if(counts[pathKey(stem)]==1) add(stem);
            else {
                auto relative=file.path.lexically_relative(index.root);
                relative.replace_extension();
                add(relative.generic_wstring());
            }
        }
    } else {
        auto target=indexedNotePath(index,query.substr(0,fragment),source);
        auto it=index.files.find(pathKey(target.lexically_normal().wstring()));
        if(it!=index.files.end()) for(const auto& title:it->second->headings) add(title);
    }
    std::sort(options.begin(),options.end(),[&](const auto& a,const auto& b) {
        auto ka=pathKey(a),kb=pathKey(b);
        bool pa=ka.rfind(filter,0)==0,pb=kb.rfind(filter,0)==0;
        return pa!=pb?pa:ka<kb;
    });
    options.erase(std::unique(options.begin(),options.end(),[](const auto& a,const auto& b){
        return _wcsicmp(a.c_str(),b.c_str())==0;
    }),options.end());
    if(options.size()>100) options.resize(100);
    return options;
}
namespace {
struct CompletionContext {
    LRESULT first{},last{},replaceEnd{};
    std::string query;
    bool tag{};
};
bool readContext(HWND edit,CompletionContext& context) {
    if(largeDocument(edit)) return false;
    auto caret=sci(edit,SCI_GETCURRENTPOS);
    auto line=sci(edit,SCI_LINEFROMPOSITION,caret);
    auto first=sci(edit,SCI_POSITIONFROMLINE,line);
    auto end=sci(edit,SCI_GETLINEENDPOSITION,line);
    if(caret<first+1 || end-first>65536 || sci(edit,SCI_GETANCHOR)!=caret) return false;
    std::string text(static_cast<size_t>(end-first)+1,'\0');
    Sci_TextRangeFull range{{first,end},text.data()};
    sci(edit,SCI_GETTEXTRANGEFULL,0,reinterpret_cast<LPARAM>(&range));
    text.resize(end-first);
    std::string prefix=text.substr(0,caret-first);
    auto fenced=[&](LRESULT pos) {
        if(markdownFencedCodeStyle(static_cast<int>(sci(edit,SCI_GETSTYLEAT,pos)))) return true;
        // The inserted byte may not have been styled yet. Use the shared
        // fence parser for actual completion candidates in that case.
        auto size=sci(edit,SCI_GETLENGTH);
        std::string document(static_cast<size_t>(size)+1,'\0');
        sci(edit,SCI_GETTEXT,document.size(),reinterpret_cast<LPARAM>(document.data()));
        document.resize(size);
        return markdownTagInFence(document,pos);
    };
    auto wikiContext=[&]() {
    auto start=prefix.rfind("[[");
    if(start==std::string::npos || (start && (prefix[start-1]=='!' || prefix[start-1]=='\\'))) return false;
    const auto style=sci(edit,SCI_GETSTYLEAT,first+start);
    if(style==SCE_MARKDOWN_CODE || style==SCE_MARKDOWN_CODE2 || style==SCE_MARKDOWN_CODEBK ||
       std::count(prefix.begin(),prefix.begin()+start,'\x60')%2) return false;
    auto query=prefix.substr(start+2);
    if(query.find_first_of("[]|")!=std::string::npos) return false;
    if(fenced(first+start)) return false;
    auto span=parseWikiSpan(wideUtf8(text.substr(start)),0);
    auto replaceEnd=caret;
    if(!span.literal) replaceEnd=first+start+utf8(wideUtf8(text.substr(start)).substr(0,span.end)).size();
    auto hash=query.find('#');
    auto entered=hash==std::string::npos?query.size():query.size()-hash-1;
    context={caret-static_cast<LRESULT>(entered),caret,replaceEnd,std::move(query),false};
    return true;
    };
    if(wikiContext()) return true;
    const auto widePrefix=wideUtf8(prefix);
    auto tags=markdownTags(widePrefix,true);
    if(tags.empty() || tags.back().end!=widePrefix.size()) return false;
    const auto& tag=tags.back();
    auto position=first+static_cast<LRESULT>(utf8(widePrefix.substr(0,tag.first)).size());
    const auto style=sci(edit,SCI_GETSTYLEAT,position);
    if(style==SCE_MARKDOWN_CODE || style==SCE_MARKDOWN_CODE2 || style==SCE_MARKDOWN_CODEBK) return false;
    if(fenced(position)) return false;
    auto replaceEnd=caret;
    auto whole=wideUtf8(text);
    for(const auto& fullTag:markdownTags(whole,true)) if(fullTag.first==tag.first) {
        replaceEnd=first+static_cast<LRESULT>(utf8(whole.substr(0,fullTag.end)).size()); break;
    }
    context={position,caret,replaceEnd,utf8(tag.name),true};
    return true;
}
}
void refreshWikiCompletion(HWND edit) {
    if(active<0 || readMode || documents[active].edit!=edit ||
       effectiveLanguage(documents[active])!=SyntaxLanguage::Markdown) return;
    auto index=currentVaultIndex();
    CompletionContext context;
    if(!readContext(edit,context) || (!index && !context.tag)) { sci(edit,SCI_AUTOCCANCEL); return; }
    auto options=context.tag?tagCompletionOptions(wideUtf8(context.query)):
        wikiCompletionOptions(*index,wideUtf8(context.query),documents[active].path);
    std::string menu;
    for(const auto& option:options) {
        if(!menu.empty()) menu+='\x1f';
        menu+=utf8(option);
    }
    if(menu.empty()) { sci(edit,SCI_AUTOCCANCEL); return; }
    sci(edit,SCI_AUTOCSETSEPARATOR,0x1f);
    sci(edit,SCI_AUTOCSETTYPESEPARATOR,0x1e);
    sci(edit,SCI_AUTOCSETORDER,SC_ORDER_CUSTOM);
    sci(edit,SCI_AUTOCSETIGNORECASE,TRUE);
    sci(edit,SCI_AUTOCSETAUTOHIDE,FALSE);
    sci(edit,SCI_AUTOCSETMAXHEIGHT,9);
    sci(edit,SCI_AUTOCSETCANCELATSTART,FALSE);
    themeWikiCompletion(edit);
    sci(edit,SCI_AUTOCSHOW,0,reinterpret_cast<LPARAM>(menu.c_str()));
}
void themeWikiCompletion(HWND edit) {
    const COLORREF foreground=themeColor(Tone::Text,dark?RGB(232,232,232):RGB(30,30,30),dark);
    const COLORREF background=themeColor(Tone::Body,dark?RGB(37,37,38):RGB(255,255,255),dark);
    const COLORREF selected=themeColor(Tone::Selection,dark?RGB(43,79,112):RGB(0,103,192),dark);
    sci(edit,SCI_SETELEMENTCOLOUR,SC_ELEMENT_LIST,foreground|0xff000000u);
    sci(edit,SCI_SETELEMENTCOLOUR,SC_ELEMENT_LIST_BACK,background|0xff000000u);
    sci(edit,SCI_SETELEMENTCOLOUR,SC_ELEMENT_LIST_SELECTED,themeColor(Tone::Text,RGB(255,255,255))|0xff000000u);
    sci(edit,SCI_SETELEMENTCOLOUR,SC_ELEMENT_LIST_SELECTED_BACK,selected|0xff000000u);
}
bool handleWikiCompletionNotify(NMHDR* notification) {
    if(active<0 || readMode || documents[active].edit!=notification->hwndFrom ||
       effectiveLanguage(documents[active])!=SyntaxLanguage::Markdown) return false;
    auto edit=notification->hwndFrom;
    auto* event=reinterpret_cast<SCNotification*>(notification);
    if(notification->code==SCN_AUTOCSELECTION && event->text) {
        CompletionContext context;
        std::string completed(event->text);
        sci(edit,SCI_AUTOCCANCEL);
        if(readContext(edit,context)) { 
            if(!context.tag) completed+="]]";
            sci(edit,SCI_BEGINUNDOACTION);
            sci(edit,SCI_SETTARGETRANGE,context.first,context.replaceEnd);
            sci(edit,SCI_REPLACETARGET,completed.size(),reinterpret_cast<LPARAM>(completed.c_str()));
            sci(edit,SCI_GOTOPOS,context.first+completed.size());
            sci(edit,SCI_ENDUNDOACTION);
        }
        return true;
    }
    if(notification->code==SCN_CHARADDED || notification->code==SCN_AUTOCCHARDELETED) {
        refreshWikiCompletion(edit);
        return true;
    }
    return false;
}
