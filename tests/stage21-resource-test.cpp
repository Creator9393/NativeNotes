#define UNICODE
#define _UNICODE
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

#include "../resources/AppVersion.h"

#pragma comment(lib,"version.lib")

namespace {
struct Resource {
    const BYTE* bytes = nullptr;
    DWORD size = 0;
};

Resource loadResource(HMODULE module, WORD id, LPCWSTR type) {
    auto found=FindResourceW(module,MAKEINTRESOURCEW(id),type);
    if(!found) return {};
    auto loaded=LoadResource(module,found);
    return {static_cast<const BYTE*>(LockResource(loaded)),SizeofResource(module,found)};
}

WORD read16(const BYTE* data) {
    return static_cast<WORD>(data[0] | (static_cast<WORD>(data[1]) << 8));
}

DWORD read32(const BYTE* data) {
    return read16(data) | (static_cast<DWORD>(read16(data+2)) << 16);
}

DWORD readBig32(const BYTE* data) {
    return (static_cast<DWORD>(data[0]) << 24) |
        (static_cast<DWORD>(data[1]) << 16) |
        (static_cast<DWORD>(data[2]) << 8) | data[3];
}

bool validIconImage(Resource image,int size) {
    constexpr BYTE signature[]={137,80,78,71,13,10,26,10};
    if(!image.bytes || image.size<33 ||
       std::memcmp(image.bytes,signature,sizeof(signature))!=0 ||
       std::memcmp(image.bytes+12,"IHDR",4)!=0 ||
       readBig32(image.bytes+16)!=static_cast<DWORD>(size) ||
       readBig32(image.bytes+20)!=static_cast<DWORD>(size) ||
       image.bytes[24]!=8 || image.bytes[25]!=6) return false;

    HICON icon=CreateIconFromResourceEx(const_cast<BYTE*>(image.bytes),image.size,
        TRUE,0x00030000,size,size,LR_DEFAULTCOLOR);
    if(!icon) return false;
    ICONINFO info{};
    bool valid=false;
    if(GetIconInfo(icon,&info)) {
        BITMAP color{};
        valid=info.fIcon && info.hbmColor &&
            GetObjectW(info.hbmColor,sizeof(color),&color)==sizeof(color) &&
            color.bmWidth==size && color.bmHeight==size;
        if(info.hbmColor) DeleteObject(info.hbmColor);
        if(info.hbmMask) DeleteObject(info.hbmMask);
    }
    DestroyIcon(icon);
    return valid;
}

bool verifyIconGroup(HMODULE module,WORD id) {
    constexpr std::array<int,7> sizes={16,24,32,48,64,128,256};
    std::array<bool,sizes.size()> found{};
    const auto group=loadResource(module,id,RT_GROUP_ICON);
    if(!group.bytes || group.size<6 || read16(group.bytes)!=0 ||
       read16(group.bytes+2)!=1) return false;
    const auto count=read16(group.bytes+4);
    if(group.size<6u+14u*count) return false;
    for(unsigned i=0;i<count;++i) {
        const BYTE* entry=group.bytes+6+14*i;
        const int width=entry[0]?entry[0]:256;
        const int height=entry[1]?entry[1]:256;
        for(size_t k=0;k<sizes.size();++k) {
            if(width!=sizes[k] || height!=sizes[k]) continue;
            const Resource image=loadResource(module,read16(entry+12),RT_ICON);
            if(found[k] || read16(entry+6)!=32 ||
               read32(entry+8)!=image.size || !validIconImage(image,width))
                return false;
            found[k]=true;
        }
    }
    for(bool exists:found) if(!exists) return false;
    return true;
}

bool verifyVersion() {
    constexpr DWORD expected[]={NN_VERSION_NUMERIC};
    constexpr auto file=L".\\NativeNotes.exe";
    DWORD unused=0;
    const DWORD length=GetFileVersionInfoSizeW(file,&unused);
    if(length==0) return false;
    std::vector<BYTE> data(length);
    if(!GetFileVersionInfoW(file,0,length,data.data())) return false;
    VS_FIXEDFILEINFO* fixed=nullptr;
    UINT bytes=0;
    if(!VerQueryValueW(data.data(),L"\\",reinterpret_cast<void**>(&fixed),&bytes) ||
       bytes<sizeof(*fixed) || fixed->dwSignature!=0xFEEF04BD ||
       fixed->dwFileVersionMS!=MAKELONG(expected[1],expected[0]) ||
       fixed->dwFileVersionLS!=MAKELONG(expected[3],expected[2]) ||
       fixed->dwFileVersionMS!=fixed->dwProductVersionMS ||
       fixed->dwFileVersionLS!=fixed->dwProductVersionLS) return false;
    for(const auto key:{L"\\StringFileInfo\\040904b0\\FileVersion",
                        L"\\StringFileInfo\\040904b0\\ProductVersion"}) {
        wchar_t* version=nullptr;
        if(!VerQueryValueW(data.data(),key,reinterpret_cast<void**>(&version),&bytes) ||
           bytes==0 || std::wcscmp(version,NN_WIDEN(NN_VERSION_TEXT))!=0) return false;
    }
    return true;
}
}

int main() {
    HMODULE app=LoadLibraryExW(L".\\NativeNotes.exe",nullptr,
        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!app) { std::puts("FAIL: output EXE not found"); return 1; }
    const bool darkIcon=verifyIconGroup(app,1);
    const bool lightIcon=verifyIconGroup(app,2);
    FreeLibrary(app);
    const bool version=verifyVersion();
    if(!darkIcon || !lightIcon || !version) {
        std::printf("FAIL: dark=%d light=%d version=%d\n",darkIcon,lightIcon,version);
        return 2;
    }
    std::puts("PASS: output EXE contains both 7-size icon groups and current version resources.");
    return 0;
}
