#include "TextureLoader.h"

#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace gfw
{
    bool TextureLoader::LoadRGBA(const std::filesystem::path& filePath, ImageData& outImage)
    {
        outImage = {};

        std::error_code ec;
        if (!std::filesystem::exists(filePath, ec) || !std::filesystem::is_regular_file(filePath, ec))
        {
            return false;
        }

        const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(comHr) && comHr != RPC_E_CHANGED_MODE)
        {
            return false;
        }

        ComPtr<IWICImagingFactory> factory;
        HRESULT hr = CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)
        );
        if (FAILED(hr))
        {
            return false;
        }

        ComPtr<IWICBitmapDecoder> decoder;
        hr = factory->CreateDecoderFromFilename(
            filePath.wstring().c_str(),
            nullptr,
            GENERIC_READ,
            WICDecodeMetadataCacheOnLoad,
            &decoder
        );
        if (FAILED(hr))
        {
            return false;
        }

        ComPtr<IWICBitmapFrameDecode> frame;
        hr = decoder->GetFrame(0, &frame);
        if (FAILED(hr))
        {
            return false;
        }

        UINT width = 0;
        UINT height = 0;
        hr = frame->GetSize(&width, &height);
        if (FAILED(hr) || width == 0 || height == 0)
        {
            return false;
        }

        ComPtr<IWICFormatConverter> converter;
        hr = factory->CreateFormatConverter(&converter);
        if (FAILED(hr))
        {
            return false;
        }

        hr = converter->Initialize(
            frame.Get(),
            GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone,
            nullptr,
            0.0,
            WICBitmapPaletteTypeCustom
        );
        if (FAILED(hr))
        {
            return false;
        }

        const UINT rowPitch = width * 4;
        const UINT imageSize = rowPitch * height;
        outImage.Width = width;
        outImage.Height = height;
        outImage.Pixels.resize(imageSize);

        hr = converter->CopyPixels(nullptr, rowPitch, imageSize, outImage.Pixels.data());
        if (FAILED(hr))
        {
            outImage = {};
            return false;
        }

        return true;
    }

    ImageData TextureLoader::CreateSolidColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        ImageData img;
        img.Width = 1;
        img.Height = 1;
        img.Pixels = { r, g, b, a };
        return img;
    }
}

