#include "Platform/Platform.hpp"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <stdexcept>
#include <format>
namespace ge::platform {
namespace {
void require(HRESULT hr){
    if(FAILED(hr)) throw std::runtime_error(std::format("PNG writer failed 0x{:08X}",unsigned(hr)));
}
struct Apartment {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ~Apartment(){if(SUCCEEDED(hr)) CoUninitialize();}
};
}
void write_png(const std::filesystem::path& file,unsigned width,unsigned height,std::span<const std::uint8_t> rgba){
    using Microsoft::WRL::ComPtr;
    if(!width || !height || rgba.size()>UINT32_MAX || width*size_t(height)*4!=rgba.size()) throw std::invalid_argument("PNG size");
    Apartment com;
    if(com.hr!=RPC_E_CHANGED_MODE) require(com.hr);
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;
    require(factory->CreateStream(&stream));
    require(stream->InitializeFromFilename(file.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    require(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    require(encoder->CreateNewFrame(&frame,nullptr));
    require(frame->Initialize(nullptr));require(frame->SetSize(width,height));
    WICPixelFormatGUID fmt=GUID_WICPixelFormat32bppBGRA;
    require(frame->SetPixelFormat(&fmt));
    if(fmt!=GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("Unsupported PNG BGRA format");
    std::vector<BYTE> bgra(rgba.begin(),rgba.end());
    for(size_t i=0;i<bgra.size();i+=4) std::swap(bgra[i],bgra[i+2]);
    require(frame->WritePixels(height,width*4,UINT(bgra.size()),bgra.data()));
    require(frame->Commit());require(encoder->Commit());
}
}
