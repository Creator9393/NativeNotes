#include "UpdateCheck.h"
#include "AppState.h"
#include "UiLanguage.h"
#include "Ids.h"
#include "../resources/UpdateStrings.h"
#include "../resources/AppVersion.h"
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace fs=std::filesystem;
int main() {
    using Status=UpdateStatus;
    const auto previews=R"([{"tag_name":"v0.8.0-beta.2","draft":true,"prerelease":true},{"tag_name":"v0.8.0-beta.1","draft":false,"prerelease":true}])";
    if(evaluateLatestRelease(previews,"0.8.0-dev").status!=Status::Available ||
       evaluateLatestRelease(previews,NN_VERSION_TEXT).status!=Status::Current ||
       evaluateLatestRelease(previews,"0.7.9").status!=Status::Unavailable) return 21;
    const auto release=[](std::string_view tag) {
        return std::string(R"({"tag_name":")")+std::string(tag)+R"(","draft":false,"prerelease":false})";
    };
    if(!newerReleaseVersion("v0.8.0",NN_VERSION_TEXT) || !newerReleaseVersion("1.0.0","0.9.99") ||
       !newerReleaseVersion("0.8.1-beta.10","0.8.1-beta.9") || !newerReleaseVersion("0.8.1","0.8.1-rc.2") ||
       !newerReleaseVersion("0.8.1-alpha","0.8.1-9") || newerReleaseVersion("0.8.0+different","0.8.0") ||
       newerReleaseVersion("0.8.0-rc.2","0.8.0") || newerReleaseVersion("0.7.9",NN_VERSION_TEXT)) return 1;
    for(auto bad:{"", "0.08.0", "1.2", "1.2.3.4", "1.2.3-01", "1.2.3+", "1.2.3-rc..1", "release-9.9.9",
                  "1.2.3/evil","1.2.3-../path","1.2.3-rc.1 "})
        if(newerReleaseVersion(bad,"0.0.1") || evaluateLatestRelease(release(bad),"0.0.1").status!=Status::Unavailable) return 2;
    auto result=evaluateLatestRelease(R"({"body":"fake \"tag_name\": \"99.9.9\"","assets":[{"tag_name":"2.2.2"}],"draft":false,"tag_name":"v0.8.0","prerelease":false,"numbers":[-3.5E+2,null,true]})",NN_VERSION_TEXT);
    if(result.status!=Status::Available || result.tag!="v0.8.0" ||
       evaluateLatestRelease(release("v0.7.9"),NN_VERSION_TEXT).status!=Status::Current ||
       evaluateLatestRelease(release("v0.8.0-dev"),NN_VERSION_TEXT).status!=Status::Current) return 3;
    for(auto json:{R"({"tag_name":"v1.0.0","draft":true,"prerelease":false})",
                   R"({"tag_name":"v1.0.0","draft":false,"prerelease":true})",
                   R"({"tag_name":"v1.0.0","draft":false})",
                   R"({"tag_name":"v1.0.0","tag_name":"v2.0.0","draft":false,"prerelease":false})",
                   R"({"nested":{"tag_name":"v1.0.0"},"draft":false,"prerelease":false})",
                   R"({"tag_name":"v1.0.0","draft":false,"prerelease":false,})",
                   R"({"tag_name":"v1.0.0","draft":false,"prerelease":false} garbage)",
                   R"({"tag_name":"v1.0.0","draft":false,"prerelease":false,"body":"\q"})",
                   R"({"tag_name":"v1.0.0","draft":false,"prerelease":false,"body":[1,]})"})
        if(evaluateLatestRelease(json,NN_VERSION_TEXT).status!=Status::Unavailable) return 4;
    if(checkLatestRelease(NN_VERSION_TEXT,[]{ return std::string{}; }).status!=Status::Unavailable ||
       checkLatestRelease(NN_VERSION_TEXT,[]{ throw std::runtime_error("offline"); return std::string{}; }).status!=Status::Unavailable ||
       checkLatestRelease(NN_VERSION_TEXT,[&]{ return release("v0.8.1"); }).status!=Status::Available) return 5;
    constexpr std::int64_t now=1800000000,oneWeek=604800;
    if(!automaticUpdateDue({},now) || automaticUpdateDue({false,0},now) ||
       automaticUpdateDue({true,now-oneWeek+1},now) || !automaticUpdateDue({true,now-oneWeek},now) ||
       !automaticUpdateDue({true,now+1},now)) return 6;
    const auto folder=fs::canonical(fs::temp_directory_path())/
        (L"NativeNotes-update-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(folder)) return 7;
    struct Cleanup {
        fs::path folder;
        ~Cleanup() {
            std::error_code ec;
            auto path=fs::weakly_canonical(folder,ec);
            if(!ec && path==folder) fs::remove_all(folder,ec);
        }
    } cleanup{folder};
    const auto file=folder/L"update-settings.txt";
    UpdatePreferences prefs;
    if(!readUpdatePreferences(file,prefs) || !prefs.automatic || prefs.lastAttempt || fs::exists(file)) return 8;
    sessionPath=folder/L"session.bin";
    loadUpdatePreferences();
    if(!automaticUpdatesEnabled() || !setAutomaticUpdatesEnabled(false) ||
       !readUpdatePreferences(file,prefs) || prefs.automatic || prefs.lastAttempt) return 9;
    if(!writeUpdatePreferences(file,{false,now})) return 10;
    loadUpdatePreferences();
    if(automaticUpdatesEnabled() || !setAutomaticUpdatesEnabled(true) ||
       !readUpdatePreferences(file,prefs) || !prefs.automatic || prefs.lastAttempt!=now) return 11;
    if(writeUpdatePreferences(file,{false,-1}) || !readUpdatePreferences(file,prefs) ||
       !prefs.automatic || prefs.lastAttempt!=now) return 12;
    std::ofstream(file,std::ios::binary|std::ios::trunc)<<"corrupt fixture";
    loadUpdatePreferences();
    if(!automaticUpdatesEnabled() || fs::exists(file)) return 13;
    bool backedUp=false;
    for(const auto& entry:fs::directory_iterator(folder))
        if(entry.path().filename().wstring().find(L"update-settings.txt.corrupt.")==0) backedUp=true;
    if(!backedUp) return 14;
    for(auto language:{DisplayLanguage::Korean,DisplayLanguage::English}) {
        setActiveDisplayLanguage(language);
        auto menu=CreatePopupMenu();
        appendUpdateHelpMenu(menu);
        const std::array<UINT,3> commands{ID_CHECK_UPDATES,ID_PROJECT_WEBSITE,ID_PROJECT_GITHUB};
        const std::array<UINT,3> labels{IDS_UPDATE_CHECK,IDS_UPDATE_HOME,IDS_UPDATE_GITHUB};
        if(GetMenuItemCount(menu)!=3) return 15;
        for(size_t i=0;i<commands.size();++i) {
            wchar_t label[256]{};
            if(GetMenuItemID(menu,static_cast<int>(i))!=commands[i] ||
               !GetMenuStringW(menu,commands[i],label,256,MF_BYCOMMAND) || label!=uiText(labels[i])) return 16;
        }
        DestroyMenu(menu);
    }
    std::puts("Release parsing, semantic version ordering, offline mock, weekly policy, isolated preference and bilingual menu tests passed.");
    return 0;
}
