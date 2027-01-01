#include "Image.h"
#include "Files.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <format>
#include <stdexcept>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace ember {

Image loadImage(const std::filesystem::path& path) {
    const auto bytes = readFile(path);
    try {
        return decodeImage(bytes);
    } catch (const std::exception& error) {
        throw std::runtime_error(toUtf8(path) + ": " + error.what());
    }
}

Image decodeImage(std::span<const uint8_t> bytes) {
    constexpr UINT MaxSize = 16384;
    const auto check = [](HRESULT hr) {
        if (FAILED(hr)) throw std::runtime_error(std::format("cannot decode the image (0x{:08X})", unsigned(hr)));
    };
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> rgba;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size())));
    check(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder));
    check(decoder->GetFrame(0, &frame));
    check(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &rgba));

    UINT width = 0, height = 0;
    check(rgba->GetSize(&width, &height));
    if (!width || !height || width > MaxSize || height > MaxSize)
        throw std::runtime_error(std::format("unsupported image size {} x {}", width, height));
    Image image{int(width), int(height), std::vector<uint8_t>(size_t(width) * height * 4)};
    check(rgba->CopyPixels(nullptr, width * 4, static_cast<UINT>(image.rgba.size()), image.rgba.data()));
    return image;
}

}
