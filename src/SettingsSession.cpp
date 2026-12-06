#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "DialogAppearance.h"
#include "AppState.h"
#include "Theme.h"
#include "Documents.h"
#include "SettingsSession.h"
#include "Scintilla.h"
#include "SplitView.h"
#include "CorruptStateBackup.h"
#include "LargeDocument.h"
#include "SettingsPersistenceInternal.h"
#include <commdlg.h>
#include <fstream>
#include <algorithm>
#include <cstdint>
#include <utility>

static bool restoringSession=false;
static bool recoveryPending=false;

namespace {
constexpr uint64_t maxSessionBytes=512ull*1024*1024;
constexpr size_t maxSessionTabs=100;
constexpr uint64_t hashSeed=14695981039346656037ull;
void hashSessionBytes(uint64_t& hash,const char* data,size_t size) {
    for(size_t i=0;i<size;++i) hash=(hash^static_cast<unsigned char>(data[i]))*1099511628211ull;
}
uint64_t documentFingerprint(HWND edit) {
    const auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    uint64_t value=14695981039346656037ull;
    for(size_t offset=0;offset<length;) {
        const auto count=(std::min)(length-offset,static_cast<size_t>(65536));
        auto bytes=reinterpret_cast<const unsigned char*>(sci(edit,SCI_GETRANGEPOINTER,offset,count));
        if(!bytes) break;
        for(size_t i=0;i<count;++i) value=(value^bytes[i])*1099511628211ull;
        offset+=count;
    }
    return value;
}
}

void writeSessionTo(const std::filesystem::path& target) {
    if(target.empty() || restoringSession) return;
    if(documents.size()>maxSessionTabs) return; // Keep the prior valid recovery file.
    capturePaneScrolls();
    struct TabState { std::string beforeText,afterText; uint64_t length{}; HWND edit{}; };
    std::vector<TabState> tabStates;
    tabStates.reserve(documents.size());
    auto append=[](std::string& out,auto value) {
        out.append(reinterpret_cast<const char*>(&value),sizeof(value));
    };
    const bool split=splitViewEnabled();
    std::string header=split?"NNS6":"NNS5", signature;
    append(header,static_cast<uint32_t>(documents.size()));
    append(header,static_cast<int32_t>(active));
    if(split) {
        append(header,static_cast<int32_t>(splitRatio()));
        append(header,static_cast<int32_t>(activePane()));
        append(header,static_cast<int32_t>(selectedPaneDocument(0)));
        append(header,static_cast<int32_t>(selectedPaneDocument(1)));
    }
    signature=header;
    uint64_t total=header.size()+sizeof(uint64_t);
    for(size_t i=0;i<documents.size();++i) {
        const auto& d=documents[i];
        int32_t shared=-1;
        if(split) for(size_t j=0;j<i;++j) if(sameDocument(d.edit,documents[j].edit)) {
            shared=static_cast<int32_t>(j); break;
        }
        auto& state=tabStates.emplace_back();
        state.edit=d.edit;
        state.length=d.dirty && shared<0?static_cast<uint64_t>(sci(d.edit,SCI_GETLENGTH)):0;
        if(state.length>maxEditableFileBytes || d.path.size()>32767) return;
        append(state.beforeText,static_cast<uint32_t>(d.path.size()));
        append(state.beforeText,static_cast<uint8_t>((d.dirty?1:0)|(d.bom?2:0)|(d.pinned?4:0)|
            (d.readMode?8:0)|(static_cast<uint8_t>(d.encoding)<<4)));
        append(state.beforeText,static_cast<uint8_t>(static_cast<int>(d.languageOverride)+1));
        if(split) { append(state.beforeText,static_cast<uint8_t>(d.pane)); append(state.beforeText,shared); }
        append(state.beforeText,state.length);
        state.beforeText.append(reinterpret_cast<const char*>(d.path.data()),d.path.size()*sizeof(wchar_t));
        const auto& revision=d.revision;
        append(state.beforeText,static_cast<uint8_t>((revision.known?1:0)|(revision.exists?2:0)));
        append(state.beforeText,revision.volume); append(state.beforeText,revision.indexHigh); append(state.beforeText,revision.indexLow);
        append(state.beforeText,revision.size); append(state.beforeText,revision.write); append(state.beforeText,revision.change);
        append(state.afterText,static_cast<int64_t>(sci(d.edit,SCI_GETCURRENTPOS)));
        append(state.afterText,static_cast<int32_t>(sci(d.edit,SCI_GETFIRSTVISIBLELINE)));
        POINT scroll=d.previewScroll;
        uint8_t scrollValid=d.previewScrollValid?1:0;
        if(!split && active>=0 && &d==&documents[active] && d.readMode && preview) {
            SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
            scrollValid=1;
        }
        append(state.afterText,scroll.x);
        append(state.afterText,scroll.y);
        append(state.afterText,scrollValid);
        if(split) { append(state.afterText,d.previewTop); append(state.afterText,d.previewTopY); }
        append(state.afterText,documentFingerprint(d.edit));
        std::vector<uint32_t> collapsed;
        const int lines=static_cast<int>(sci(d.edit,SCI_GETLINECOUNT));
        if(!largeDocument(d.edit)) for(int line=0;line<lines;++line)
            if((sci(d.edit,SCI_GETFOLDLEVEL,line)&SC_FOLDLEVELHEADERFLAG) &&
               !sci(d.edit,SCI_GETFOLDEXPANDED,line)) collapsed.push_back(static_cast<uint32_t>(line));
        append(state.afterText,static_cast<uint32_t>(collapsed.size()));
        for(auto line:collapsed) append(state.afterText,line);
        signature+=state.beforeText;
        signature+=state.afterText;
        total+=state.beforeText.size()+state.length+state.afterText.size();
        if(total>maxSessionBytes || collapsed.size()>1000000) return;
    }
    static std::filesystem::path lastTarget;
    static std::string lastSignature;
    std::error_code ec;
    if(target==lastTarget && signature==lastSignature && std::filesystem::is_regular_file(target,ec)) return;
    auto temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if(!out) return;
    uint64_t hash=hashSeed;
    auto put=[&](const char* data,size_t size) {
        out.write(data,static_cast<std::streamsize>(size));
        if(out) hashSessionBytes(hash,data,size);
    };
    put(header.data(),header.size());
    for(const auto& state:tabStates) {
        put(state.beforeText.data(),state.beforeText.size());
        for(uint64_t offset=0;offset<state.length;) {
            const auto count=(std::min)(state.length-offset,uint64_t{65536});
            auto bytes=reinterpret_cast<const char*>(sci(state.edit,SCI_GETRANGEPOINTER,offset,count));
            if(!bytes) { out.setstate(std::ios::failbit); break; }
            put(bytes,static_cast<size_t>(count));
            offset+=count;
        }
        put(state.afterText.data(),state.afterText.size());
        if(!out) break;
    }
    if(out) out.write(reinterpret_cast<const char*>(&hash),sizeof(hash));
    out.flush(); out.close();
    if(out && MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        lastTarget=target;
        lastSignature=std::move(signature);
    }
}
void writeSession() {
    if(restoringSession) return;
    if(recoveryPending) { KillTimer(mainWindow,sessionRecoveryTimer); recoveryPending=false; }
    writeSessionTo(sessionPath);
}
void scheduleSessionRecovery() {
    if(!restoringSession && !recoveryPending && mainWindow && !sessionPath.empty())
        recoveryPending=SetTimer(mainWindow,sessionRecoveryTimer,1500,nullptr)!=0;
}
void finishSessionRecovery() {
    KillTimer(mainWindow,sessionRecoveryTimer); recoveryPending=false;
    writeSession();
}
namespace {
struct SavedSessionTab {
    std::wstring path; std::string content; bool dirty{},bom{},pinned{},readMode{};
    TextEncoding encoding{}; SyntaxLanguage languageOverride{SyntaxLanguage::Auto};
    int64_t cursor{}; int32_t firstVisible{}; POINT previewScroll{}; bool previewScrollValid{};
    LONG previewTop=-1,previewTopY{};
    uint64_t fingerprint{}; std::vector<uint32_t> collapsed;
    uint8_t pane{}; int32_t shared=-1;
    FileRevision revision{};
};
struct SavedSession {
    bool split{},viewStored{};
    int32_t selected=-1,ratio=500,pane=0,left=-1,right=-1;
    std::vector<SavedSessionTab> tabs;
};
bool readSessionData(const std::filesystem::path& source,SavedSession& session,bool loadContent) {
    if(source.empty()) return false;
    std::ifstream in(source,std::ios::binary);
    std::error_code ec;
    uint64_t remaining=std::filesystem::file_size(source,ec);
    if(!in || ec || remaining>maxSessionBytes) return false;
    uint64_t hash=hashSeed; bool checksummed=false;
    auto readBytes=[&](void* data,uint64_t size) {
        if(size>remaining) return false;
        if(size && !(in.read(reinterpret_cast<char*>(data),static_cast<std::streamsize>(size)))) return false;
        hashSessionBytes(hash,static_cast<const char*>(data),static_cast<size_t>(size));
        remaining-=size; return true;
    };
    auto skipBytes=[&](uint64_t size) {
        if(checksummed) {
            char buffer[65536];
            while(size) {
                auto block=(std::min)(size,static_cast<uint64_t>(sizeof(buffer)));
                if(!readBytes(buffer,block)) return false;
                size-=block;
            }
            return true;
        }
        if(size>remaining || !in.seekg(static_cast<std::streamoff>(size),std::ios::cur)) return false;
        remaining-=size; return true;
    };
    auto read=[&](auto& value){return readBytes(&value,sizeof(value));};
    char magic[4]{}; uint32_t count=0;
    if(!readBytes(magic,4) || !read(count) || count>maxSessionTabs) return false;
    auto format=std::string(magic,4);
    checksummed=format=="NNS5" || format=="NNS6";
    session.split=format=="NNS4" || format=="NNS6";
    session.viewStored=checksummed || session.split || format=="NNS3";
    const bool languageStored=session.viewStored || format=="NNS2";
    if(!languageStored && format!="NNS1") return false;
    auto validIndex=[&](int32_t index){return index>=-1 && index<static_cast<int32_t>(count);};
    if(session.viewStored && (!read(session.selected) || !validIndex(session.selected))) return false;
    if(session.split && (!read(session.ratio) || !read(session.pane) || !read(session.left) || !read(session.right) ||
       session.ratio<100 || session.ratio>900 || session.pane<0 || session.pane>1 ||
       !validIndex(session.left) || !validIndex(session.right))) return false;
    for (uint32_t i=0;i<count;++i) {
        uint32_t pathLength=0; uint8_t flags=0,language=0; uint64_t length=0;
        SavedSessionTab s;
        if(!read(pathLength) || !read(flags) || (languageStored && !read(language)) ||
           language>static_cast<uint8_t>(static_cast<int>(SyntaxLanguage::Bash)+1)) return false;
        if(session.split && (!read(s.pane) || !read(s.shared) || s.pane>1 ||
           s.shared<-1 || s.shared>=static_cast<int32_t>(i))) return false;
        if(!read(length) || pathLength>32767 || length>maxEditableFileBytes ||
           static_cast<uint64_t>(pathLength)*sizeof(wchar_t)+length>remaining ||
           (s.shared>=0 && length!=0)) return false;
        s.path.resize(pathLength);
        if(!readBytes(s.path.data(),static_cast<uint64_t>(pathLength)*sizeof(wchar_t))) return false;
        if(s.path.find(L'\0')!=std::wstring::npos) return false;
        if(checksummed) {
            uint8_t revision=0;
            if(!read(revision) || revision>3 || !read(s.revision.volume) || !read(s.revision.indexHigh) ||
                !read(s.revision.indexLow) || !read(s.revision.size) || !read(s.revision.write) || !read(s.revision.change)) return false;
            s.revision.known=(revision&1)!=0; s.revision.exists=(revision&2)!=0;
        }
        if(loadContent) {
            s.content.resize(static_cast<size_t>(length));
            if(!readBytes(s.content.data(),length)) return false;
            if(!validStateUtf8(s.content)) return false;
        } else if(!skipBytes(length)) return false;
        if(session.viewStored) {
            uint8_t scrollValid=0; uint32_t foldedCount=0;
            if(!read(s.cursor) || !read(s.firstVisible) || !read(s.previewScroll.x) || !read(s.previewScroll.y) ||
               !read(scrollValid) || (session.split && (!read(s.previewTop) || !read(s.previewTopY) || s.previewTop<-1)) ||
               !read(s.fingerprint) || !read(foldedCount) || foldedCount>1000000 ||
               static_cast<uint64_t>(foldedCount)*sizeof(uint32_t)>remaining) return false;
            if(loadContent) {
                s.collapsed.resize(foldedCount);
                if(!readBytes(s.collapsed.data(),static_cast<uint64_t>(foldedCount)*sizeof(uint32_t))) return false;
            } else if(!skipBytes(static_cast<uint64_t>(foldedCount)*sizeof(uint32_t))) return false;
            s.previewScrollValid=scrollValid!=0;
        }
        s.dirty=(flags&1)!=0; s.bom=(flags&2)!=0; s.pinned=(flags&4)!=0; s.readMode=(flags&8)!=0;
        auto value=(flags>>4)&7;
        s.encoding=value<=static_cast<uint8_t>(TextEncoding::ShiftJis)?static_cast<TextEncoding>(value):TextEncoding::Utf8;
        if(s.encoding==TextEncoding::Utf8 && s.bom) s.encoding=TextEncoding::Utf8Bom;
        if(language<=static_cast<uint8_t>(static_cast<int>(SyntaxLanguage::Bash)+1))
            s.languageOverride=static_cast<SyntaxLanguage>(static_cast<int>(language)-1);
        if(s.shared>=0) {
            const auto& original=session.tabs[s.shared];
            if(original.pane==s.pane || original.shared>=0 || original.path!=s.path || original.dirty!=s.dirty ||
               original.encoding!=s.encoding || original.languageOverride!=s.languageOverride) return false;
        }
        session.tabs.push_back(std::move(s));
    }
    if(session.split && ((session.left>=0 && session.tabs[session.left].pane!=0) ||
       (session.right>=0 && session.tabs[session.right].pane!=1) ||
       session.selected!=(session.pane==0?session.left:session.right))) return false;
    const auto expected=hash;
    uint64_t checksum{};
    return (!checksummed || (read(checksum) && expected==checksum)) && remaining==0;
}
struct RestoreGuard {
    bool previous=restoringSession;
    RestoreGuard() { restoringSession=true; }
    ~RestoreGuard() { restoringSession=previous; }
};
}
void restoreSessionFrom(const std::filesystem::path& source) {
    SavedSession session;
    if(!readSessionData(source,session,true)) {
        if(source==sessionPath) backupCorruptState(source);
        return;
    }
    auto& saved=session.tabs;
    bool hasDirty=false; for (auto& s:saved) hasDirty|=s.dirty;
    bool recover=!hasDirty || themedMessageBox(mainWindow,tr(IDS_DOC_RECOVER_QUESTION),tr(IDS_DOC_RECOVER_WORK),MB_YESNO|MB_ICONQUESTION)==IDYES;
    RestoreGuard guard;
    if (!saved.empty() && documents.size()==1 && documents[0].path.empty() && !documents[0].dirty) {
        DestroyWindow(documents[0].edit); documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    }
    if(documents.empty()) {
        resetSplitViewForSession();
        readMode=false;
        if(preview) ShowWindow(preview,SW_HIDE);
    }
    const bool restoringSplit=session.split && enableSplitView(false);
    if(restoringSplit) setSplitRatio(session.ratio);
    std::vector<HWND> restoredViews(saved.size());
    for (size_t savedIndex=0;savedIndex<saved.size();++savedIndex) {
        auto& s=saved[savedIndex];
        if(restoringSplit) activatePane(s.pane,false);
        int restored=-1;
        if(s.shared>=0) {
            int original=documentIndex(restoredViews[s.shared]);
            if(original>=0 && restoringSplit) restored=duplicateDocumentInPane(original,s.pane,true);
            if(restored<0) continue;
        } else if (s.dirty && recover) {
            size_t before=documents.size();
            newDocument(s.path,s.content,s.bom);
            if(documents.size()>before) {
                restored=active;
                auto& d=documents[restored]; d.encoding=s.encoding; d.dirty=true; d.recovered=true; d.revision=s.revision;
            }
        } else if (!s.path.empty()) {
            std::error_code ec;
            if(std::filesystem::is_regular_file(s.path,ec) && loadFile(s.path,true)) restored=active;
        } else if(restoringSplit && !s.dirty) {
            size_t before=documents.size(); newDocument();
            if(documents.size()>before) restored=active;
        }
        if(restored>=0) {
            auto& d=documents[restored];
            d.pinned=s.pinned; d.readMode=s.readMode && !largeDocument(d.edit); d.languageOverride=s.languageOverride;
            if(s.shared<0) configureDocumentLexer(d.edit,d.path,d.languageOverride);
            themeEditor(d.edit,d.readMode); selectDocument(restored);
            restoredViews[savedIndex]=d.edit;
            if(session.viewStored) {
                bool sameContent=documentFingerprint(d.edit)==s.fingerprint;
                if(sameContent) {
                    int lines=static_cast<int>(sci(d.edit,SCI_GETLINECOUNT));
                    for(uint32_t line:s.collapsed)
                        if(line<static_cast<uint32_t>(lines) && (sci(d.edit,SCI_GETFOLDLEVEL,line)&SC_FOLDLEVELHEADERFLAG))
                            sci(d.edit,SCI_FOLDLINE,line,SC_FOLDACTION_CONTRACT);
                }
                auto length=sci(d.edit,SCI_GETLENGTH);
                sci(d.edit,SCI_GOTOPOS,static_cast<WPARAM>(std::clamp<int64_t>(s.cursor,0,length)));
                sci(d.edit,SCI_SETFIRSTVISIBLELINE,std::max<int32_t>(0,s.firstVisible));
                d.previewScroll=s.previewScroll; d.previewScrollValid=s.previewScrollValid;
                d.previewTop=sameContent?s.previewTop:-1; d.previewTopY=s.previewTopY;
                if(readMode && d.previewScrollValid) restorePreviewScroll(restored);
            }
        }
    }
    if (documents.empty()) newDocument();
    auto resolved=[&](int32_t index){return index>=0?documentIndex(restoredViews[index]):-1;};
    if(restoringSplit) {
        restoreSplitSelections(session.pane,resolved(session.left),resolved(session.right),session.ratio);
    } else if(int restoredSelection=resolved(session.selected); restoredSelection>=0) {
        if(active>=0) ShowWindow(documents[active].edit,SW_HIDE);
        active=-1;
        selectDocument(restoredSelection);
    }
}
void restoreSession() { restoreSessionFrom(sessionPath); }
void saveNamedSession() { auto path=chooseSessionFile(true); if(!path.empty()) writeSessionTo(path); }
std::wstring chooseSessionFile(bool save) {
    wchar_t buffer[32768]{};
    OPENFILENAMEW dialog{}; dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=mainWindow;
    dialog.lpstrFile=buffer; dialog.nMaxFile=32768;
    std::wstring filter=uiText(IDS_DOC_FILTER_SESSION);
    filter.push_back(L'\0'); filter+=L"*.nnsession"; filter.push_back(L'\0');
    dialog.lpstrFilter=filter.c_str();
    dialog.lpstrDefExt=L"nnsession";
    dialog.Flags=OFN_EXPLORER|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if(!(save?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return L"";
    return buffer;
}
bool validSessionFile(const std::wstring& path) {
    SavedSession session;
    return readSessionData(path,session,false);
}
void loadNamedSession() {
    auto path=chooseSessionFile(false); if(path.empty()) return;
    if(!validSessionFile(path)) { themedMessageBox(mainWindow,tr(IDS_DOC_SESSION_READ_FAILED),tr(IDS_DOC_LOAD_SESSION),MB_ICONERROR); return; }
    for(int i=0;i<static_cast<int>(documents.size());++i) if(!confirmSave(i)) return;
    for(auto& doc:documents) DestroyWindow(doc.edit);
    documents.clear(); active=-1; TabCtrl_DeleteAllItems(tabs);
    resetSplitViewForSession();
    restoreSessionFrom(path);
    writeSession();
}
