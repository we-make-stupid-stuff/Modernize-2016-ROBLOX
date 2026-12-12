// ================================
// 	ROBLOX ENGINE REWRITE
//
//	TextureLoader.h - minimal GDI+ image decode to RGBA8 (PNG/JPG/BMP via Gdiplus::Image::FromFile).
//
//	TODOS: premultiplied-alpha PNG exactness (v1 opaque textures only, see TextureLoader.cpp)
// ================================
#pragma once

#include <cstdint>
#include <vector>

namespace RobloxPlatform {
namespace Assets {

// Decoded image: RGBA8, top-down, tight rows (width*4 bytes per row).
struct LoadedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

// Decodes path (UTF-8 or ANSI) to LoadedImage; false on any failure with out cleared (callers fall back procedurally).
bool loadImageRGBA8(const char* path, LoadedImage& out);

// Decodes a DDS file (BC1/BC2/BC3 mip0, or uncompressed 32bpp) to top-down RGBA8; false on any failure with out cleared (CLAIM #116, shared by GL/Vulkan material samplers).
bool loadImageDDSRGBA8(const char* path, LoadedImage& out);

} // namespace Assets
} // namespace RobloxPlatform
