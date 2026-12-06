#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

struct UpdatePreferences {
    bool automatic=true;
    std::int64_t lastAttempt=0;
};
enum class UpdateStatus { Unavailable,Current,Available };
struct UpdateResult {
    UpdateStatus status=UpdateStatus::Unavailable;
    std::string tag;
};

// Pure helpers for release comparison and the isolated settings path.
bool newerReleaseVersion(std::string_view candidate,std::string_view current);
UpdateResult evaluateLatestRelease(std::string_view json,std::string_view current);
UpdateResult checkLatestRelease(std::string_view current,const std::function<std::string()>& fetch);
bool automaticUpdateDue(UpdatePreferences preferences,std::int64_t now);
bool readUpdatePreferences(const std::filesystem::path& path,UpdatePreferences& result);
bool writeUpdatePreferences(const std::filesystem::path& path,UpdatePreferences preferences);

void loadUpdatePreferences();
bool automaticUpdatesEnabled();
bool setAutomaticUpdatesEnabled(bool enabled);

void appendUpdateHelpMenu(HMENU help);
void startUpdateSchedule(HWND owner);
void stopUpdateSchedule(HWND owner);
void requestUpdateCheck(HWND owner);
bool handleUpdateTimer(HWND owner,WPARAM timer);
void openProjectWebsite(HWND owner);
void openProjectGitHub(HWND owner);
