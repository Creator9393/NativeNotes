#pragma once
#include <windows.h>
#include <filesystem>
#include <optional>
#include <vector>

struct ImageFileStamp {
    std::filesystem::path path;
    uint64_t size{},modified{};
};
struct ImageInfo {
    ImageFileStamp file;
    UINT width{},height{};
};
struct ImagePixels {
    UINT width{},height{};
    // Premultiplied BGRA, row order from top to bottom.
    std::vector<BYTE> bytes;
};
inline constexpr uint64_t imageFileLimit=128ull*1024*1024;
inline constexpr uint64_t imageSourcePixelLimit=64ull*1024*1024;
inline constexpr uint64_t imageScaledPixelLimit=4ull*1024*1024;
bool supportedImageFile(const std::filesystem::path& path);
std::optional<ImageFileStamp> imageFileStamp(const std::filesystem::path& path);
std::optional<ImageInfo> readImageInfo(const ImageFileStamp& file);
bool validPngData(const std::vector<BYTE>& bytes);
bool bitmapToPng(HBITMAP bitmap,std::vector<BYTE>& bytes);
bool decodeScaledImage(const ImageInfo& info,UINT width,UINT height,ImagePixels& pixels);
