#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "NoteActions.h"
#include <cstdio>

static std::string documentText(HWND edit) {
    auto size=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    std::string text(size+1,'\0');
    sci(edit,SCI_GETTEXT,size+1,reinterpret_cast<LPARAM>(text.data()));
    text.resize(size);
    return text;
}
static void fixture(HWND edit,const std::string& text) {
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()));
    sci(edit,SCI_EMPTYUNDOBUFFER);
    sci(edit,SCI_SELECTALL);
}
static bool expect(HWND edit,const std::string& expected,const char* label) {
    const auto actual=documentText(edit);
    if(actual==expected) return true;
    std::printf("%s\nexpected [%s]\nactual [%s]\n",label,expected.c_str(),actual.c_str());
    return false;
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit) return 3;
    documents.push_back({edit,L"",false,false}); active=0;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("hello"));
    sci(edit,SCI_SETSEL,0,5); formatBold();
    if(documentText(edit)!="**hello**") { std::printf("bold=%s\n",documentText(edit).c_str()); return 4; }
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("one\ntwo"));
    sci(edit,SCI_SETSEL,0,7); formatLines(false);
    if(documentText(edit)!="- one\n- two") return 5;
    sci(edit,SCI_SETSEL,0,sci(edit,SCI_GETLENGTH)); formatLines(true);
    if(documentText(edit)!="- [ ] one\n- [ ] two") return 6;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("- [ ] one\n- [o] two\n- [X] three"));
    sci(edit,SCI_SELECTALL); formatLines(true);
    if(documentText(edit)!="- [x] one\n- [ ] two\n- [ ] three") return 8;
    sci(edit,SCI_SELECTALL); formatLines(true);
    if(documentText(edit)!="- [ ] one\n- [x] two\n- [x] three") return 9;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("site"));
    sci(edit,SCI_SETSEL,0,4); formatLink();
    if(documentText(edit)!="[site](url)") return 7;

    // The selected lines are synthetic; no user's roadmap is opened.
    struct Row { std::string prefix,text,suffix; };
    const std::vector<Row> rows={
        {"# ",utf8(L"제목")," ##  \r\n"},
        {"- [x] ","1. first task","  \n"},
        {"* [ ] ","second task","\t\r"},
        {"  + [X] ","nested checkbox","\r\n"},
        {"1. ","numbered text","\n"},
        {"2) - [o] ","native numbered checkbox","\r"},
        {"> ","quoted text","\r\n"},
        {"> > [!tip] ","callout title","\n"},
        {"\t","indented text","\t\r\n"},
        {"","plain text","  \n"},
        {"    ","","\r\n"},
        {"- [ ] ","","\n"},
        {"","---","\r\n"},
        {"","last text","  "}
    };
    std::string mixed;
    for(const auto& row:rows) mixed+=row.prefix+row.text+row.suffix;
    struct Style { void(*apply)(); const char* first; const char* last; };
    for(auto style:{Style{formatBold,"**","**"},Style{formatItalic,"_","_"},
                   Style{formatStrike,"~~","~~"},Style{formatInlineCode,"`","`"}}) {
        std::string expected;
        for(const auto& row:rows)
            expected+=row.prefix+(row.text.empty() || row.text=="---"?row.text:style.first+row.text+style.last)+row.suffix;
        fixture(edit,mixed);
        // Reverse selection must remain reversed and toggle without
        // requiring the user to make another selection.
        sci(edit,SCI_SETSEL,mixed.size(),0);
        style.apply();
        if(!expect(edit,expected,"mixed prefixes/EOLs") ||
           sci(edit,SCI_GETANCHOR)<=sci(edit,SCI_GETCURRENTPOS)) return 10;
        style.apply();
        if(!expect(edit,mixed,"multi-line toggle")) return 11;
        sci(edit,SCI_UNDO);
        if(!expect(edit,expected,"undo toggle")) return 12;
        sci(edit,SCI_UNDO);
        if(!expect(edit,mixed,"undo all formatted lines") || sci(edit,SCI_CANUNDO)) return 13;
    }
    fixture(edit,"before hello after");
    sci(edit,SCI_SETSEL,7,12); formatBold();
    if(!expect(edit,"before **hello** after","single partial") || selectedEditorText(edit)!="hello") return 14;
    formatBold();
    if(!expect(edit,"before hello after","single partial toggle")) return 15;
    fixture(edit,"**first**\nsecond\r\n**third**");
    formatBold();
    if(!expect(edit,"**first**\n**second**\r\n**third**","partially formatted rows")) return 16;
    formatBold();
    if(!expect(edit,"first\nsecond\r\nthird","toggle all already formatted")) return 17;
    fixture(edit,"hello world\n- [x] tail word\nrest");
    sci(edit,SCI_SETSEL,6,22);
    formatBold();
    if(!expect(edit,"hello **world**\n- [x] **tail** word\nrest","partial first and last lines")) return 18;
    fixture(edit,"- first\r\n- second\r\n- unselected");
    sci(edit,SCI_SETSEL,0,19); formatBold();
    if(!expect(edit,"- **first**\r\n- **second**\r\n- unselected","end at next line start")) return 19;
    fixture(edit,"\n- [ ]  \r\n> \r## \n \t");
    formatBold();
    if(!expect(edit,"\n- [ ]  \r\n> \r## \n \t","empty and marker-only rows") || sci(edit,SCI_CANUNDO)) return 20;
    fixture(edit,"~~~python\nprint(1)\n~~~\nbody");
    sci(edit,SCI_SETSEL,10,sci(edit,SCI_GETLENGTH));
    formatBold();
    if(!expect(edit,"~~~python\nprint(1)\n~~~\n**body**","preserve fenced code")) return 21;
    fixture(edit,"say `hello`");
    formatInlineCode();
    if(!expect(edit,"`` say `hello` ``","code with literal tick")) return 22;
    formatInlineCode();
    if(!expect(edit,"say `hello`","undo padded code delimiters")) return 23;
    fixture(edit,"*one*\n_two_");
    formatItalic();
    if(!expect(edit,"one\ntwo","existing italic marker variants")) return 24;
    fixture(edit,"__one__\n**two**");
    formatBold();
    if(!expect(edit,"one\ntwo","existing strong marker variants")) return 30;
    fixture(edit,"~one~\n~~two~~");
    formatStrike();
    if(!expect(edit,"one\ntwo","existing strike marker variants")) return 33;
    fixture(edit,"- - [x] 1. nested content\n> 2. * item");
    formatBold();
    if(!expect(edit,"- - [x] **1. nested content**\n> 2. * **item**","nested list prefixes")) return 34;
    fixture(edit,"first **existing bold** and last\nplain");
    formatBold();
    if(!expect(edit,"__first **existing bold** and last__\n**plain**","preserve existing inline markup")) return 35;
    formatBold();
    if(!expect(edit,"first **existing bold** and last\nplain","toggle outer formatting without deleting nested markers")) return 36;
    fixture(edit,"hello");
    sci(edit,SCI_SETSEL,1,4); formatItalic();
    if(!expect(edit,"h*ell*o","partial word italic")) return 31;
    formatItalic();
    if(!expect(edit,"hello","partial word italic toggle")) return 32;
    fixture(edit,"- [x] first\r\n\r\n> second  ");
    formatLink();
    if(!expect(edit,"- [x] [first](url)\r\n\r\n> [second](url)  ","multi-line links")) return 25;
    fixture(edit,"text");
    sci(edit,SCI_SETSEL,4,4); formatBold();
    if(!expect(edit,"text****","empty caret insertion") || sci(edit,SCI_GETCURRENTPOS)!=6) return 26;
    fixture(edit,"unchanged");
    readMode=true; formatBold(); formatInlineCode(); readMode=false;
    if(!expect(edit,"unchanged","read-only mode")) return 27;
    // Same shape as the reported 4–39 line selection, with checked tasks
    // and numeric labels that are content, not a second Markdown prefix.
    std::string original="# Synthetic roadmap\n\n## Finish\n",formatted=original;
    const auto begin=original.size();
    for(int i=1;i<=36;++i) {
        auto label=std::to_string(i)+". "+utf8(L"테스트 작업");
        original+="- [x] "+label+"\n"; formatted+="- [x] **"+label+"**\n";
    }
    original+="\n## Unselected\n"; formatted+="\n## Unselected\n";
    fixture(edit,original);
    auto last=original.find("\n## Unselected");
    sci(edit,SCI_SETSEL,begin,last); formatBold();
    if(!expect(edit,formatted,"36 selected task lines")) return 28;
    sci(edit,SCI_UNDO);
    if(!expect(edit,original,"36 lines undo once") || sci(edit,SCI_CANUNDO)) return 29;
    std::puts("format flows: single/multi/36 tasks, all four inline formats, links, mixed EOL, partial selection, prefix preservation, toggle and undo passed");
    return 0;
}
