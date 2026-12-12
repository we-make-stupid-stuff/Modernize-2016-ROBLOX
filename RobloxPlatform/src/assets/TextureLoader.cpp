// ================================
// 	ROBLOX ENGINE REWRITE
//
//	TextureLoader.cpp - Gdiplus::Image::FromFile decode + LockBits BGRA->RGBA8 copy.
//
//	TODOS: alpha PNGs may come back premultiplied through 32bppRGBA lock (opaque textures in scope v1)
// ================================
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h> // WIN32_LEAN_AND_MEAN above drops it; gdiplus headers need IStream/GUID types
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#endif

#include "TextureLoader.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace RobloxPlatform {
namespace Assets {

#if defined(_WIN32)
namespace {

// Process-lifetime GDI+ init (token intentionally never released; matches painter-side usage).
bool ensureGdiplus() {
    static bool started = false;
    static bool ok = false;
    if (!started) {
        started = true;
        Gdiplus::GdiplusStartupInput input;
        ULONG_PTR token = 0;
        ok = Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
    }
    return ok;
}

std::wstring widenPath(const char* path) {
    if (!path || !*path) return std::wstring();
    const int utf8Len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (utf8Len > 0) {
        std::wstring wide(static_cast<std::size_t>(utf8Len), L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide.data(), utf8Len) > 0) {
            wide.resize(static_cast<std::size_t>(utf8Len - 1));
            return wide;
        }
    }
    const int ansiLen = MultiByteToWideChar(CP_ACP, 0, path, -1, nullptr, 0);
    std::wstring wide(ansiLen > 0 ? static_cast<std::size_t>(ansiLen) : 0, L'\0');
    if (ansiLen > 0 && MultiByteToWideChar(CP_ACP, 0, path, -1, wide.data(), ansiLen) > 0) wide.resize(static_cast<std::size_t>(ansiLen - 1));
    return wide;
}

} // namespace
#endif

bool loadImageRGBA8(const char* path, LoadedImage& out) {
    out.width = 0;
    out.height = 0;
    out.rgba.clear();
#if !defined(_WIN32)
    (void)path;
    return false;
#else
    if (!path || !*path || !ensureGdiplus()) return false;
    const std::wstring wide = widenPath(path);
    if (wide.empty()) return false;
    Gdiplus::Bitmap image(wide.c_str());
    if (image.GetLastStatus() != Gdiplus::Ok) return false;
    const std::uint32_t width = image.GetWidth();
    const std::uint32_t height = image.GetHeight();
    if (width == 0 || height == 0) return false;
    Gdiplus::BitmapData bits{};
    Gdiplus::Rect rect(0, 0, static_cast<INT>(width), static_cast<INT>(height));
    if (image.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bits) != Gdiplus::Ok) return false; // 32bppARGB: non-premultiplied, memory byte order BGRA
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
    const std::uint8_t* srcBase = static_cast<const std::uint8_t*>(bits.Scan0);
    const bool flipRows = bits.Stride < 0; // negative stride = bottom-up rows
    const std::uint32_t rowBytes = width * 4;
    const std::uint32_t absStride = bits.Stride < 0 ? static_cast<std::uint32_t>(-bits.Stride) : static_cast<std::uint32_t>(bits.Stride);
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::uint8_t* srcRow = srcBase + (flipRows ? (height - 1 - y) : y) * absStride;
        std::uint8_t* dstRow = out.rgba.data() + static_cast<std::size_t>(y) * rowBytes;
        for (std::uint32_t x = 0; x < width; ++x) { // BGRA -> RGBA
            dstRow[x * 4] = srcRow[x * 4 + 2];
            dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
            dstRow[x * 4 + 2] = srcRow[x * 4];
            dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
        }
    }
    image.UnlockBits(&bits);
    return true;
#endif
}

bool loadImageDDSRGBA8(const char* path, LoadedImage& out) { // DDS BC1/BC2/BC3 mip0 or uncompressed 32bpp -> top-down RGBA8 (CLAIM #116)
    out.width = 0;
    out.height = 0;
    out.rgba.clear();
    if (!path || !*path) return false;
    FILE* file = std::fopen(path, "rb");
    if (!file) return false;
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (size < 128) {
        std::fclose(file);
        return false;
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    if (std::fread(data.data(), 1, data.size(), file) != data.size()) {
        std::fclose(file);
        return false;
    }
    std::fclose(file);
    auto u32at = [&data](std::size_t off) -> std::uint32_t { std::uint32_t v = 0; if (off + 4 <= data.size()) std::memcpy(&v, data.data() + off, 4); return v; };
    auto u16at = [&data](std::size_t off) -> std::uint32_t { std::uint32_t v = 0; if (off + 2 <= data.size()) std::memcpy(&v, data.data() + off, 2); return v; };
    if (std::memcmp(data.data(), "DDS ", 4) != 0 || u32at(4) != 124 || u32at(76) != 32) return false;
    const std::uint32_t height = u32at(12);
    const std::uint32_t width = u32at(16);
    const std::uint32_t pfFlags = u32at(80);
    const std::uint32_t bitCount = u32at(88);
    char fourcc[5] = {};
    std::memcpy(fourcc, data.data() + 84, 4);
    enum DdsFmt { FmtBC1, FmtBC2, FmtBC3, FmtBGRA32 };
    DdsFmt fmt = FmtBC1;
    std::size_t dataOff = 128;
    if (std::strcmp(fourcc, "DXT1") == 0) fmt = FmtBC1;
    else if (std::strcmp(fourcc, "DXT3") == 0) fmt = FmtBC2;
    else if (std::strcmp(fourcc, "DXT5") == 0) fmt = FmtBC3;
    else if (std::strcmp(fourcc, "DX10") == 0) {
        const std::uint32_t dxgi = u32at(128); // DXGI_FORMAT BC1=71/72, BC2=74/75, BC3=77/78
        if (dxgi == 71 || dxgi == 72) fmt = FmtBC1;
        else if (dxgi == 74 || dxgi == 75) fmt = FmtBC2;
        else if (dxgi == 77 || dxgi == 78) fmt = FmtBC3;
        else return false;
        dataOff = 148;
    } else if ((pfFlags & 0x4u) != 0 && bitCount == 32) fmt = FmtBGRA32; // DDPF_RGB uncompressed
    else return false;
    if (width == 0 || height == 0 || width > 16384 || height > 16384) return false;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * height * 4);
    if (fmt == FmtBGRA32) {
        const std::uint32_t masks[4] = {u32at(92), u32at(96), u32at(100), u32at(104)}; // R,G,B,A masks
        auto channel = [](std::uint32_t px, std::uint32_t mask) -> std::uint8_t {
            if (mask == 0) return 255;
            std::uint32_t shift = 0;
            while (((mask >> shift) & 1u) == 0) ++shift;
            std::uint32_t bits = 0;
            while (((mask >> (shift + bits)) & 1u) != 0) ++bits;
            const std::uint32_t maxv = (bits >= 32) ? 0xFFFFFFFFu : ((1u << bits) - 1u);
            const std::uint32_t v = (px & mask) >> shift;
            return static_cast<std::uint8_t>(maxv != 0 ? (v * 255u / maxv) : 255);
        };
        for (std::size_t i = 0; i < static_cast<std::size_t>(width) * height; ++i) {
            const std::size_t off = dataOff + i * 4;
            if (off + 4 > data.size()) return false;
            std::uint32_t pxv = 0;
            std::memcpy(&pxv, data.data() + off, 4);
            if (masks[3] == 0) pxv |= 0xFF000000u; // no alpha mask: force the A channel read below to 255 via mask-0 path
            for (int c = 0; c < 4; ++c) out.rgba[i * 4 + c] = channel(pxv, masks[c]);
        }
        // alpha mask 0 was ORed into pxv above only for the (absent) A bits; channel() returns 255 for mask 0 regardless
        return static_cast<std::size_t>(width) * height * 4 + dataOff <= data.size();
    }
    const std::uint32_t bw = (width + 3) / 4;
    const std::uint32_t bh = (height + 3) / 4;
    const std::size_t blockBytes = (fmt == FmtBC1) ? 8 : 16;
    if (dataOff + static_cast<std::size_t>(bw) * bh * blockBytes > data.size()) return false;
    auto expand565 = [](std::uint32_t c, std::uint8_t rgb[3]) { // 5-6-5 -> 8-bit (v*255/max, matches probe decoder)
        rgb[0] = static_cast<std::uint8_t>(((c >> 11) & 31u) * 255u / 31u);
        rgb[1] = static_cast<std::uint8_t>(((c >> 5) & 63u) * 255u / 63u);
        rgb[2] = static_cast<std::uint8_t>((c & 31u) * 255u / 31u);
    };
    auto decodeColour = [&](const std::uint8_t* blk, std::uint8_t pal[4][4], bool holeTransparent) { // BC1 palette rules shared by BC1/2/3 colour blocks
        const std::uint32_t c0 = u16at(static_cast<std::size_t>(blk - data.data())), c1 = u16at(static_cast<std::size_t>(blk - data.data()) + 2);
        std::uint8_t s[2][3] = {};
        expand565(c0, s[0]);
        expand565(c1, s[1]);
        for (int c = 0; c < 3; ++c) { pal[0][c] = s[0][c]; pal[1][c] = s[1][c]; }
        pal[0][3] = 255;
        pal[1][3] = 255;
        if (c0 > c1) {
            for (int c = 0; c < 3; ++c) { pal[2][c] = static_cast<std::uint8_t>((2 * s[0][c] + s[1][c]) / 3); pal[3][c] = static_cast<std::uint8_t>((s[0][c] + 2 * s[1][c]) / 3); }
            pal[2][3] = 255;
            pal[3][3] = 255;
        } else {
            for (int c = 0; c < 3; ++c) { pal[2][c] = static_cast<std::uint8_t>((s[0][c] + s[1][c]) / 2); pal[3][c] = 0; }
            pal[2][3] = 255;
            pal[3][3] = holeTransparent ? 0 : 255;
        }
    };
    for (std::uint32_t by = 0; by < bh; ++by) {
        for (std::uint32_t bx = 0; bx < bw; ++bx) {
            const std::uint8_t* blk = data.data() + dataOff + (static_cast<std::size_t>(by) * bw + bx) * blockBytes;
            std::uint8_t alphaTab[8] = {};
            for (int a = 0; a < 8; ++a) alphaTab[a] = 255;
            if (fmt == FmtBC2) {
                for (int a = 0; a < 16; ++a) alphaTab[a % 8] = 255; // placeholder overwritten per-pixel below from nibbles
            } else if (fmt == FmtBC3) {
                const std::uint32_t a0 = blk[0], a1 = blk[1];
                std::uint64_t bits = 0;
                std::memcpy(&bits, blk + 2, 6);
                alphaTab[0] = static_cast<std::uint8_t>(a0);
                alphaTab[1] = static_cast<std::uint8_t>(a1);
                if (a0 > a1) {
                    for (int a = 2; a < 8; ++a) alphaTab[a] = static_cast<std::uint8_t>(((7 - (a - 1)) * a0 + (a - 1) * a1) / 7);
                } else {
                    for (int a = 2; a < 6; ++a) alphaTab[a] = static_cast<std::uint8_t>(((5 - (a - 1)) * a0 + (a - 1) * a1) / 5);
                    alphaTab[6] = 0;
                    alphaTab[7] = 255;
                }
                (void)bits;
            }
            std::uint8_t pal[4][4] = {};
            const std::uint8_t* colBlk = blk;
            std::uint32_t idxOff = 0;
            if (fmt == FmtBC2) { colBlk = blk + 8; idxOff = 8; }
            else if (fmt == FmtBC3) { colBlk = blk + 8; idxOff = 8; }
            decodeColour(colBlk, pal, fmt == FmtBC1);
            std::uint32_t indices = 0;
            std::memcpy(&indices, colBlk + ((fmt == FmtBC1) ? 4 : 4), 4);
            std::uint64_t abits = 0;
            if (fmt == FmtBC3) std::memcpy(&abits, blk + 2, 6);
            for (int y = 0; y < 4; ++y) {
                for (int x = 0; x < 4; ++x) {
                    const std::uint32_t gx = bx * 4 + static_cast<std::uint32_t>(x), gy = by * 4 + static_cast<std::uint32_t>(y);
                    if (gx >= width || gy >= height) continue;
                    const int pi = y * 4 + x;
                    const int ci = static_cast<int>((indices >> (2 * pi)) & 3u);
                    std::uint8_t* dst = out.rgba.data() + (static_cast<std::size_t>(gy) * width + gx) * 4;
                    dst[0] = pal[ci][0];
                    dst[1] = pal[ci][1];
                    dst[2] = pal[ci][2];
                    if (fmt == FmtBC2) {
                        const std::uint8_t abyte = blk[pi / 2];
                        dst[3] = static_cast<std::uint8_t>(((abyte >> ((pi % 2) * 4)) & 0xFu) * 17u);
                    } else if (fmt == FmtBC3) {
                        dst[3] = alphaTab[(abits >> (3 * pi)) & 7u];
                    } else {
                        dst[3] = pal[ci][3];
                    }
                }
            }
            (void)idxOff;
        }
    }
    return true;
}

} // namespace Assets
} // namespace RobloxPlatform
