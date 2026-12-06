#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "ImageCodec.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <objbase.h>
#include <algorithm>
#include <cstring>

namespace {
using Microsoft::WRL::ComPtr;
class Apartment {
    HRESULT result=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
public:
    ~Apartment() { if(SUCCEEDED(result)) CoUninitialize(); }
};
ComPtr<IWICImagingFactory> factory() {
    ComPtr<IWICImagingFactory> result;
    CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&result));
    return result;
}
bool validSize(UINT w,UINT h) {
    return w && h && static_cast<uint64_t>(w)*h<=imageSourcePixelLimit;
}
ComPtr<IWICBitmapFrameDecode> fileFrame(IWICImagingFactory* wic,const ImageFileStamp& file) {
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if(!wic || FAILED(wic->CreateDecoderFromFilename(file.path.c_str(),nullptr,GENERIC_READ,
        WICDecodeMetadataCacheOnDemand,decoder.GetAddressOf()))) return frame;
    decoder->GetFrame(0,frame.GetAddressOf());
    return frame;
}
}

bool supportedImageFile(const std::filesystem::path& path) {
    const auto extension=path.extension().wstring();
    for(auto supported:{L".png",L".jpg",L".jpeg",L".jfif",L".bmp",L".gif",L".tif",L".tiff",L".ico",L".webp",L".heic",L".heif",L".avif"})
        if(_wcsicmp(extension.c_str(),supported)==0) return true;
    return false;
}
std::optional<ImageFileStamp> imageFileStamp(const std::filesystem::path& path) {
    if(path.empty() || !supportedImageFile(path)) return {};
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data) ||
       (data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return {};
    const uint64_t size=(static_cast<uint64_t>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
    if(!size || size>imageFileLimit) return {};
    const uint64_t modified=(static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
    return ImageFileStamp{path,size,modified};
}
std::optional<ImageInfo> readImageInfo(const ImageFileStamp& file) {
    Apartment apartment;
    auto wic=factory();
    auto frame=fileFrame(wic.Get(),file);
    UINT width=0,height=0;
    if(!frame || FAILED(frame->GetSize(&width,&height)) || !validSize(width,height)) return {};
    return ImageInfo{file,width,height};
}
bool validPngData(const std::vector<BYTE>& bytes) {
    constexpr BYTE signature[]={137,80,78,71,13,10,26,10};
    if(bytes.size()<33 || bytes.size()>imageFileLimit || memcmp(bytes.data(),signature,sizeof(signature))) return false;
    Apartment apartment;
    auto wic=factory();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT width=0,height=0;
    return wic && SUCCEEDED(wic->CreateStream(stream.GetAddressOf())) &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()),static_cast<DWORD>(bytes.size()))) &&
        SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,decoder.GetAddressOf())) &&
        SUCCEEDED(decoder->GetFrame(0,frame.GetAddressOf())) && SUCCEEDED(frame->GetSize(&width,&height)) && validSize(width,height);
}
bool bitmapToPng(HBITMAP bitmap,std::vector<BYTE>& bytes) {
    bytes.clear();
    Apartment apartment;
    auto wic=factory();
    ComPtr<IWICBitmap> source;
    UINT width=0,height=0;
    if(!bitmap || !wic || FAILED(wic->CreateBitmapFromHBITMAP(bitmap,nullptr,WICBitmapIgnoreAlpha,source.GetAddressOf())) ||
       FAILED(source->GetSize(&width,&height)) || !validSize(width,height)) return false;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,stream.GetAddressOf())) ||
       FAILED(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.GetAddressOf())) ||
       FAILED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) ||
       FAILED(encoder->CreateNewFrame(frame.GetAddressOf(),options.GetAddressOf())) ||
       FAILED(frame->Initialize(options.Get())) || FAILED(frame->SetSize(width,height))) return false;
    WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
    if(FAILED(frame->SetPixelFormat(&format)) || FAILED(frame->WriteSource(source.Get(),nullptr)) ||
       FAILED(frame->Commit()) || FAILED(encoder->Commit())) return false;
    STATSTG size{};
    HGLOBAL memory=nullptr;
    if(FAILED(stream->Stat(&size,STATFLAG_NONAME)) || !size.cbSize.QuadPart ||
       size.cbSize.QuadPart>imageFileLimit || FAILED(GetHGlobalFromStream(stream.Get(),&memory))) return false;
    const auto* data=static_cast<const BYTE*>(GlobalLock(memory));
    if(!data) return false;
    bytes.assign(data,data+static_cast<size_t>(size.cbSize.QuadPart));
    GlobalUnlock(memory);
    return true;
}
bool decodeScaledImage(const ImageInfo& info,UINT width,UINT height,ImagePixels& pixels) {
    if(!width || !height || static_cast<uint64_t>(width)*height>imageScaledPixelLimit) return false;
    // The cache key must describe the same file version that is decoded.
    auto current=imageFileStamp(info.file.path);
    if(!current || current->modified!=info.file.modified || current->size!=info.file.size) return false;
    Apartment apartment;
    auto wic=factory();
    auto frame=fileFrame(wic.Get(),info.file);
    UINT sourceWidth=0,sourceHeight=0;
    if(!frame || FAILED(frame->GetSize(&sourceWidth,&sourceHeight)) || !validSize(sourceWidth,sourceHeight) ||
       sourceWidth!=info.width || sourceHeight!=info.height) return false;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    if(FAILED(wic->CreateBitmapScaler(scaler.GetAddressOf())) ||
       FAILED(scaler->Initialize(frame.Get(),width,height,WICBitmapInterpolationModeFant)) ||
       FAILED(wic->CreateFormatConverter(converter.GetAddressOf())) ||
       FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                    nullptr,0,WICBitmapPaletteTypeCustom))) return false;
    ImagePixels result{width,height,std::vector<BYTE>(static_cast<size_t>(width)*height*4)};
    if(FAILED(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(result.bytes.size()),result.bytes.data()))) return false;
    pixels=std::move(result);
    return true;
}
