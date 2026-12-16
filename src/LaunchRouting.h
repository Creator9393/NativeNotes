#pragma once
#include "StoreBuild.h"

// Serialize discovery through window creation, including simultaneous Explorer launches.
class LaunchGate {
    HANDLE mutex=CreateMutexW(nullptr,FALSE,storeBuild?L"Local\\NativeNotes.Store.Launch":L"Local\\NativeNotes.Desktop.Launch");
    DWORD result=mutex?WaitForSingleObject(mutex,INFINITE):WAIT_FAILED;
public:
    void finish() {
        if(!mutex) return;
        if(result==WAIT_OBJECT_0 || result==WAIT_ABANDONED) ReleaseMutex(mutex);
        CloseHandle(mutex);
        mutex=nullptr;
    }
    ~LaunchGate() { finish(); }
};

namespace launch {
constexpr UINT dispatch=WM_APP+91;
constexpr ULONG_PTR protocol=storeBuild?0x4E4E5301:0x4E4E4401;
inline std::wstring profile() {
    auto path=sessionPath.wstring();
    if(path.empty()) {
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr,exe,32768);
        path=exe;
    }
    CharLowerBuffW(path.data(),static_cast<DWORD>(path.size()));
    return (storeBuild?L"NativeNotes.Store.":L"NativeNotes.Desktop.")+std::to_wstring(std::hash<std::wstring>{}(path));
}

inline bool forward(const std::vector<std::wstring>& paths) {
    if(alwaysNewWindow) return false;
    const auto key=profile();
    HWND h=nullptr;
    while((h=FindWindowExW(nullptr,h,L"NativeNotesWindow",nullptr))!=nullptr) {
        if(!GetPropW(h,key.c_str())) continue;
        std::wstring data;
        for(const auto& argument:paths) {
            std::error_code ec;
            auto path=std::filesystem::absolute(argument,ec);
            if(ec) return false;
            data+=path.native();
            data.push_back(0);
        }
        data.push_back(0);
        DWORD pid=0;
        GetWindowThreadProcessId(h,&pid);
        AllowSetForegroundWindow(pid);
        COPYDATASTRUCT packet{protocol,static_cast<DWORD>(data.size()*sizeof(wchar_t)),data.data()};
        DWORD_PTR accepted=0;
        if(SendMessageTimeoutW(h,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&packet),
                               SMTO_ABORTIFHUNG|SMTO_BLOCK,5000,&accepted) && accepted) return true;
    }
    return false;
}

inline std::vector<std::wstring> pending;
inline LRESULT receive(HWND h,const COPYDATASTRUCT* packet) {
    if(!packet || packet->dwData!=protocol || !packet->lpData || !packet->cbData ||
       packet->cbData%sizeof(wchar_t) || packet->cbData>4*1024*1024) return FALSE;
    std::wstring data(static_cast<const wchar_t*>(packet->lpData),packet->cbData/sizeof(wchar_t));
    if(data.back()!=0) return FALSE;
    std::vector<std::wstring> paths;
    for(size_t i=0;i<data.size()-1;) {
        auto end=data.find(wchar_t{},i);
        if(end==i || end==data.size()-1) return FALSE;
        auto path=data.substr(i,end-i);
        if(!std::filesystem::path(path).is_absolute()) return FALSE;
        paths.push_back(std::move(path));
        i=end+1;
    }
    if(!PostMessageW(h,dispatch,0,0)) return FALSE;
    pending.insert(pending.end(),paths.begin(),paths.end());
    return TRUE;
}

// Defer file I/O until recovery and any modal dialog have finished.
inline void drain(HWND h) {
    static bool busy=false;
    if(busy || !IsWindowEnabled(h)) return;
    busy=true;
    if(IsIconic(h)) ShowWindow(h,SW_RESTORE);
    SetForegroundWindow(h);
    while(!pending.empty()) {
        std::vector<std::wstring> batch;
        batch.swap(pending);
        openLaunchPaths(batch);
    }
    busy=false;
}
}
