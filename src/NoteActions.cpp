#define UNICODE
#define _UNICODE
#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>
#include <utility>
#include "Scintilla.h"
#include "TextUtil.h"
#include "AppState.h"
#include "Documents.h"
#include "NoteActions.h"
#include "MarkdownBlocks.h"
#include <string_view>
#include <cctype>

namespace {
enum class InlineFormat { Bold,Italic,Strike,Code,Link };
using Text=std::string_view;
bool space(char c) { return c==' ' || c=='\t'; }
bool wordByte(unsigned char c) { return c>=0x80 || std::isalnum(c)!=0; }
size_t skipSpace(Text line,size_t at) {
    while(at<line.size() && space(line[at])) ++at;
    return at;
}
size_t run(Text line,size_t at,char c) {
    size_t end=at;
    while(end<line.size() && line[end]==c) ++end;
    return end-at;
}
bool escaped(Text line,size_t at) {
    size_t count=0;
    while(at && line[at-1]=='\\') { --at; ++count; }
    return count%2!=0;
}
bool boundary(Text line,size_t at) { return at==line.size() || space(line[at]); }
size_t listEnd(Text line,size_t at) {
    if(at>=line.size()) return at;
    if((line[at]=='-' || line[at]=='+' || line[at]=='*') && boundary(line,at+1))
        return skipSpace(line,at+1);
    if(line.substr(at,3)=="\xe2\x80\xa2" && boundary(line,at+3)) return skipSpace(line,at+3);
    size_t end=at;
    while(end<line.size() && line[end]>='0' && line[end]<='9' && end-at<9) ++end;
    if(end>at && end<line.size() && (line[end]=='.' || line[end]==')') && boundary(line,end+1))
        return skipSpace(line,end+1);
    return at;
}
size_t taskEnd(Text line,size_t at) {
    if(at+2>=line.size() || line[at]!='[') return at;
    auto close=line.find(']',at+1);
    if(close==Text::npos || close==at+1 || close-at>5 || !boundary(line,close+1)) return at;
    auto mark=wideUtf8(std::string(line.substr(at+1,close-at-1)));
    if(mark.size()!=1) return at;
    return skipSpace(line,close+1);
}
struct Body { size_t first{},last{}; };
Body inlineBody(Text line) {
    size_t at=skipSpace(line,0),end=line.size();
    while(end>at && space(line[end-1])) --end;
    // A thematic break is structural even when it contains spaced markers.
    if(at<end && (line[at]=='-' || line[at]=='*' || line[at]=='_')) {
        size_t marks=0,i=at;
        for(;i<end && (line[i]==line[at] || space(line[i]));++i) if(line[i]==line[at]) ++marks;
        if(i==end && marks>=3) return {end,end};
    }
    bool quoted=false,heading=false;
    for(;;) {
        if(at<end && line[at]=='>') {
            quoted=true; at=skipSpace(line,at+1); continue;
        }
        auto next=listEnd(line,at);
        if(next!=at) {
            // Consume nested list prefixes too, including the application's
            // ordered-prefix task rows (1. - [x]).
            at=next;
            auto task=taskEnd(line,at);
            if(task!=at) { at=task; break; } // The task's text may start with "1. ".
            continue;
        }
        if(quoted && line.substr(at,2)=="[!") {
            const auto close=line.find(']',at+2);
            if(close!=Text::npos && boundary(line,close+1)) {
                auto marker=wideUtf8(std::string(line.substr(at+2,close-at-2)));
                if(_wcsicmp(marker.c_str(),L"note")==0 || _wcsicmp(marker.c_str(),L"tip")==0 ||
                   _wcsicmp(marker.c_str(),L"warning")==0 || _wcsicmp(marker.c_str(),L"important")==0 ||
                   _wcsicmp(marker.c_str(),L"caution")==0) at=skipSpace(line,close+1);
            }
        }
        auto hashes=run(line,at,'#');
        if(hashes && hashes<=6 && boundary(line,at+hashes)) {
            heading=true; at=skipSpace(line,at+hashes);
        }
        break;
    }
    if(heading && end>at && line[end-1]=='#') {
        auto hashes=end;
        while(hashes>at && line[hashes-1]=='#') --hashes;
        if(hashes>at && space(line[hashes-1])) {
            end=hashes;
            while(end>at && space(line[end-1])) --end;
        }
    }
    return {at,(std::max)(at,end)};
}
std::string editorRange(HWND edit,LRESULT first,LRESULT last) {
    if(last<=first) return {};
    std::string bytes(static_cast<size_t>(last-first)+1,'\0');
    Sci_TextRangeFull range{{first,last},bytes.data()};
    sci(edit,SCI_GETTEXTRANGEFULL,0,reinterpret_cast<LPARAM>(&range));
    bytes.resize(static_cast<size_t>(last-first));
    return bytes;
}
bool fenceLine(Text line,CodeFence& fence) {
    auto pos=skipSpace(line,0);
    if(pos>3 || pos>=line.size() || (line[pos]!='`' && line[pos]!='~')) return false;
    if(run(line,pos,line[pos])<3) return false;
    auto wide=wideUtf8(std::string(line));
    if(fence.marker) {
        if(closingFence(wide,fence)) fence={};
        return true;
    }
    fence=openingFence(wide);
    return fence.marker!=0;
}
CodeFence precedingFence(HWND edit,LRESULT firstLine) {
    CodeFence fence{};
    for(LRESULT line=0;line<firstLine;++line) {
        auto start=sci(edit,SCI_POSITIONFROMLINE,line),end=sci(edit,SCI_GETLINEENDPOSITION,line);
        auto pos=start;
        while(pos<end && pos-start<4 && sci(edit,SCI_GETCHARAT,pos)==' ') ++pos;
        if(pos-start>3 || pos>=end) continue;
        int marker=static_cast<int>(sci(edit,SCI_GETCHARAT,pos));
        if((marker=='`' || marker=='~') && end-pos>=3 &&
           sci(edit,SCI_GETCHARAT,pos+1)==marker && sci(edit,SCI_GETCHARAT,pos+2)==marker)
            fenceLine(editorRange(edit,start,end),fence);
    }
    return fence;
}
struct Wrap { size_t first{},last{},innerFirst{},innerLast{}; bool valid{}; };
size_t closeRun(Text line,size_t from,char marker,size_t count,size_t limit) {
    for(size_t i=from;i<limit;) {
        if(line[i]=='`' && marker!='`' && !escaped(line,i)) {
            auto ticks=run(line,i,'`');
            auto close=closeRun(line,i+ticks,'`',ticks,limit);
            if(close!=Text::npos) { i=close+ticks; continue; }
            i+=ticks; continue;
        }
        if(line[i]==marker) {
            auto n=run(line,i,marker);
            if(n==count && (marker=='`' || !escaped(line,i))) return i;
            i+=n;
        } else ++i;
    }
    return Text::npos;
}
Wrap exactWrap(Text line,size_t first,size_t last,char marker,size_t count) {
    if(!count || last-first<=count*2 || line[first]!=marker ||
       (first && line[first-1]==marker) || run(line,first,marker)!=count ||
       (marker!='`' && escaped(line,first))) return {};
    if(marker=='_' && ((first && wordByte(line[first-1])) ||
       (last<line.size() && wordByte(line[last])))) return {};
    auto inner=first+count,close=closeRun(line,inner,marker,count,last);
    if(close==Text::npos || close+count!=last || close==inner) return {};
    if(marker!='`' && (space(line[inner]) || space(line[close-1]))) return {};
    // Code spans use one padding space when preserving literal backticks.
    if(marker=='`' && close-inner>2 && line[inner]==' ' && line[close-1]==' ' &&
       (line[inner+1]=='`' || line[close-2]=='`')) { ++inner; --close; }
    return {first,last,inner,close,true};
}
Wrap selectedWrap(Text line,Body body,size_t first,size_t last,InlineFormat style) {
    auto check=[&](char marker,size_t count) {
        if(auto match=exactWrap(line,first,last,marker,count);match.valid) return match;
        if(first>=body.first+count && last+count<=body.last) {
            auto match=exactWrap(line,first-count,last+count,marker,count);
            if(match.valid && match.innerFirst==first && match.innerLast==last) return match;
        }
        return Wrap{};
    };
    switch(style) {
    case InlineFormat::Bold: {
        auto match=check('*',2); return match.valid?match:check('_',2);
    }
    case InlineFormat::Italic: {
        auto match=check('_',1); return match.valid?match:check('*',1);
    }
    case InlineFormat::Strike: {
        auto match=check('~',2); return match.valid?match:check('~',1);
    }
    case InlineFormat::Code: {
        // When the original selection starts/ends with a literal backtick,
        // our outer code span includes padding. Check that outer span
        // first instead of unwrapping the literal backticks inside it.
        if(first>body.first && last<body.last && line[first-1]==' ' && line[last]==' ') {
            auto before=first-1;
            while(before>body.first && line[before-1]=='`') --before;
            auto ticks=first-1-before;
            if(ticks && last+1+ticks<=body.last) {
                auto match=exactWrap(line,before,last+1+ticks,'`',ticks);
                if(match.valid && match.innerFirst==first && match.innerLast==last) return match;
            }
        }
        if(line[first]=='`') if(auto wrap=check('`',run(line,first,'`'));wrap.valid) return wrap;
        size_t before=first;
        while(before>body.first && line[before-1]=='`') --before;
        return before<first?check('`',first-before):Wrap{};
    }
    case InlineFormat::Link: {
        // Inserting links must not discard an already selected URL.
        auto text=line.substr(first,last-first);
        auto close=text.find("](");
        if(text.front()=='[' && close!=Text::npos && text.back()==')')
            return {first,last,first,last,true};
        return {};
    }
    }
    return {};
}
std::pair<std::string,std::string> delimiters(InlineFormat style,Text body) {
    switch(style) {
    case InlineFormat::Bold: return {"**","**"};
    case InlineFormat::Italic: return {"_","_"};
    case InlineFormat::Strike: return {"~~","~~"};
    case InlineFormat::Link: return {"[","](url)"};
    case InlineFormat::Code: {
        size_t longest=0;
        for(size_t i=0;i<body.size();) {
            if(body[i]!='`') { ++i; continue; }
            auto n=run(body,i,'`'); longest=(std::max)(longest,n); i+=n;
        }
        std::string ticks(longest+1,'`');
        if(!body.empty() && (body.front()=='`' || body.back()=='`')) return {ticks+" "," "+ticks};
        return {ticks,ticks};
    }
    }
    return {};
}
struct Part { size_t first{},last{}; Wrap wrap; };
struct Change { size_t first{},last{}; std::string text; };
void formatInline(InlineFormat style) {
    if(active<0 || readMode) return;
    HWND edit=documents[active].edit;
    if(sci(edit,SCI_GETREADONLY)) return;
    const auto start=sci(edit,SCI_GETSELECTIONSTART),end=sci(edit,SCI_GETSELECTIONEND);
    const bool reversed=sci(edit,SCI_GETANCHOR)>sci(edit,SCI_GETCURRENTPOS);
    if(start==end) {
        auto [left,right]=delimiters(style,{});
        auto pair=left+right;
        sci(edit,SCI_BEGINUNDOACTION);
        sci(edit,SCI_REPLACESEL,0,reinterpret_cast<LPARAM>(pair.c_str()));
        sci(edit,SCI_ENDUNDOACTION);
        sci(edit,SCI_GOTOPOS,start+left.size());
        SetFocus(edit); return;
    }
    auto firstLine=sci(edit,SCI_LINEFROMPOSITION,start),lastLine=sci(edit,SCI_LINEFROMPOSITION,end);
    if(lastLine>firstLine && end==sci(edit,SCI_POSITIONFROMLINE,lastLine)) --lastLine;
    const auto base=sci(edit,SCI_POSITIONFROMLINE,firstLine);
    // Preserve original CR, LF and CRLF bytes, including blank lines.
    const auto source=editorRange(edit,base,sci(edit,SCI_GETLINEENDPOSITION,lastLine));
    auto fence=precedingFence(edit,firstLine);
    std::vector<Part> parts;
    for(auto number=firstLine;number<=lastLine;++number) {
        const auto offset=static_cast<size_t>(sci(edit,SCI_POSITIONFROMLINE,number)-base);
        const auto length=static_cast<size_t>(sci(edit,SCI_GETLINEENDPOSITION,number)-base)-offset;
        const Text line=Text(source).substr(offset,length);
        const bool inside=fence.marker!=0;
        if(fenceLine(line,fence) || inside) continue;
        auto body=inlineBody(line);
        auto first=(std::max)(body.first,static_cast<size_t>((std::max)(LRESULT(0),start-base-static_cast<LRESULT>(offset))));
        auto last=(std::min)(body.last,static_cast<size_t>(end-base-static_cast<LRESULT>(offset)));
        if(last<=first) continue;
        while(first<last && space(line[first])) ++first;
        while(last>first && space(line[last-1])) --last;
        if(last<=first) continue;
        auto wrap=selectedWrap(line,body,first,last,style);
        if(wrap.valid) {
            wrap.first+=offset; wrap.last+=offset; wrap.innerFirst+=offset; wrap.innerLast+=offset;
        }
        parts.push_back({offset+first,offset+last,wrap});
    }
    if(parts.empty()) return;
    const bool unwrap=style!=InlineFormat::Link && std::all_of(parts.begin(),parts.end(),[](const Part& p){return p.wrap.valid;});
    std::vector<Change> changes;
    size_t singleInner=0,singleLength=0,singleUrl=0;
    for(const auto& part:parts) {
        if(unwrap) {
            changes.push_back({part.wrap.first,part.wrap.last,source.substr(part.wrap.innerFirst,part.wrap.innerLast-part.wrap.innerFirst)});
        } else if(!part.wrap.valid) {
            auto body=Text(source).substr(part.first,part.last-part.first);
            auto [left,right]=delimiters(style,body);
            // If a selected row contains an already bolded subsection,
            // an outer __strong__ span preserves the original ** markers
            // and avoids ambiguous adjacent runs. Never strip inner text.
            if(style==InlineFormat::Bold && body.find("**")!=Text::npos && body.find("__")==Text::npos &&
               !(part.first && wordByte(source[part.first-1])) &&
               !(part.last<source.size() && wordByte(source[part.last]))) left=right="__";
            // Underscore emphasis is not valid inside a word. Use the
            // equally standard asterisk form for a partial word selection.
            if(style==InlineFormat::Italic) {
                if((part.first && wordByte(source[part.first-1])) ||
                   (part.last<source.size() && wordByte(source[part.last]))) left=right="*";
            }
            singleInner=left.size(); singleLength=body.size();
            singleUrl=left.size()+body.size()+2;
            changes.push_back({part.first,part.last,left+std::string(body)+right});
        }
    }
    if(changes.empty()) return;
    // Replace the changed span in one operation: no repeated whole-document
    // lexing/status updates per line, and one undo step.
    std::string replacement;
    const auto replaceFirst=changes.front().first,replaceLast=changes.back().last;
    size_t cursor=replaceFirst;
    for(const auto& change:changes) {
        replacement.append(source,cursor,change.first-cursor);
        replacement+=change.text; cursor=change.last;
    }
    auto map=[&](size_t pos,bool right) {
        LRESULT shift=0;
        for(const auto& change:changes) {
            if(pos<change.first) break;
            if(pos<=change.last)
                return static_cast<LRESULT>(change.first)+shift+(right?static_cast<LRESULT>(change.text.size()):0);
            shift+=static_cast<LRESULT>(change.text.size())-static_cast<LRESULT>(change.last-change.first);
        }
        return static_cast<LRESULT>(pos)+shift;
    };
    auto newStart=base+map(start-base,false),newEnd=base+map(end-base,true);
    if(firstLine==lastLine && changes.size()==1 && !unwrap) {
        // Keep the old single-line UX: select the enclosed text (or URL).
        auto position=base+replaceFirst;
        newStart=position+(style==InlineFormat::Link?singleUrl:singleInner);
        newEnd=newStart+(style==InlineFormat::Link?3:singleLength);
    }
    sci(edit,SCI_BEGINUNDOACTION);
    sci(edit,SCI_SETTARGETSTART,base+replaceFirst);
    sci(edit,SCI_SETTARGETEND,base+replaceLast);
    sci(edit,SCI_REPLACETARGET,replacement.size(),reinterpret_cast<LPARAM>(replacement.data()));
    sci(edit,SCI_ENDUNDOACTION);
    sci(edit,SCI_SETSEL,reversed?newEnd:newStart,reversed?newStart:newEnd);
    SetFocus(edit);
}
}

void formatBold() { formatInline(InlineFormat::Bold); }
void formatItalic() { formatInline(InlineFormat::Italic); }
void formatStrike() { formatInline(InlineFormat::Strike); }
void formatInlineCode() { formatInline(InlineFormat::Code); }

void formatLink() { formatInline(InlineFormat::Link); }

void formatLines(bool checkbox) {
    if(active<0 || readMode) return;
    HWND edit=documents[active].edit;
    auto start=sci(edit,SCI_GETSELECTIONSTART), end=sci(edit,SCI_GETSELECTIONEND);
    auto first=sci(edit,SCI_LINEFROMPOSITION,start), last=sci(edit,SCI_LINEFROMPOSITION,end);
    if(end>start && last>first && end==sci(edit,SCI_POSITIONFROMLINE,last)) --last;
    auto checkboxAt=[](const std::string& content) -> size_t {
        size_t offset=0;
        while(offset<content.size() && content[offset]>='0' && content[offset]<='9') ++offset;
        if(!offset || content.substr(offset,2)!=". ") offset=0;
        else offset+=2;
        for(const char* marker:{"- [ ] ","- [o] ","- [O] ","- [x] ","- [X] "})
            if(content.compare(offset,6,marker)==0) return offset;
        return std::string::npos;
    };
    int listStyle=0;
    if(!checkbox) {
        auto length=sci(edit,SCI_LINELENGTH,first);
        std::string firstText(static_cast<size_t>(length)+1,'\0');
        sci(edit,SCI_GETLINE,first,reinterpret_cast<LPARAM>(firstText.data()));
        if(firstText.rfind("- ",0)==0) listStyle=2;
        else if(firstText.rfind("• ",0)==0) listStyle=3;
        else {
            size_t digits=0; while(digits<firstText.size() && firstText[digits]>='0' && firstText[digits]<='9') ++digits;
            if(digits && firstText.substr(digits,2)==". ") listStyle=(digits>1 && firstText[0]=='0')?0:4;
            else listStyle=1;
        }
    }
    sci(edit,SCI_BEGINUNDOACTION);
    int numbered=0;
    for(auto line=first;line<=last;++line) {
        auto position=sci(edit,SCI_POSITIONFROMLINE,line);
        auto length=sci(edit,SCI_LINELENGTH,line);
        std::string content(static_cast<size_t>(length)+1,'\0');
        sci(edit,SCI_GETLINE,line,reinterpret_cast<LPARAM>(content.data()));
        size_t caretOffset=checkbox?6:0;
        if(checkbox) {
            auto existing=checkboxAt(content);
            if(existing!=std::string::npos) {
                char marker=content[existing+3]==' '?'x':' ';
                sci(edit,SCI_SETTARGETSTART,position+existing+3);
                sci(edit,SCI_SETTARGETEND,position+existing+4);
                sci(edit,SCI_REPLACETARGET,1,reinterpret_cast<LPARAM>(&marker));
                continue;
            }
            size_t oldPrefix=0;
            if(content.rfind("- ",0)==0) oldPrefix=2;
            else if(content.rfind("• ",0)==0) oldPrefix=4;
            else { while(oldPrefix<content.size() && content[oldPrefix]>='0' && content[oldPrefix]<='9') ++oldPrefix;
                if(!oldPrefix || content.substr(oldPrefix,2)!=". ") oldPrefix=0; else oldPrefix+=2; }
            if(oldPrefix) sci(edit,SCI_DELETERANGE,position,oldPrefix);
            sci(edit,SCI_INSERTTEXT,position,reinterpret_cast<LPARAM>("- [ ] "));
        } else {
            if(checkboxAt(content)!=std::string::npos) continue;
            ++numbered;
            size_t prefix=0;
            if(content.rfind("- ",0)==0) prefix=2;
            else if(content.rfind("• ",0)==0) prefix=4;
            else {
                while(prefix<content.size() && content[prefix]>='0' && content[prefix]<='9') ++prefix;
                if(!prefix || content.substr(prefix,2)!=". ") prefix=0;
                else prefix+=2;
            }
            std::string marker;
            if(listStyle==1) marker="- ";
            else if(listStyle==2) marker="• ";
            else if(listStyle==3) marker=std::to_string(numbered)+". ";
            else if(listStyle==4) { auto number=std::to_string(numbered); marker=(number.size()<2?"0":"")+number+". "; }
            caretOffset=marker.size();
            sci(edit,SCI_SETTARGETSTART,position);
            sci(edit,SCI_SETTARGETEND,position+prefix);
            sci(edit,SCI_REPLACETARGET,marker.size(),reinterpret_cast<LPARAM>(marker.data()));
        }
        if(start==end && line==first) sci(edit,SCI_GOTOPOS,sci(edit,SCI_POSITIONFROMLINE,line)+caretOffset);
    }
    sci(edit,SCI_ENDUNDOACTION);
    SetFocus(edit);
}

