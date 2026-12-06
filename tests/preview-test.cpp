#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

static DWORD CALLBACK captureRtf(DWORD_PTR cookie,LPBYTE buffer,LONG count,LONG* written) {
    auto& output=*reinterpret_cast<std::string*>(cookie);
    output.append(reinterpret_cast<const char*>(buffer),static_cast<size_t>(count));
    *written=count;
    return 0;
}

static bool quotePixels(HWND view,CHARRANGE link,bool night) {
    RECT area{}; GetClientRect(view,&area);
    HDC screen=GetDC(view), dc=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,area.right,area.bottom);
    auto old=SelectObject(dc,bitmap);
    SendMessageW(view,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    POINTL first{},last{};
    SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&first),link.cpMin);
    SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&last),link.cpMax);
    COLORREF fill=night?RGB(22,22,22):RGB(245,245,245);
    COLORREF page=night?RGB(26,26,26):RGB(255,255,255);
    COLORREF accent=night?RGB(76,162,230):RGB(160,172,184);
    int x=area.right/2+100,y=first.y+4;
    bool ok=GetPixel(dc,x,y)==fill;
    int top=y,bottom=y,right=x;
    while(top>0 && GetPixel(dc,x,top-1)==fill) --top;
    while(bottom+1<area.bottom && GetPixel(dc,x,bottom+1)==fill) ++bottom;
    while(right+1<area.right && GetPixel(dc,right+1,y)==fill) ++right;
    ok=ok && GetPixel(dc,x,top-1)==page && GetPixel(dc,x,bottom+1)==page &&
       GetPixel(dc,right+1,y)==page;
    int stripe=0,ink=0;
    for(int i=0;i<first.x;++i) if(GetPixel(dc,i,y)==accent) ++stripe;
    for(int row=first.y;row<=bottom;++row) for(int col=first.x;col<last.x;++col) {
        COLORREF pixel=GetPixel(dc,col,row);
        if(GetBValue(pixel)>GetRValue(pixel)+55 && GetGValue(pixel)>GetRValue(pixel)+25) ++ink;
    }
    if(!ok || !stripe || ink<8)
        std::printf("quote pixels dark=%d edges=%d stripe=%d blueInk=%d x=%d y=%d fill=%lx top=%d bottom=%d right=%d\n",
                    night,ok,stripe,ink,x,y,GetPixel(dc,x,y),top,bottom,right);
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(view,screen);
    return ok && stripe>0 && ink>=8;
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 2;
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_POPUP|ES_MULTILINE|ES_READONLY,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit || !preview) return 3;
    documents.push_back({edit,L"",false,false}); active=0;
    const char* source="# Heading\n- [ ] task\n**bold** [link](url)";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source));
    updatePreview();
    auto previewSize=[&](const wchar_t* word) {
        FINDTEXTEXW match{}; match.chrg={0,-1}; match.lpstrText=const_cast<LPWSTR>(word);
        if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&match))<0) return -1L;
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&match.chrgText));
        CHARFORMAT2W style{}; style.cbSize=sizeof(style);
        SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
        return style.yHeight;
    };
    if(previewSize(L"Heading")<=280 || previewSize(L"bold")!=280) return 61;
    editorFontSize=16; updatePreview();
    if(previewSize(L"Heading")<=320 || previewSize(L"bold")!=320) return 62;
    editorFontSize=14; updatePreview();
    std::wstring text(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,text.data(),static_cast<int>(text.size()));
    if(text.find(L"Heading")==std::wstring::npos || text.find(L"task")==std::wstring::npos || text.find(L"bold")==std::wstring::npos) return 4;
    if(text.find(L"**")!=std::wstring::npos || text.find(L"[ ]")!=std::wstring::npos || text.find(L"(url)")!=std::wstring::npos || text.find(L"☐")==std::wstring::npos) return 5;
    FINDTEXTEXW find{}; find.chrg={0,-1}; find.lpstrText=const_cast<LPWSTR>(L"bold");
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&find))<0) return 7;
    CHARRANGE range=find.chrgText;
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
    CHARFORMAT2W format{}; format.cbSize=sizeof(format);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    if(!(format.dwEffects&CFE_BOLD)) return 6;
    if(previewActions.size()!=2 || previewActions[1].checkbox || previewActions[1].url!=L"url") return 12;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("**`apple`**\n`**banana**`\n`**kwargs`\n`a**b`"));
    updatePreview();
    for(const wchar_t* word:{L"apple",L"**banana**",L"**kwargs",L"a**b"}) {
        FINDTEXTEXW marked{}; marked.chrg={0,-1}; marked.lpstrText=const_cast<LPWSTR>(word);
        if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&marked))<0) return 63;
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&marked.chrgText));
        CHARFORMAT2W markedStyle{}; markedStyle.cbSize=sizeof(markedStyle);
        SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&markedStyle));
        if(((markedStyle.dwEffects&CFE_BOLD)!=0)!=(wcscmp(word,L"apple")==0)) return 64;
    }
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source));
    updatePreview();
    readMode=true;
    sci(edit,SCI_SETREADONLY,TRUE);
    if(previewActions.empty() || !previewActions[0].checkbox) return 8;
    POINTL point{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),previewActions[0].range.cpMin);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2),0,0);
    if(sci(edit,SCI_GETCHARAT,previewActions[0].sourceByte)!='x') return 9;
    if(previewActions.empty() || !previewActions[0].checkbox) return 10;
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),previewActions[0].range.cpMin);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2),0,0);
    if(sci(edit,SCI_GETCHARAT,previewActions[0].sourceByte)!=' ') return 11;
    sci(edit,SCI_SETREADONLY,FALSE);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("- [o] old\n- [X] upper\n- [!] other\n- [x] standard"));
    sci(edit,SCI_SETREADONLY,TRUE);
    updatePreview();
    if(previewActions.size()!=4) return 24;
    std::wstring legacy(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,legacy.data(),static_cast<int>(legacy.size()));
    if(std::count(legacy.begin(),legacy.end(),L'☑')!=4) return 25;
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),previewActions[0].range.cpMin);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2),0,0);
    if(sci(edit,SCI_GETCHARAT,previewActions[0].sourceByte)!=' ') return 26;
    readMode=false;
    sci(edit,SCI_SETREADONLY,FALSE);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("item"));
    auto checkText=[&](const char* expected) {
        char actual[100]{}; sci(edit,SCI_GETTEXT,sizeof(actual),reinterpret_cast<LPARAM>(actual));
        return std::string(actual)==expected;
    };
    formatLines(false); if(!checkText("- item")) return 13;
    formatLines(false); if(!checkText("• item")) return 14;
    formatLines(false); if(!checkText("1. item")) return 15;
    formatLines(false); if(!checkText("01. item")) return 16;
    formatLines(false); if(!checkText("item")) return 17;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("- first\n• second\n1. third\n01. fourth"));
    updatePreview();
    std::wstring listText(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,listText.data(),static_cast<int>(listText.size()));
    if(listText.find(L"•  first")==std::wstring::npos || listText.find(L"•  second")==std::wstring::npos || listText.find(L"1. third")==std::wstring::npos || listText.find(L"01. fourth")==std::wstring::npos) return 18;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("1. first\n2. second\n- [ ] task\n4. [link](url)"));
    sci(edit,SCI_SELECTALL);
    formatLines(false);
    char mixed[200]{}; sci(edit,SCI_GETTEXT,sizeof(mixed),reinterpret_cast<LPARAM>(mixed));
    if(std::string(mixed).find("- [ ] task")==std::string::npos || std::string(mixed).find("3. - [ ]")!=std::string::npos) return 19;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("1. first\n2. second\n3. - [ ] task\n4. [link](url)"));
    updatePreview();
    if(previewActions.empty() || !previewActions[0].checkbox) return 20;
    readMode=true; sci(edit,SCI_SETREADONLY,TRUE);
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),previewActions[0].range.cpMin);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2),0,0);
    if(sci(edit,SCI_GETCHARAT,previewActions[0].sourceByte)!='x') return 21;
    findBox=CreateWindowExW(0,L"EDIT",L"",WS_POPUP,0,0,200,30,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    SetWindowTextW(findBox,L"task");
    if(!findNext()) return 22;
    CHARRANGE selected{}; SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected));
    FINDTEXTEXW taskFind{}; taskFind.chrg={0,-1}; taskFind.lpstrText=const_cast<LPWSTR>(L"task");
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&taskFind))<0 || selected.cpMin!=taskFind.chrgText.cpMin) return 23;
    sci(edit,SCI_SETREADONLY,FALSE);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("task x task x task"));
    sci(edit,SCI_SETREADONLY,TRUE);
    updatePreview();
    if(!findNext(false,true) || findCurrent!=1 || findTotal!=3) return 24;
    if(!findNext() || findCurrent!=2 || findTotal!=3) return 25;
    if(!findNext(true) || findCurrent!=1 || findTotal!=3) return 26;
    readMode=false;
    if(!findNext(false,true) || findCurrent!=1 || findTotal!=3) return 27;
    if(!findNext(true) || findCurrent!=3 || findTotal!=3) return 28;
    findVisible=true;
    findFieldProc(findBox,WM_KEYDOWN,VK_RETURN,0,0,0);
    if(!findVisible || findCurrent!=1) return 29;
    sci(edit,SCI_SETREADONLY,FALSE);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("Task task tasking\nTask"));
    SetWindowTextW(findBox,L"task");
    findCase=true; findWord=true; findRegex=false;
    if(!findNext(false,true) || findTotal!=1) return 30;
    findCase=false;
    if(!findNext(false,true) || findTotal!=3) return 31;
    if(!(sci(edit,SCI_INDICATORALLONFOR,0)&(1<<8)) || !(sci(edit,SCI_INDICATORALLONFOR,5)&(1<<8))) return 37;
    findWord=false; findRegex=true; SetWindowTextW(findBox,L"T.sk");
    if(!findNext(false,true) || findTotal!=4) return 32;
    SetWindowTextW(findBox,L"[");
    if(findNext(false,true) || !findRegexError) return 33;
    readMode=true; findRegex=false; findWord=true; SetWindowTextW(findBox,L"Task"); updatePreview();
    if(!findNext(false,true) || findTotal!=3) return 34;
    CHARRANGE firstMatch=findMatches[0]; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&firstMatch));
    CHARFORMAT2W highlighted{}; highlighted.cbSize=sizeof(highlighted);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&highlighted));
    if(!(highlighted.dwMask&CFM_BACKCOLOR)) return 35;
    for(const auto& match:findMatches) {
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&match));
        CHARFORMAT2W item{}; item.cbSize=sizeof(item);
        SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&item));
        if(!(item.dwMask&CFM_BACKCOLOR)) return 38;
    }
    findRegex=true; SetWindowTextW(findBox,L"T.sk");
    if(!findNext(false,true) || findTotal!=3) return 36;
    readMode=false; findRegex=false; findWord=false; SetWindowTextW(findBox,L"Task");
    sci(edit,SCI_SETREADONLY,FALSE); sci(edit,SCI_GOTOPOS,0);
    if(!findNext(false,true,true) || sci(edit,SCI_GETCURRENTPOS)!=0 || findTotal!=4) return 39;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("Alpha\nBeta"));
    readMode=true; findRegex=true; SetWindowTextW(findBox,L"Beta"); updatePreview();
    if(!findNext(false,true) || findTotal!=1) return 40;
    FINDTEXTEXW beta{}; beta.chrg={0,-1}; beta.lpstrText=const_cast<LPWSTR>(L"Beta");
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&beta))<0 || findMatches[0].cpMin!=beta.chrgText.cpMin) return 41;
    CHARRANGE betaRange=findMatches[0];
    SetWindowTextW(findBox,L"");
    if(findNext(false,true) || findTotal!=0) return 42;
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&betaRange));
    CHARFORMAT2W cleared{}; cleared.cbSize=sizeof(cleared);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&cleared));
    if(!(cleared.dwEffects&CFE_AUTOBACKCOLOR)) return 43;
    auto testFolder=std::filesystem::temp_directory_path()/L"NativeNotesPreviewLinks";
    std::filesystem::create_directories(testFolder);
    { std::ofstream target(testFolder/L"목표.md",std::ios::binary); target << "# target\n"; }
    documents[active].path=(testFolder/L"시작.md").wstring();
    sci(edit,SCI_SETREADONLY,FALSE);
    auto tableSource=utf8(L"| 이름 | 설명 |\n| --- | --- |\n| 첫째 | [[목표]] |\n| 둘째 | [[없음|끊긴 문서]] |\n\n[상대 링크](목표.md)\n[빈 링크]()");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(tableSource.c_str()));
    updatePreview();
    std::wstring tableText(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,tableText.data(),static_cast<int>(tableText.size()));
    if(tableText.find(L"첫째")==std::wstring::npos || tableText.find(L"둘째")==std::wstring::npos || tableText.find(L"---")!=std::wstring::npos) return 44;
    std::string renderedRtf;
    EDITSTREAM captured{reinterpret_cast<DWORD_PTR>(&renderedRtf),0,captureRtf};
    SendMessageW(preview,EM_STREAMOUT,SF_RTF,reinterpret_cast<LPARAM>(&captured));
    if(captured.dwError || renderedRtf.find("\\trowd")==std::string::npos || renderedRtf.find("\\cellx")==std::string::npos) return 47;
    if(previewActions.size()!=4 || !previewActions[0].internal || previewActions[0].broken ||
       !previewActions[1].broken || !previewActions[2].internal || previewActions[2].broken ||
       !previewActions[3].broken) return 45;
    if(previewActions[0].url!=(testFolder/L"목표.md").wstring()) return 46;
    CHARRANGE linkWord{previewActions[2].range.cpMin,previewActions[2].range.cpMin+1};
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&linkWord));
    CHARFORMAT2W wordStyle{}; wordStyle.cbSize=sizeof(wordStyle);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&wordStyle));
    CHARRANGE linkSpace{previewActions[2].range.cpMin+2,previewActions[2].range.cpMin+3};
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&linkSpace));
    CHARFORMAT2W spaceStyle{}; spaceStyle.cbSize=sizeof(spaceStyle);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&spaceStyle));
    if(!(wordStyle.dwEffects&CFE_UNDERLINE) || !(spaceStyle.dwEffects&CFE_UNDERLINE)) return 48;
    std::vector<std::vector<std::wstring>> compactRows{
        {L"이름",L"상태",L"설명"},
        {L"표 테스트",L"진행 중",L"열과 행이 구분되어야 합니다"},
        {L"긴 내용",L"완료",L"문장이 길어지면 셀 안에서 줄바꿈됩니다"}};
    auto compact=tableColumnEdges(compactRows,800,96);
    if(compact.size()!=3 || compact[0]>=compact[1]-compact[0]+500 ||
       compact[2]-compact[1]<=compact[0] || compact[2]>=800*15) return 49;
    auto narrow=tableColumnEdges(compactRows,320,96);
    if(narrow.size()!=3 || narrow.back()>320*15) return 50;
    auto dragSource=utf8(L"| 이름 | 상태 | 설명 |\n| --- | --- | --- |\n| 표 테스트 | 진행 중 | 열과 행이 구분되어야 합니다 |\n| 긴 내용 | 완료 | 문장이 길어지면 셀 안에서 줄바꿈됩니다 |");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(dragSource.c_str()));
    readMode=true; updatePreview();
    if(previewTables.size()!=1 || previewTables[0].edges.size()!=3) return 51;
    POINTL firstCell{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&firstCell),previewTables[0].first.cpMin);
    int dividerX=firstCell.x-6+MulDiv(previewTables[0].edges[0],previewTables[0].dpi,1440);
    size_t tableHit=99,boundaryHit=99;
    if(!previewTableHit(preview,dividerX,firstCell.y,tableHit,boundaryHit) || tableHit!=0 || boundaryHit!=0) return 52;
    int originalEdge=previewTables[0].edges[0];
    previewProc(preview,WM_LBUTTONDOWN,0,MAKELPARAM(dividerX,firstCell.y),0,0);
    previewProc(preview,WM_MOUSEMOVE,0,MAKELPARAM(dividerX+25,firstCell.y),0,0);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(dividerX+25,firstCell.y),0,0);
    if(documents[active].tableEdges.empty() || documents[active].tableEdges[0][0]<=originalEdge ||
       previewTables[0].edges[0]!=documents[active].tableEdges[0][0]) return 53;
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&firstCell),previewTables[0].first.cpMin);
    int rightEdge=firstCell.x-6+MulDiv(previewTables[0].edges.back(),previewTables[0].dpi,1440);
    if(!previewTableHit(preview,rightEdge,firstCell.y,tableHit,boundaryHit) || boundaryHit!=2) return 54;
    int originalRight=previewTables[0].edges.back();
    previewProc(preview,WM_LBUTTONDOWN,0,MAKELPARAM(rightEdge,firstCell.y),0,0);
    previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(rightEdge+40,firstCell.y),0,0);
    if(previewTables[0].edges.back()<=originalRight) return 55;
    sci(edit,SCI_SETREADONLY,FALSE);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("- parent\n  - child\n    - grandchild\n      - fourth\n  1. numbered\n  - [ ] nested task\n- sibling"));
    updatePreview();
    std::wstring nested(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,nested.data(),static_cast<int>(nested.size()));
    if(nested.find(L"•  parent")==std::wstring::npos || nested.find(L"◦  child")==std::wstring::npos ||
       nested.find(L"▪  grandchild")==std::wstring::npos || nested.find(L"•  fourth")==std::wstring::npos ||
       nested.find(L"•  sibling")==std::wstring::npos || nested.find(L"1. numbered")==std::wstring::npos ||
       nested.find(L"☐  nested task")==std::wstring::npos || nested.find(L"- child")!=std::wstring::npos ||
       previewActions.size()!=1 || !previewActions[0].checkbox) return 56;
    auto listIndent=[&](const wchar_t* word) {
        FINDTEXTEXW item{}; item.chrg={0,-1}; item.lpstrText=const_cast<LPWSTR>(word);
        if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&item))<0) return -1L;
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&item.chrgText));
        PARAFORMAT2 paragraph{}; paragraph.cbSize=sizeof(paragraph);
        SendMessageW(preview,EM_GETPARAFORMAT,0,reinterpret_cast<LPARAM>(&paragraph));
        return paragraph.dxStartIndent;
    };
    LONG parentIndent=listIndent(L"parent"),childIndent=listIndent(L"child"),grandchildIndent=listIndent(L"grandchild"),fourthIndent=listIndent(L"fourth");
    if(parentIndent<0 || childIndent<=parentIndent || grandchildIndent<=childIndent || fourthIndent<=grandchildIndent) return 57;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("text\n\n    - literal code"));
    updatePreview();
    std::wstring codeList(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,codeList.data(),static_cast<int>(codeList.size()));
    if(codeList.find(L"- literal code")==std::wstring::npos || codeList.find(L"•  literal code")!=std::wstring::npos) return 58;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("# LevelOne\n\n## LevelTwo\n\n### LevelThree\n\n*starred* _underscored_ `*literal*` word_part_end"));
    updatePreview();
    if(!(previewSize(L"LevelOne")>previewSize(L"LevelTwo") && previewSize(L"LevelTwo")>previewSize(L"LevelThree") &&
         previewSize(L"LevelThree")>previewSize(L"starred"))) return 63;
    for(const wchar_t* value:{L"starred",L"underscored",L"*literal*",L"word_part_end"}) {
        if(previewSize(value)<0) return 64;
        CHARFORMAT2W style{}; style.cbSize=sizeof(style);
        SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
        if(bool(style.dwEffects&CFE_ITALIC)!=(value[0]==L's' || value[0]==L'u')) return 65;
    }
    std::wstring headings(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,headings.data(),static_cast<int>(headings.size()));
    if(headings.find(L"\r\n\r\n")!=std::wstring::npos || headings.find(L"\r\r")!=std::wstring::npos) return 66;
    if(GetEnvironmentVariableW(L"NATIVE_NOTES_CHECK_EXAMPLES",nullptr,0)) {
        rootFolder=L"C:\\Notes";
        MoveWindow(preview,0,0,800,500,FALSE);
        bool originalTheme=dark;
        for(bool darkTheme:{false,true}) for(const wchar_t* name:{L"독서 노트.md",L"여행 계획.md",L"레시피 - 김치볶음밥.md"}) {
            dark=darkTheme;
            auto path=std::filesystem::path(rootFolder)/name;
            std::ifstream in(path,std::ios::binary);
            if(!in) return 67;
            std::string bytes((std::istreambuf_iterator<char>(in)),{});
            documents[active].path=path.wstring();
            documents[active].tableEdges.clear();
            sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
            sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(bytes.c_str()));
            updatePreview();
            if(previewActions.empty() || previewActions[0].broken ||
               previewActions[0].url!=(std::filesystem::path(rootFolder)/L"오늘 할 일.md").wstring()) return 68;
            auto space=previewActions[0].range;
            space.cpMin+=2; space.cpMax=space.cpMin+1;
            SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&space));
            CHARFORMAT2W style{}; style.cbSize=sizeof(style);
            SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
            auto linkColor=dark?RGB(76,162,230):RGB(15,108,189);
            if((style.dwEffects&(CFE_UNDERLINE|CFE_AUTOCOLOR)) || style.crTextColor!=linkColor) return 69;
            POINTL point{};
            SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),space.cpMin);
            previewProc(preview,WM_MOUSEMOVE,0,MAKELPARAM(point.x+1,point.y+1),0,0);
            SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
            if(!(style.dwEffects&CFE_UNDERLINE) || style.crTextColor!=linkColor) return 73;
            previewProc(preview,WM_MOUSELEAVE,0,0,0,0);
            SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
            if((style.dwEffects&CFE_UNDERLINE) || style.crTextColor!=linkColor) return 74;
            std::wstring quoteText(GetWindowTextLengthW(preview)+1,L'\0');
            GetWindowTextW(preview,quoteText.data(),static_cast<int>(quoteText.size()));
            if(quoteText.find(L"> ")!=std::wstring::npos) return 75;
            if(path.stem()==L"레시피 - 김치볶음밥" &&
               quoteText.find(L"팁: 찬밥을 쓰면 더 고슬고슬하다.")==std::wstring::npos) return 77;
            std::string quoteRtf;
            EDITSTREAM quoteStream{reinterpret_cast<DWORD_PTR>(&quoteRtf),0,captureRtf};
            SendMessageW(preview,EM_STREAMOUT,SF_RTF,reinterpret_cast<LPARAM>(&quoteStream));
            if(quoteStream.dwError || quoteRtf.find("\\clbrdrl")==std::string::npos ||
               (!dark && quoteRtf.find("\\clcbpat")==std::string::npos)) return 76;
            if(path.stem()==L"여행 계획") {
                if(!quotePixels(preview,previewActions.front().range,dark)) return 79;
                SendMessageW(preview,EM_SETZOOM,79,100);
                if(!quotePixels(preview,previewActions.front().range,dark)) return 80;
                SendMessageW(preview,EM_SETZOOM,0,0);
                if(previewTables.empty()) return 70;
                if(previewSize(L"감천문화마을")<0) return 71;
                CHARRANGE cell{}; SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&cell));
                POINTL first{},last{};
                SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&first),cell.cpMin);
                SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&last),cell.cpMax-1);
                if(first.y!=last.y) return 72;
            }
        }
        dark=originalTheme;
    }
    documents[active].path=(testFolder/L"시작.md").wstring();
    auto wikiSource=utf8(L"11. 백링크 + [[ 링크 자동완성 + [[목표#제목]] 제목 링크\n"
                         L"![[정상 링크]] 이미지 자리 + [[목표|정상 링크]] 뒤 문장\n"
                         L"닫히지 않은 [[ 끝");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(wikiSource.c_str()));
    updatePreview();
    std::wstring wikiText(GetWindowTextLengthW(preview)+1,L'\0');
    GetWindowTextW(preview,wikiText.data(),static_cast<int>(wikiText.size()));
    if(wikiText.find(L"11. 백링크 + [[ 링크 자동완성 + 목표#제목 제목 링크")==std::wstring::npos ||
       wikiText.find(L"![[정상 링크]] 이미지 자리 + 정상 링크 뒤 문장")==std::wstring::npos ||
       wikiText.find(L"닫히지 않은 [[ 끝")==std::wstring::npos) return 81;
    if(previewActions.size()!=2) return 82;
    const wchar_t* labels[]={L"목표#제목",L"정상 링크"};
    for(size_t i=0;i<previewActions.size();++i) {
        const auto& action=previewActions[i];
        std::wstring label(action.range.cpMax-action.range.cpMin+1,L'\0');
        TEXTRANGEW rendered{action.range,label.data()};
        auto length=SendMessageW(preview,EM_GETTEXTRANGE,0,reinterpret_cast<LPARAM>(&rendered));
        label.resize(static_cast<size_t>(length));
        if(!action.wiki || action.broken || action.url!=(testFolder/L"목표.md").wstring() ||
           label!=labels[i]) return 83;
        if(i==1) {
            FINDTEXTEXW embed{{0,-1},const_cast<wchar_t*>(L"![[정상 링크]]"),{}};
            if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&embed))<0 ||
               action.range.cpMin<embed.chrgText.cpMax) return 87;
        }
    }
    std::filesystem::remove(testFolder/L"목표.md");
    std::filesystem::remove(testFolder);
    if(GetEnvironmentVariableW(L"NATIVE_NOTES_CHECK_EXAMPLES",nullptr,0)) {
        std::filesystem::path sample=L"C:\\Notes\\위키링크 파싱 테스트.md";
        std::ifstream in(sample,std::ios::binary);
        if(in) {
            std::string bytes((std::istreambuf_iterator<char>(in)),{});
            documents[active].path=sample.wstring();
            sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(bytes.c_str()));
            updatePreview();
            if(previewSize(L"[[ 링크 자동완성 + 오늘 할 일#제목 제목 링크")<0 ||
               previewSize(L"![[파일]] 삽입")<0 ||
               previewSize(L"정상 링크 뒤 문장")<0) return 84;
            size_t wikiCount=0;
            for(const auto& action:previewActions) if(action.wiki) {
                ++wikiCount;
                if(action.broken || action.url!=(sample.parent_path()/L"오늘 할 일.md").wstring()) return 85;
            }
            if(wikiCount!=2) return 86;
        }
    }
    std::puts("preview flow passed");
    return 0;
}
