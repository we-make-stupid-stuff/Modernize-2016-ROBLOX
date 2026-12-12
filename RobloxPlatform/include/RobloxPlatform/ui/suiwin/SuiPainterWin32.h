// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiPainterWin32.h - Win32 GDI backend for SuiPainter (suiwin, UIWin).
//
//	TODOS: alpha-blended fills/text (v1 solid only) + Justify mapping.
// ================================

#ifndef ROBLOX_PLATFORM_UI_SUIWIN_SUIPAINTERWIN32_H
#define ROBLOX_PLATFORM_UI_SUIWIN_SUIPAINTERWIN32_H

#pragma once

#include <RobloxPlatform/ui/Sui.h>

#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace RobloxPlatform {
namespace UI {

// Win32 GDI SuiPainterWin32: wraps a host HDC (never created/released here).
class SuiPainterWin32 : public SuiPainter {
public:
    explicit SuiPainterWin32(HDC hdc);
    ~SuiPainterWin32() override;

    SuiPainterWin32(const SuiPainterWin32&) = delete;
    SuiPainterWin32& operator=(const SuiPainterWin32&) = delete;

    // Caller owns the DC: balance save/restore + pushClip/popClip before setTarget.
    void setTarget(HDC hdc);
    HDC dc() const { return hdc_; }
    bool isActive() const;

    // Borrowed-HBITMAP registry keyed by SuiImageRef::path; caller keeps bitmaps alive.
    void registerImage(const std::string& sourceId, HBITMAP bitmap);
    void unregisterImage(const std::string& sourceId);
    void clearImageCache();
    int cachedImageCount() const;

    void save() override;
    void restore() override;
    void pushClip(const SuiRect& rect) override;
    void popClip() override;
    SuiRect clipRect() const override;

    void fillRect(const SuiRect& rect, const SuiColor& color) override;
    void fillRoundedRect(const SuiRect& rect, const SuiColor& color, int radius) override;
    void drawBorder(const SuiRect& rect, const SuiColor& color, int width = 1) override;
    void drawRoundedBorder(const SuiRect& rect, const SuiColor& color, int width,
                           int radius) override;
    void drawLine(const SuiPoint& from, const SuiPoint& to, const SuiColor& color,
                  int width = 1) override;
    void drawText(const SuiRect& rect, const SuiFont& font, const SuiColor& color,
                  const std::string& text, const SuiTextOptions& options) override;
    void drawImage(const SuiRect& destRect, const SuiImageRef& image) override;
    void drawImage(const SuiRect& destRect, const SuiImageRef& image,
                   const SuiRect& sourceRect) override;

    SuiSize textExtent(const SuiFont& font, const std::string& text) const override;
    int fontAscent(const SuiFont& font) const override;
    int fontDescent(const SuiFont& font) const override;
    int lineSpacing(const SuiFont& font) const override;
    SuiSize imageSize(const SuiImageRef& image) const override;

private:
    struct FontKey {
        std::string family;
        int pixelSize;
        int weight;
        bool italic;
        bool bold;
        FontKey() : pixelSize(0), weight(0), italic(false), bold(false) {}
        bool operator<(const FontKey& o) const {
            if (family != o.family) return family < o.family;
            if (pixelSize != o.pixelSize) return pixelSize < o.pixelSize;
            if (weight != o.weight) return weight < o.weight;
            if (italic != o.italic) return italic < o.italic;
            return bold < o.bold;
        }
    };

    struct OwnedBitmap {
        HBITMAP bitmap;
        int width;
        int height;
        OwnedBitmap() : bitmap(NULL), width(0), height(0) {}
    };

    struct DcSave {
        int id;
        std::size_t clipDepth;
        std::size_t clipSaveDepth;
        DcSave() : id(0), clipDepth(0), clipSaveDepth(0) {}
    };

    static const int kDefaultPixelSize = 12;

    static COLORREF toColorRef(const SuiColor& color);
    static RECT toRect(const SuiRect& rect);
    static SuiRect fromRect(const RECT& rect);
    static std::wstring toWide(const std::string& text);

    HFONT fontFor(const SuiFont& font) const;
    bool textMetricsFor(const SuiFont& font, TEXTMETRICW& out) const;
    int textWidthPx(const SuiFont& font, const std::wstring& text) const;
    std::wstring elidedText(const SuiFont& font, const std::wstring& text,
                            int maxWidth) const;
    const OwnedBitmap* ownedImageFor(const std::string& path) const;
    void drawBitmap(const SuiRect& destRect, HBITMAP bitmap, const SuiRect* sourceRect);

    HDC hdc_;
    mutable std::map<FontKey, HFONT> fontCache_;
    mutable std::map<std::string, OwnedBitmap> imageCache_;
    std::map<std::string, HBITMAP> imageRegistry_;
    std::vector<SuiRect> clipStack_;
    std::vector<int> clipSaveStack_;
    std::vector<DcSave> saveStack_;
};

} // namespace UI
} // namespace RobloxPlatform

#endif // ROBLOX_PLATFORM_UI_SUIWIN_SUIPAINTERWIN32_H
