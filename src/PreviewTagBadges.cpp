#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewTagBadges.h"
#include "PreviewPaneState.h"
#include "MarkdownTags.h"
#include "TagSearch.h"
#include "AppState.h"
#include <richedit.h>
#include <algorithm>

namespace {
using Badge=PreviewBadge;
std::vector<Badge> badges;
}
void exchangePreviewBadges(std::vector<PreviewBadge>& other) { badges.swap(other); }
void updatePreviewTagBadges(const std::vector<std::wstring>& names) {
    badges.clear();
    if(!preview || names.empty()) return;
    CHARRANGE saved{};
    SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&saved));
    LONG from=0;
    for(const auto& name:names) {
        auto label=L"\u00a0#"+name+L"\u00a0";
        FINDTEXTEXW find{{from,-1},label.data(),{}};
        while(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN|FR_MATCHCASE,reinterpret_cast<LPARAM>(&find))>=0) {
            auto character=find.chrgText;
            character.cpMin++;
            character.cpMax=character.cpMin+1;
            SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&character));
            CHARFORMAT2W format{}; format.cbSize=sizeof(format);
            SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
            if((format.dwMask&CFM_BACKCOLOR) && format.crBackColor==tagBackground(dark) &&
               format.crTextColor==tagForeground(dark)) {
                badges.push_back({find.chrgText,name});
                from=find.chrgText.cpMax;
                break;
            }
            find.chrg.cpMin=find.chrgText.cpMax;
        }
    }
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&saved));
}
bool openPreviewTagAt(LONG position) {
    for(const auto& badge:badges) if(position>=badge.range.cpMin && position<badge.range.cpMax) {
        auto name=badge.name;
        showTagSearch(name);
        return true;
    }
    return false;
}
void paintPreviewTagBadges(HWND view,HDC dc) {
    if(!dc || badges.empty()) return;
    RECT client{}; GetClientRect(view,&client);
    POINTL screenTop{0,0}, screenBottom{client.right-1,client.bottom-1};
    const auto start=SendMessageW(view,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&screenTop));
    const auto finish=SendMessageW(view,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&screenBottom));
    auto first=std::lower_bound(badges.begin(),badges.end(),start,[](const Badge& badge,LRESULT pos) {
        return badge.range.cpMax<pos;
    });
    const auto fill=tagBackground(dark);
    CHARRANGE selection{};
    SendMessageW(view,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    for(auto it=first;it!=badges.end() && it->range.cpMin<=finish;++it) {
        const auto& range=it->range;
        if(selection.cpMin<range.cpMax && selection.cpMax>range.cpMin && selection.cpMin!=selection.cpMax) continue;
        POINTL left{},right{},last{};
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&left),range.cpMin);
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&last),range.cpMax-1);
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&right),range.cpMax);
        if(right.y!=left.y) right.x=last.x+MulDiv(4,GetDpiForWindow(view),96);
        if(left.y!=last.y || left.y<0 || left.y>=client.bottom || left.x<1 ||
           right.x-left.x<8 || right.x>client.right) continue;
        int top=left.y;
        const int limit=std::min<int>(client.bottom,top+MulDiv(64,GetDpiForWindow(view),96));
        while(top<limit && GetPixel(dc,left.x,top)!=fill) ++top;
        int bottom=top;
        while(bottom<limit && GetPixel(dc,left.x,bottom)==fill) ++bottom;
        if(bottom-top<5) continue;
        const auto surrounding=GetPixel(dc,left.x-1,(top+bottom)/2);
        if(surrounding==CLR_INVALID || surrounding==fill) continue;
        const int radius=std::min<int>(bottom-top,MulDiv(8,GetDpiForWindow(view),96));
        HRGN corners=CreateRectRgn(left.x,top,right.x,bottom);
        HRGN rounded=CreateRoundRectRgn(left.x,top,right.x,bottom,radius,radius);
        CombineRgn(corners,corners,rounded,RGN_DIFF);
        auto erase=CreateSolidBrush(surrounding);
        FillRgn(dc,corners,erase);
        DeleteObject(erase); DeleteObject(corners); DeleteObject(rounded);
    }
}
void redrawPreviewTagBadges() {
    if(preview && IsWindowVisible(preview))
        RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
}
