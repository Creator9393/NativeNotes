#define UNICODE
#define _UNICODE
#include "UpdateCheck.h"
#include "AppState.h"
#include "CorruptStateBackup.h"
#include "DialogAppearance.h"
#include "Ids.h"
#include "NoteLinks.h"
#include "StoreBuild.h"
#include "TextUtil.h"
#include "UiLanguage.h"
#include "../resources/AppVersion.h"
#include "../resources/UpdateStrings.h"
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <memory>
#include <sstream>
#include <thread>
#include <vector>

namespace {
constexpr std::int64_t week=7*24*60*60;
constexpr size_t maximumJson=512*1024;
constexpr UINT_PTR scheduleTimer=0x6A17,resultTimer=0x6A18;
constexpr wchar_t homeUrl[]=L"https://nativenotes.pages.dev/";
constexpr wchar_t githubUrl[]=L"https://github.com/Creator9393/NativeNotes";
constexpr wchar_t releaseTagUrl[]=L"https://github.com/Creator9393/NativeNotes/releases/tag/";
UpdatePreferences preferences;

bool digit(char c) { return c>='0' && c<='9'; }
bool identifier(char c) { return digit(c) || (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='-'; }
bool numeric(std::string_view value) {
    return !value.empty() && std::all_of(value.begin(),value.end(),digit);
}
bool number(std::string_view value) { return numeric(value) && (value.size()==1 || value.front()!='0'); }
int compareText(std::string_view a,std::string_view b) {
    const auto result=a.compare(b); return result<0?-1:result>0?1:0;
}
int compareNumeric(std::string_view a,std::string_view b) {
    if(a.size()!=b.size()) return a.size()<b.size()?-1:1;
    return compareText(a,b);
}

struct Version {
    std::array<std::string_view,3> core;
    std::vector<std::string_view> pre;
};
bool versionParts(std::string_view parts,std::vector<std::string_view>* result) {
    if(parts.empty()) return false;
    for(;;) {
        const auto dot=parts.find('.');
        const auto token=parts.substr(0,dot);
        if(token.empty() || !std::all_of(token.begin(),token.end(),identifier) ||
           (result && numeric(token) && !number(token))) return false;
        if(result) result->push_back(token);
        if(dot==std::string_view::npos) return true;
        parts.remove_prefix(dot+1);
    }
}
bool parseVersion(std::string_view text,Version& result) {
    if(text.empty() || text.size()>128) return false;
    if(text.front()=='v' || text.front()=='V') text.remove_prefix(1);
    if(auto plus=text.find('+');plus!=std::string_view::npos) {
        if(!versionParts(text.substr(plus+1),nullptr)) return false;
        text=text.substr(0,plus);
    }
    if(auto dash=text.find('-');dash!=std::string_view::npos) {
        if(!versionParts(text.substr(dash+1),&result.pre)) return false;
        text=text.substr(0,dash);
    }
    for(size_t i=0;i<3;++i) {
        const auto dot=text.find('.');
        if((i==2)!=(dot==std::string_view::npos)) return false;
        result.core[i]=text.substr(0,dot);
        if(!number(result.core[i])) return false;
        if(i<2) text.remove_prefix(dot+1);
    }
    return true;
}
int compareVersion(const Version& a,const Version& b) {
    for(size_t i=0;i<3;++i)
        if(auto order=compareNumeric(a.core[i],b.core[i])) return order;
    if(a.pre.empty()!=b.pre.empty()) return a.pre.empty()?1:-1;
    const bool aDev=a.pre.size()==1 && a.pre.front()=="dev";
    const bool bDev=b.pre.size()==1 && b.pre.front()=="dev";
    if(aDev!=bDev) return aDev?-1:1;
    for(size_t i=0;i<(std::min)(a.pre.size(),b.pre.size());++i) {
        const auto x=a.pre[i],y=b.pre[i];
        const bool xn=numeric(x),yn=numeric(y);
        if(xn!=yn) return xn?-1:1;
        if(auto order=xn?compareNumeric(x,y):compareText(x,y)) return order;
    }
    return a.pre.size()<b.pre.size()?-1:a.pre.size()>b.pre.size()?1:0;
}

// Parse only the top-level release fields; nested strings or release notes
// containing similar names are deliberately ignored. The whole JSON value
// must be well-formed, depth-limited and size-limited before using the tag.
class Json {
    std::string_view input;
    size_t pos=0;
    char peek() const { return pos<input.size()?input[pos]:'\0'; }
    void space() { while(pos<input.size() && (peek()==' ' || peek()=='\t' || peek()=='\r' || peek()=='\n')) ++pos; }
    bool literal(std::string_view word) {
        if(input.substr(pos,word.size())!=word) return false;
        pos+=word.size(); return true;
    }
    bool take(char c) { space(); if(peek()!=c || pos==input.size()) return false; ++pos; return true; }
    bool string(std::string* out=nullptr) {
        if(!take('"')) return false;
        if(out) out->clear();
        while(pos<input.size()) {
            auto c=static_cast<unsigned char>(input[pos++]);
            if(c=='"') return true;
            if(c<32) return false;
            if(c=='\\') {
                if(pos==input.size()) return false;
                c=static_cast<unsigned char>(input[pos++]);
                switch(c) {
                case '"': case '\\': case '/': break;
                case 'b': c='\b'; break; case 'f': c='\f'; break;
                case 'n': c='\n'; break; case 'r': c='\r'; break; case 't': c='\t'; break;
                case 'u': {
                    unsigned value=0;
                    for(int i=0;i<4;++i) {
                        if(pos==input.size()) return false;
                        const char hex=input[pos++];
                        const int part=digit(hex)?hex-'0':hex>='a' && hex<='f'?hex-'a'+10:hex>='A' && hex<='F'?hex-'A'+10:-1;
                        if(part<0) return false;
                        value=value*16+part;
                    }
                    // Field names and semantic-version tags are ASCII.
                    c=value<128?static_cast<unsigned char>(value):0xff; break;
                }
                default: return false;
                }
            }
            if(out) out->push_back(static_cast<char>(c));
        }
        return false;
    }
    bool jsonNumber() {
        if(peek()=='-') ++pos;
        if(peek()=='0') ++pos;
        else {
            if(!digit(peek())) return false;
            do { ++pos; } while(digit(peek()));
        }
        if(peek()=='.') {
            ++pos; if(!digit(peek())) return false;
            do { ++pos; } while(digit(peek()));
        }
        if(peek()=='e' || peek()=='E') {
            ++pos; if(peek()=='+' || peek()=='-') ++pos;
            if(!digit(peek())) return false;
            do { ++pos; } while(digit(peek()));
        }
        return true;
    }
    bool value(unsigned depth) {
        if(depth>64) return false;
        space();
        switch(peek()) {
        case '"': return string();
        case 't': return literal("true");
        case 'f': return literal("false");
        case 'n': return literal("null");
        case '{':
            ++pos; if(take('}')) return true;
            do { if(!string() || !take(':') || !value(depth+1)) return false; } while(take(','));
            return take('}');
        case '[':
            ++pos; if(take(']')) return true;
            do { if(!value(depth+1)) return false; } while(take(','));
            return take(']');
        default: return jsonNumber();
        }
    }
    bool boolean(bool& result) {
        space(); if(literal("true")) { result=true; return true; }
        if(literal("false")) { result=false; return true; }
        return false;
    }
public:
    explicit Json(std::string_view text):input(text) {}
    bool releaseTag(std::string& tag,bool allowPrerelease=false) {
        bool haveTag=false,haveDraft=false,havePrerelease=false,draft=false,prerelease=false;
        if(!take('{')) return false;
        do {
            std::string key;
            if(!string(&key) || !take(':')) return false;
            if(key=="tag_name") {
                if(haveTag || !string(&tag)) return false;
                haveTag=true;
            } else if(key=="draft") {
                if(haveDraft || !boolean(draft)) return false;
                haveDraft=true;
            } else if(key=="prerelease") {
                if(havePrerelease || !boolean(prerelease)) return false;
                havePrerelease=true;
            } else if(!value(0)) return false;
        } while(take(','));
        if(!take('}')) return false;
        space();
        return pos==input.size() && haveTag && haveDraft && havePrerelease && !draft && (allowPrerelease || !prerelease);
    }
    bool releaseTags(std::vector<std::string>& tags,bool allowPrerelease) {
        if(!take('[')) return false;
        if(!take(']')) {
            do {
                space();
                const auto begin=pos;
                if(!value(0)) return false;
                std::string tag;
                if(Json(input.substr(begin,pos-begin)).releaseTag(tag,allowPrerelease))
                    tags.push_back(std::move(tag));
            } while(take(','));
            if(!take(']')) return false;
        }
        space();
        return pos==input.size();
    }
};

std::int64_t nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
std::filesystem::path preferencePath() {
    return sessionPath.empty()?std::filesystem::path{}:sessionPath.parent_path()/L"update-settings.txt";
}
struct HttpHandle {
    HINTERNET handle{};
    explicit HttpHandle(HINTERNET value):handle(value) {}
    ~HttpHandle() { if(handle) WinHttpCloseHandle(handle); }
};
std::string fetchRelease() {
    constexpr int timeout=5000;
    const auto began=GetTickCount64();
    HttpHandle session(WinHttpOpen(L"NativeNotes",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                   WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    if(!session.handle || !WinHttpSetTimeouts(session.handle,timeout,timeout,timeout,timeout)) return {};
    HttpHandle connection(WinHttpConnect(session.handle,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0));
    if(!connection.handle) return {};
    HttpHandle request(WinHttpOpenRequest(connection.handle,L"GET",L"/repos/Creator9393/NativeNotes/releases?per_page=20",
                       nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    if(!request.handle) return {};
    DWORD redirect=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!WinHttpSetOption(request.handle,WINHTTP_OPTION_REDIRECT_POLICY,&redirect,sizeof(redirect)) ||
       !WinHttpSetOption(request.handle,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof(disable))) return {};
    const wchar_t headers[]=L"Accept: application/vnd.github+json\r\n";
    if(!WinHttpSendRequest(request.handle,headers,DWORD(-1),WINHTTP_NO_REQUEST_DATA,0,0,0) ||
       !WinHttpReceiveResponse(request.handle,nullptr)) return {};
    DWORD status=0,size=sizeof(status);
    if(!WinHttpQueryHeaders(request.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX) || status!=200) return {};
    std::string response;
    char bytes[8192];
    for(;;) {
        if(GetTickCount64()-began>20000) return {};
        DWORD count=0;
        if(!WinHttpReadData(request.handle,bytes,sizeof(bytes),&count)) return {};
        if(!count) return response;
        if(response.size()+count>maximumJson) return {};
        response.append(bytes,count);
    }
}
struct Pending {
    std::atomic<bool> done{false};
    UpdateResult result;
};
std::shared_ptr<Pending> pending;
bool requestedManually=false;
bool initialSchedule=true;
void openLink(HWND owner,const wchar_t* url) {
    if(reinterpret_cast<INT_PTR>(ShellExecuteW(owner,L"open",url,nullptr,nullptr,SW_SHOWNORMAL))<=32)
        showNoteToast(owner,uiText(IDS_UPDATE_OPEN_FAILED));
}
void beginCheck(HWND owner,bool manual) {
    if(pending) {
        if(manual) {
            requestedManually=true;
            SetTimer(owner,resultTimer,200,nullptr);
            showNoteToast(owner,uiText(IDS_UPDATE_CHECKING));
        }
        return;
    }
    auto state=std::make_shared<Pending>();
    if(!SetTimer(owner,resultTimer,200,nullptr)) return;
    pending=state;
    requestedManually=manual;
    preferences.lastAttempt=nowSeconds();
    // Persist the attempt, even when offline, so opening the app repeatedly
    // cannot create an unbounded sequence of network checks.
    const auto path=preferencePath();
    if(!path.empty()) writeUpdatePreferences(path,preferences);
    if(manual) showNoteToast(owner,uiText(IDS_UPDATE_CHECKING));
    try {
        // Own the result in the worker; never touch HWNDs, session data, or
        // language/theme state. Closing the app need not wait for a network
        // call, and a late result can simply release this shared object.
        std::thread([state] {
            state->result=checkLatestRelease(NN_VERSION_TEXT,fetchRelease);
            state->done.store(true,std::memory_order_release);
        }).detach();
    } catch(...) {
        pending.reset(); KillTimer(owner,resultTimer);
        if(manual) showNoteToast(owner,uiText(IDS_UPDATE_UNAVAILABLE));
    }
}
}

bool newerReleaseVersion(std::string_view candidate,std::string_view current) {
    Version first,second;
    return parseVersion(candidate,first) && parseVersion(current,second) && compareVersion(first,second)>0;
}
UpdateResult evaluateLatestRelease(std::string_view json,std::string_view current) {
    if(json.empty() || json.size()>maximumJson) return {};
    std::string tag;
    Version first,second;
    if(!parseVersion(current,second)) return {};
    const auto start=json.find_first_not_of(" \t\r\n");
    if(start!=std::string_view::npos && json[start]=='[') {
        std::vector<std::string> tags;
        if(!Json(json).releaseTags(tags,!second.pre.empty())) return {};
        for(const auto& candidate:tags) {
            Version parsed;
            if(parseVersion(candidate,parsed) && (tag.empty() || newerReleaseVersion(candidate,tag)))
                tag=candidate;
        }
    } else if(!Json(json).releaseTag(tag)) return {};
    if(!parseVersion(tag,first)) return {};
    return {compareVersion(first,second)>0?UpdateStatus::Available:UpdateStatus::Current,std::move(tag)};
}
UpdateResult checkLatestRelease(std::string_view current,const std::function<std::string()>& fetch) {
    try { return evaluateLatestRelease(fetch(),current); } catch(...) { return {}; }
}
bool automaticUpdateDue(UpdatePreferences state,std::int64_t now) {
    return state.automatic && now>0 && (state.lastAttempt<=0 || state.lastAttempt>now || now-state.lastAttempt>=week);
}
bool readUpdatePreferences(const std::filesystem::path& path,UpdatePreferences& result) {
    result={};
    std::error_code error;
    if(path.empty() || !std::filesystem::exists(path,error)) return !error;
    std::ifstream input(path,std::ios::binary);
    if(!input) return false;
    char bytes[128]{};
    input.read(bytes,sizeof(bytes));
    if(input.bad() || input.gcount()>=static_cast<std::streamsize>(sizeof(bytes))) return false;
    std::istringstream fields(std::string(bytes,static_cast<size_t>(input.gcount())));
    std::string version; int enabled=0; std::int64_t last=0;
    if(!(fields>>version>>enabled>>last) || version!="NNU1" || (enabled!=0 && enabled!=1) || last<0) return false;
    fields>>std::ws;
    if(!fields.eof()) return false;
    result={enabled!=0,last}; return true;
}
bool writeUpdatePreferences(const std::filesystem::path& path,UpdatePreferences state) {
    if(path.empty() || state.lastAttempt<0) return false;
    auto temp=path;
    temp+=L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out) return false;
        out<<"NNU1 "<<(state.automatic?1:0)<<' '<<state.lastAttempt;
        out.flush(); out.close();
        if(!out) { DeleteFileW(temp.c_str()); return false; }
    }
    if(MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp.c_str()); return false;
}
void loadUpdatePreferences() {
    const auto path=preferencePath();
    if(!readUpdatePreferences(path,preferences)) {
        // Corruption must not silently destroy the existing file.
        if(!backupCorruptState(path)) preferences.automatic=false;
    }
}
bool automaticUpdatesEnabled() { return preferences.automatic; }
bool setAutomaticUpdatesEnabled(bool enabled) {
    if(preferences.automatic==enabled) return true;
    auto next=preferences; next.automatic=enabled;
    const auto path=preferencePath();
    if(!path.empty() && !writeUpdatePreferences(path,next)) return false;
    preferences=next; return true;
}
void appendUpdateHelpMenu(HMENU help) {
    if constexpr(!storeBuild) AppendMenuW(help,MF_STRING,ID_CHECK_UPDATES,tr(IDS_UPDATE_CHECK));
    AppendMenuW(help,MF_STRING,ID_PROJECT_WEBSITE,tr(IDS_UPDATE_HOME));
    AppendMenuW(help,MF_STRING,ID_PROJECT_GITHUB,tr(IDS_UPDATE_GITHUB));
}
void startUpdateSchedule([[maybe_unused]] HWND owner) {
    if constexpr(!storeBuild) {
        initialSchedule=true;
        SetTimer(owner,scheduleTimer,20000,nullptr);
    }
}
void stopUpdateSchedule(HWND owner) {
    KillTimer(owner,scheduleTimer); KillTimer(owner,resultTimer);
    pending.reset(); requestedManually=false;
}
void requestUpdateCheck([[maybe_unused]] HWND owner) {
    if constexpr(!storeBuild) beginCheck(owner,true);
}
bool handleUpdateTimer(HWND owner,WPARAM timer) {
    if(timer==scheduleTimer) {
        if(initialSchedule) {
            initialSchedule=false;
            SetTimer(owner,scheduleTimer,60*60*1000,nullptr);
        }
        if(!pending && IsWindowVisible(owner) && automaticUpdateDue(preferences,nowSeconds())) beginCheck(owner,false);
        return true;
    }
    if(timer!=resultTimer) return false;
    if(!pending) { KillTimer(owner,resultTimer); return true; }
    if(!pending->done.load(std::memory_order_acquire)) return true;
    if(!IsWindowEnabled(owner)) { SetTimer(owner,resultTimer,5000,nullptr); return true; }
    // Avoid activating the app from a background automatic check.
    if(!requestedManually && pending->result.status==UpdateStatus::Available &&
       preferences.automatic && GetForegroundWindow()!=owner) {
        SetTimer(owner,resultTimer,5000,nullptr);
        return true;
    }
    auto result=std::move(pending->result);
    pending.reset(); KillTimer(owner,resultTimer);
    const bool manual=requestedManually; requestedManually=false;
    if(result.status==UpdateStatus::Available && (manual || preferences.automatic)) {
        const auto message=uiFormat(IDS_UPDATE_AVAILABLE,{wideUtf8(result.tag),NN_WIDEN(NN_VERSION_TEXT)});
        if(themedMessageBox(owner,message.c_str(),tr(IDS_UPDATE_CHECK),MB_YESNO|MB_ICONINFORMATION)==IDYES)
            openLink(owner,(releaseTagUrl+wideUtf8(result.tag)).c_str());
    } else if(manual) {
        showNoteToast(owner,uiText(result.status==UpdateStatus::Current?IDS_UPDATE_CURRENT:IDS_UPDATE_UNAVAILABLE));
    }
    return true;
}
void openProjectWebsite(HWND owner) { openLink(owner,homeUrl); }
void openProjectGitHub(HWND owner) { openLink(owner,githubUrl); }
