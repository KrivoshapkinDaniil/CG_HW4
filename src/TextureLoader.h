#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace gfw
{
    struct ImageData
    {
        UINT Width = 0;
        UINT Height = 0;
        std::vector<uint8_t> Pixels; // 4 bytes per pixel (RGBA8)
    };

    class TextureLoader
    {
    public:
        static bool LoadRGBA(const std::filesystem::path& filePath, ImageData& outImage);
        static ImageData CreateSolidColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    };
}
