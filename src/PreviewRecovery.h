#pragma once
#include "MarkdownPreviewInternal.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string_view>

// Checkpoints connect a composed RTF block to its source and deferred
// interaction data, so importer recovery can replace just that block.
struct PreviewRtfCheckpoint {
    size_t rtf{},source{},actions{},tags{},tables{},headings{};
    const char* kind="paragraph";
    bool raw{};
    size_t images{};
    size_t codes{};
    size_t inlineCodes{};
};
struct PreviewFailure { size_t line{},lastLine{}; const char* kind; DWORD error; };

inline void finishPreviewRtf(std::string& rtf) {
    // RichEdit rejects a document whose last paragraph is still inside a native row.
    if(rtf.size()>=5 && rtf.compare(rtf.size()-5,5,"\\row ")==0) rtf+="\\pard\\par ";
    rtf+='}';
}
inline CHARRANGE findPreviewText(HWND window,const std::wstring& label,LONG from) {
    FINDTEXTEXW find{{from,-1},const_cast<LPWSTR>(label.c_str()),{-1,-1}};
    if(SendMessageW(window,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&find))<0) return {-1,-1};
    return find.chrgText;
}
inline void logPreviewFailure(const std::filesystem::path& session,std::wstring_view source,
                              const char* stage,PreviewFailure issue) {
    if(session.empty()) return;
    auto signature=std::hash<std::wstring_view>{}(source)^
        (std::hash<std::string_view>{}(stage)<<1)^(issue.line<<8)^issue.error;
    static std::array<size_t,32> recent{};
    static size_t next=0,used=0;
    for(size_t i=0;i<used;++i) if(recent[i]==signature) return;
    auto log=session.parent_path()/L"preview.log";
    std::error_code ec;
    if(std::filesystem::file_size(log,ec)>=64*1024 && !ec) {
        auto backup=log; backup+=L".old";
        if(!MoveFileExW(log.c_str(),backup.c_str(),MOVEFILE_REPLACE_EXISTING)) return;
    }
    std::ofstream out(log,std::ios::binary|std::ios::app);
    if(!out) return;
    SYSTEMTIME now{}; GetLocalTime(&now);
    char row[240]{};
    std::snprintf(row,sizeof(row),"%04u-%02u-%02u %02u:%02u:%02u stage=%s line=%zu end=%zu block=%s error=0x%08lx\n",
        now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,
        stage,issue.line,issue.lastLine,issue.kind,issue.error);
    if(out<<row) {
        recent[next]=signature;
        next=(next+1)%recent.size();
        used=(std::min)(used+1,recent.size());
    }
}
// Recovery runs only after importing a complete RTF document twice has failed.
// A good prefix and a bad prefix bound the next block to replace.
template<class Stream,class Log>
bool recoverPreviewRtf(HWND window,const std::string& full,std::wstring_view source,
                       std::vector<PreviewRtfCheckpoint>& blocks,DWORD error,Stream stream,Log log,
                       std::vector<CHARRANGE>& rawRanges,size_t& warningLine) {
    const size_t count=blocks.size()-1;
    if(!count) return false;
    std::wstring prefix=L"[[[NN_RAW_";
    while(source.find(prefix)!=std::wstring_view::npos) prefix+=L'_';
    auto marker=[&](size_t i) { return prefix+std::to_wstring(i)+L"]]]"; };
    auto compose=[&](size_t limit) {
        auto result=full.substr(0,blocks.front().rtf);
        for(size_t i=0;i<limit;++i) {
            const auto& block=blocks[i];
            const auto& next=blocks[i+1];
            if(!block.raw) { result.append(full,block.rtf,next.rtf-block.rtf); continue; }
            auto text=source.substr(block.source,next.source-block.source);
            result+="\\pard\\cf1 ";
            rtfText(result,marker(i));
            while(!text.empty()) {
                auto newline=text.find(L'\n');
                auto line=text.substr(0,newline);
                if(!line.empty() && line.back()==L'\r') line.remove_suffix(1);
                rtfText(result,std::wstring(line));
                if(newline==std::wstring_view::npos || newline+1==text.size()) break;
                result+="\\par ";
                text.remove_prefix(newline+1);
            }
            rtfText(result,marker(i));
            result+="\\par ";
        }
        finishPreviewRtf(result);
        return result;
    };
    if(stream(compose(0))) return false;
    error=stream(full);
    while(error) {
        size_t good=0,bad=count;
        DWORD blockError=error;
        while(bad-good>1) {
            const auto middle=good+(bad-good)/2;
            if(auto result=stream(compose(middle))) { bad=middle; blockError=result; }
            else good=middle;
        }
        auto& block=blocks[bad-1];
        if(block.raw) return false;
        const auto end=blocks[bad].source;
        const auto line=1+static_cast<size_t>(std::count(source.begin(),source.begin()+block.source,L'\n'));
        auto lastLine=line+static_cast<size_t>(std::count(source.begin()+block.source,source.begin()+end,L'\n'));
        if(end>block.source && source[end-1]==L'\n') --lastLine;
        log("rtf-block",{line,lastLine,block.kind,blockError});
        if(!warningLine || line<warningLine) warningLine=line;
        block.raw=true;
        error=stream(compose(count));
    }
    LONG from=0;
    for(size_t i=0;i<count;++i) if(blocks[i].raw) {
        const auto token=marker(i);
        auto start=findPreviewText(window,token,from);
        if(start.cpMin<0) return false;
        auto end=findPreviewText(window,token,start.cpMax);
        if(end.cpMin<0) return false;
        SendMessageW(window,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&end));
        SendMessageW(window,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(L""));
        SendMessageW(window,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&start));
        SendMessageW(window,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(L""));
        from=end.cpMin-(start.cpMax-start.cpMin);
        rawRanges.push_back({start.cpMin,from});
    }
    CHARRANGE start{}; SendMessageW(window,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&start));
    return true;
}
