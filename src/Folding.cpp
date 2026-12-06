#define UNICODE
#define _UNICODE
#include "ThemePalette.h"
#include "Folding.h"
#include "AppState.h"
#include "Ids.h"
#include "Scintilla.h"
#include "LargeDocument.h"
#include <algorithm>
#include <string>

namespace {
LRESULT send(HWND h,unsigned int message,WPARAM w=0,LPARAM l=0) { return SendMessageW(h,message,w,l); }
bool fence(const std::string& line,char& mark,int& length,bool closing=false) {
    size_t start=0;
    while(start<line.size() && start<3 && line[start]==' ') ++start;
    if(start>=line.size() || (line[start]!='`' && line[start]!='~')) return false;
    const char symbol=line[start]; size_t end=start;
    while(end<line.size() && line[end]==symbol) ++end;
    if(end-start<3 || (closing && (symbol!=mark || static_cast<int>(end-start)<length))) return false;
    if(closing && line.find_first_not_of(" \t\r\n",end)!=std::string::npos) return false;
    if(!closing && symbol=='`' && line.find('`',end)!=std::string::npos) return false;
    mark=symbol; length=static_cast<int>(end-start); return true;
}
int heading(const std::string& line) {
    size_t start=0;
    while(start<line.size() && start<3 && line[start]==' ') ++start;
    size_t end=start;
    while(end<line.size() && line[end]=='#') ++end;
    if(end==start || end-start>6 || (end<line.size() && line[end]!=' ' && line[end]!='\t' && line[end]!='\r' && line[end]!='\n')) return 0;
    return static_cast<int>(end-start);
}
}

std::vector<MarkdownFoldLine> markdownFoldLevels(const std::vector<std::string>& lines) {
    std::vector<MarkdownFoldLine> result; result.reserve(lines.size());
    int depth=0, fenceLength=0; char fenceMark=0;
    for(const auto& line:lines) {
        if(fenceLength) {
            char mark=fenceMark; int length=fenceLength;
            result.push_back({depth,false});
            if(fence(line,mark,length,true)) fenceLength=0;
            continue;
        }
        char mark=0; int length=0;
        if(fence(line,mark,length)) { fenceMark=mark; fenceLength=length; result.push_back({depth,false}); continue; }
        int titleDepth=heading(line);
        if(titleDepth) { depth=titleDepth; result.push_back({depth-1,true}); }
        else result.push_back({depth,false});
    }
    return result;
}

void configureFolding(HWND edit,bool markdown) {
    if(!edit) return;
    send(edit,SCI_SETPROPERTY,reinterpret_cast<WPARAM>("fold"),reinterpret_cast<LPARAM>(markdown?"0":"1"));
    send(edit,SCI_SETPROPERTY,reinterpret_cast<WPARAM>("fold.compact"),reinterpret_cast<LPARAM>("1"));
    if(markdown) refreshMarkdownFolds(edit);
}

void themeFolding(HWND edit,bool isDark,bool reading) {
    if(!edit) return;
    const COLORREF background=themeColor(Tone::Sidebar,isDark?RGB(31,31,31):RGB(249,249,249),isDark);
    const COLORREF symbol=themeColor(Tone::Muted,isDark?RGB(128,139,148):RGB(113,123,132),isDark);
    send(edit,SCI_SETMARGINTYPEN,1,SC_MARGIN_SYMBOL);
    send(edit,SCI_SETMARGINMASKN,1,SC_MASK_FOLDERS);
    send(edit,SCI_SETMARGINSENSITIVEN,1,1);
    send(edit,SCI_SETMARGINWIDTHN,1,reading?0:17);
    send(edit,SCI_SETMARGINBACKN,1,background);
    send(edit,SCI_SETFOLDMARGINCOLOUR,1,background);
    send(edit,SCI_SETFOLDMARGINHICOLOUR,1,background);
    for(int marker=SC_MARKNUM_FOLDEREND;marker<=SC_MARKNUM_FOLDEROPEN;++marker) {
        int symbolShape=SC_MARK_EMPTY;
        if(marker==SC_MARKNUM_FOLDER || marker==SC_MARKNUM_FOLDEREND) symbolShape=SC_MARK_ARROW;
        else if(marker==SC_MARKNUM_FOLDEROPEN || marker==SC_MARKNUM_FOLDEROPENMID) symbolShape=SC_MARK_ARROWDOWN;
        send(edit,SCI_MARKERDEFINE,marker,symbolShape);
        send(edit,SCI_MARKERSETFORE,marker,symbol);
        send(edit,SCI_MARKERSETBACK,marker,background);
    }
}

void refreshMarkdownFolds(HWND edit) {
    if(!edit || largeDocument(edit)) return;
    const int count=static_cast<int>(send(edit,SCI_GETLINECOUNT));
    std::vector<std::string> lines; lines.reserve(count);
    for(int i=0;i<count;++i) {
        int length=static_cast<int>(send(edit,SCI_LINELENGTH,i));
        std::string line(static_cast<size_t>(length)+1,'\0');
        send(edit,SCI_GETLINE,i,reinterpret_cast<LPARAM>(line.data()));
        line.resize(length); lines.push_back(std::move(line));
    }
    auto levels=markdownFoldLevels(lines);
    for(int i=0;i<count;++i) {
        int level=SC_FOLDLEVELBASE+levels[i].level+(levels[i].header?SC_FOLDLEVELHEADERFLAG:0);
        if(send(edit,SCI_GETFOLDLEVEL,i)!=level) send(edit,SCI_SETFOLDLEVEL,i,level);
    }
}

void handleFoldMarginClick(HWND edit,int margin,std::intptr_t position) {
    if(edit && margin==1) send(edit,SCI_TOGGLEFOLD,send(edit,SCI_LINEFROMPOSITION,position));
}

void foldActiveDocument(int command) {
    if(active<0 || active>=static_cast<int>(documents.size()) || documents[active].readMode) return;
    HWND edit=documents[active].edit;
    if(command==ID_FOLD_ALL || command==ID_UNFOLD_ALL) {
        send(edit,SCI_FOLDALL,command==ID_FOLD_ALL?SC_FOLDACTION_CONTRACT:SC_FOLDACTION_EXPAND); return;
    }
    int line=static_cast<int>(send(edit,SCI_LINEFROMPOSITION,send(edit,SCI_GETCURRENTPOS)));
    if(!(send(edit,SCI_GETFOLDLEVEL,line)&SC_FOLDLEVELHEADERFLAG)) line=static_cast<int>(send(edit,SCI_GETFOLDPARENT,line));
    if(line>=0) send(edit,SCI_FOLDLINE,line,command==ID_FOLD_CURRENT?SC_FOLDACTION_CONTRACT:SC_FOLDACTION_EXPAND);
}
