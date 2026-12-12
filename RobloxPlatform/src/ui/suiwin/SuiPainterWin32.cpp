// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiPainterWin32.cpp - Win32 GDI backend for SuiPainter (suiwin, UIWin).
//
//	TODOS: alpha-blended fills/text (v1 solid only) + Justify mapping.
// ================================

#include <RobloxPlatform/ui/suiwin/SuiPainterWin32.h>

#include <objbase.h>
#include <gdiplus.h>

#include <mutex>
#include <vector>

#pragma comment(lib, "gdiplus")

namespace {

bool ensureGdiplus() {
    static std::once_flag once;
    static ULONG_PTR token = 0;
    static bool ok = false;
    std::call_once(once, []() {
        Gdiplus::GdiplusStartupInput input;
        token = 0;
        ok = Gdiplus::GdiplusStartup(&token, &input, NULL) == Gdiplus::Ok && token != 0;
    });
    return ok;
}

int clampBorderWidth(int width) { return width < 1 ? 1 : width; }

int minPair(int a, int b) { return a < b ? a : b; }

int clampRadius(int radius, int width, int height) {
    const int halfMin = minPair(width, height) / 2;
    if (radius < 0) return 0;
    return radius < halfMin ? radius : halfMin;
}

}  // namespace

namespace RobloxPlatform {
namespace UI {

SuiPainterWin32::SuiPainterWin32(HDC hdc) : hdc_(hdc) {}

SuiPainterWin32::~SuiPainterWin32() {
    std::map<FontKey, HFONT>::iterator fit = fontCache_.begin();
    for (; fit != fontCache_.end(); ++fit) {
        if (fit->second != NULL) DeleteObject(fit->second);
    }
    fontCache_.clear();
    std::map<std::string, OwnedBitmap>::iterator iit = imageCache_.begin();
    for (; iit != imageCache_.end(); ++iit) {
        if (iit->second.bitmap != NULL) DeleteObject(iit->second.bitmap);
    }
    imageCache_.clear();
}

void SuiPainterWin32::setTarget(HDC hdc) {
    hdc_ = hdc;
    clipStack_.clear();
    clipSaveStack_.clear();
    saveStack_.clear();
}

bool SuiPainterWin32::isActive() const { return hdc_ != NULL; }

void SuiPainterWin32::registerImage(const std::string& sourceId, HBITMAP bitmap) {
    if (sourceId.empty()) return;
    if (bitmap == NULL) {
        imageRegistry_.erase(sourceId);
        return;
    }
    imageRegistry_[sourceId] = bitmap;
}

void SuiPainterWin32::unregisterImage(const std::string& sourceId) {
    imageRegistry_.erase(sourceId);
}

void SuiPainterWin32::clearImageCache() {
    std::map<std::string, OwnedBitmap>::iterator it = imageCache_.begin();
    for (; it != imageCache_.end(); ++it) {
        if (it->second.bitmap != NULL) DeleteObject(it->second.bitmap);
    }
    imageCache_.clear();
    imageRegistry_.clear();
}

int SuiPainterWin32::cachedImageCount() const {
    return static_cast<int>(imageCache_.size() + imageRegistry_.size());
}

COLORREF SuiPainterWin32::toColorRef(const SuiColor& color) {
    return RGB(color.r, color.g, color.b);
}

RECT SuiPainterWin32::toRect(const SuiRect& rect) {
    RECT out;
    out.left = rect.x;
    out.top = rect.y;
    out.right = rect.right();
    out.bottom = rect.bottom();
    return out;
}

SuiRect SuiPainterWin32::fromRect(const RECT& rect) {
    return SuiRect(static_cast<int>(rect.left), static_cast<int>(rect.top),
                   static_cast<int>(rect.right - rect.left),
                   static_cast<int>(rect.bottom - rect.top));
}

std::wstring SuiPainterWin32::toWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int len = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                        static_cast<int>(text.size()), NULL, 0);
    if (len > 0) {
        std::wstring out(static_cast<std::size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                            &out[0], len);
        return out;
    }
    const int fallback = MultiByteToWideChar(CP_ACP, 0, text.c_str(),
                                             static_cast<int>(text.size()), NULL, 0);
    if (fallback > 0) {
        std::wstring out(static_cast<std::size_t>(fallback), L'\0');
        MultiByteToWideChar(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()),
                            &out[0], fallback);
        return out;
    }
    return std::wstring(text.begin(), text.end());
}

HFONT SuiPainterWin32::fontFor(const SuiFont& font) const {
    FontKey key;
    key.family = font.family;
    key.pixelSize = font.pixelSize;
    key.weight = static_cast<int>(font.weight);
    key.italic = font.italic;
    key.bold = font.bold;
    std::map<FontKey, HFONT>::const_iterator it = fontCache_.find(key);
    if (it != fontCache_.end()) return it->second;

    const std::wstring face = font.family.empty() ? L"Segoe UI" : toWide(font.family);
    const int px = font.pixelSize > 0 ? font.pixelSize : kDefaultPixelSize;
    int weight = static_cast<int>(font.weight);
    if (weight < 0) weight = 0;
    if (weight > 1000) weight = 1000;
    if (font.effectiveBold() && weight < FW_BOLD) weight = FW_BOLD;
    HFONT created = CreateFontW(-px, 0, 0, 0, weight, font.italic ? TRUE : FALSE,
                                FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                DEFAULT_PITCH | FF_DONTCARE, face.c_str());
    if (created == NULL && face != L"Segoe UI") {
        created = CreateFontW(-px, 0, 0, 0, weight, font.italic ? TRUE : FALSE,
                              FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
    fontCache_[key] = created;
    return created;
}

bool SuiPainterWin32::textMetricsFor(const SuiFont& font, TEXTMETRICW& out) const {
    const HFONT hf = fontFor(font);
    if (hf == NULL) return false;
    if (hdc_ != NULL) {
        const int saved = SaveDC(hdc_);
        if (saved == 0) return false;
        const HGDIOBJ old = SelectObject(hdc_, hf);
        const BOOL got = GetTextMetricsW(hdc_, &out);
        if (old != NULL) SelectObject(hdc_, old);
        RestoreDC(hdc_, saved);
        return got != FALSE;
    }
    HDC tmp = CreateCompatibleDC(NULL);
    if (tmp == NULL) return false;
    const HGDIOBJ old = SelectObject(tmp, hf);
    const BOOL got = GetTextMetricsW(tmp, &out);
    if (old != NULL) SelectObject(tmp, old);
    DeleteDC(tmp);
    return got != FALSE;
}

int SuiPainterWin32::textWidthPx(const SuiFont& font, const std::wstring& text) const {
    if (text.empty()) return 0;
    const HFONT hf = fontFor(font);
    if (hf == NULL) return 0;
    int width = 0;
    if (hdc_ != NULL) {
        const int saved = SaveDC(hdc_);
        if (saved == 0) return 0;
        const HGDIOBJ old = SelectObject(hdc_, hf);
        SIZE size;
        size.cx = 0;
        size.cy = 0;
        GetTextExtentPoint32W(hdc_, text.c_str(), static_cast<int>(text.size()), &size);
        width = static_cast<int>(size.cx);
        if (old != NULL) SelectObject(hdc_, old);
        RestoreDC(hdc_, saved);
        return width;
    }
    HDC tmp = CreateCompatibleDC(NULL);
    if (tmp == NULL) return 0;
    const HGDIOBJ old = SelectObject(tmp, hf);
    SIZE size;
    size.cx = 0;
    size.cy = 0;
    GetTextExtentPoint32W(tmp, text.c_str(), static_cast<int>(text.size()), &size);
    width = static_cast<int>(size.cx);
    if (old != NULL) SelectObject(tmp, old);
    DeleteDC(tmp);
    return width;
}

std::wstring SuiPainterWin32::elidedText(const SuiFont& font, const std::wstring& text,
                                         int maxWidth) const {
    const std::wstring ellipsis = L"\x2026";
    if (textWidthPx(font, ellipsis) > maxWidth) return std::wstring();
    std::wstring cut = text;
    while (!cut.empty() && textWidthPx(font, cut + ellipsis) > maxWidth) {
        cut.erase(cut.size() - 1);
    }
    return cut + ellipsis;
}

const SuiPainterWin32::OwnedBitmap* SuiPainterWin32::ownedImageFor(
    const std::string& path) const {
    std::map<std::string, OwnedBitmap>::const_iterator it = imageCache_.find(path);
    if (it != imageCache_.end()) return &it->second;

    OwnedBitmap decoded;
    if (ensureGdiplus()) {
        const std::wstring widePath = toWide(path);
        Gdiplus::Image* image = Gdiplus::Image::FromFile(widePath.c_str());
        if (image != NULL) {
            const int w = static_cast<int>(image->GetWidth());
            const int h = static_cast<int>(image->GetHeight());
            if (w > 0 && h > 0) {
                BITMAPINFO info;
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = w;
                info.bmiHeader.biHeight = -h;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                info.bmiHeader.biSizeImage = 0;
                info.bmiHeader.biXPelsPerMeter = 0;
                info.bmiHeader.biYPelsPerMeter = 0;
                info.bmiHeader.biClrUsed = 0;
                info.bmiHeader.biClrImportant = 0;
                void* bits = NULL;
                HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits,
                                                  NULL, 0);
                if (bitmap != NULL) {
                    HDC mem = CreateCompatibleDC(NULL);
                    if (mem != NULL) {
                        const HGDIOBJ old = SelectObject(mem, bitmap);
                        RECT full;
                        full.left = 0;
                        full.top = 0;
                        full.right = w;
                        full.bottom = h;
                        FillRect(mem, &full,
                                 static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                        Gdiplus::Graphics graphics(mem);
                        graphics.DrawImage(image, 0, 0, w, h);
                        if (old != NULL) SelectObject(mem, old);
                        DeleteDC(mem);
                        decoded.bitmap = bitmap;
                        decoded.width = w;
                        decoded.height = h;
                    } else {
                        DeleteObject(bitmap);
                    }
                }
            }
            delete image;
        }
    }
    std::pair<std::map<std::string, OwnedBitmap>::iterator, bool> inserted =
        imageCache_.insert(std::make_pair(path, decoded));
    return &inserted.first->second;
}

void SuiPainterWin32::drawBitmap(const SuiRect& destRect, HBITMAP bitmap,
                                 const SuiRect* sourceRect) {
    BITMAP bits;
    if (GetObjectW(bitmap, sizeof(bits), &bits) == 0) return;
    int srcX = 0;
    int srcY = 0;
    int srcW = static_cast<int>(bits.bmWidth);
    int srcH = static_cast<int>(bits.bmHeight);
    if (sourceRect != NULL) {
        srcX = sourceRect->x;
        srcY = sourceRect->y;
        srcW = sourceRect->width;
        srcH = sourceRect->height;
    }
    if (srcW <= 0 || srcH <= 0) return;
    HDC mem = CreateCompatibleDC(hdc_);
    if (mem == NULL) return;
    const HGDIOBJ old = SelectObject(mem, bitmap);
    const int prevMode = SetStretchBltMode(hdc_, HALFTONE);
    if (destRect.width == srcW && destRect.height == srcH) {
        BitBlt(hdc_, destRect.x, destRect.y, srcW, srcH, mem, srcX, srcY, SRCCOPY);
    } else {
        StretchBlt(hdc_, destRect.x, destRect.y, destRect.width, destRect.height, mem,
                   srcX, srcY, srcW, srcH, SRCCOPY);
    }
    SetStretchBltMode(hdc_, prevMode);
    if (old != NULL) SelectObject(mem, old);
    DeleteDC(mem);
}

void SuiPainterWin32::save() {
    if (!isActive()) return;
    const int saved = SaveDC(hdc_);
    if (saved == 0) return;
    DcSave state;
    state.id = saved;
    state.clipDepth = clipStack_.size();
    state.clipSaveDepth = clipSaveStack_.size();
    saveStack_.push_back(state);
}

void SuiPainterWin32::restore() {
    if (!isActive() || saveStack_.empty()) return;
    const DcSave state = saveStack_.back();
    saveStack_.pop_back();
    RestoreDC(hdc_, state.id);
    if (clipStack_.size() > state.clipDepth) clipStack_.resize(state.clipDepth);
    if (clipSaveStack_.size() > state.clipSaveDepth) {
        clipSaveStack_.resize(state.clipSaveDepth);
    }
}

void SuiPainterWin32::pushClip(const SuiRect& rect) {
    if (!isActive()) return;
    const int saved = SaveDC(hdc_);
    if (saved == 0) return;
    IntersectClipRect(hdc_, rect.x, rect.y, rect.right(), rect.bottom());
    clipSaveStack_.push_back(saved);
    const SuiRect current =
        clipStack_.empty() ? rect : clipStack_.back().intersected(rect);
    clipStack_.push_back(current);
}

void SuiPainterWin32::popClip() {
    if (!isActive() || clipStack_.empty()) return;
    clipStack_.pop_back();
    if (!clipSaveStack_.empty()) {
        const int saved = clipSaveStack_.back();
        clipSaveStack_.pop_back();
        RestoreDC(hdc_, saved);
    }
}

SuiRect SuiPainterWin32::clipRect() const {
    if (!clipStack_.empty()) return clipStack_.back();
    if (!isActive()) return SuiRect();
    RECT box;
    const int kind = GetClipBox(hdc_, &box);
    if (kind > 1) return fromRect(box);
    const int w = GetDeviceCaps(hdc_, HORZRES);
    const int h = GetDeviceCaps(hdc_, VERTRES);
    if (w <= 0 || h <= 0) return SuiRect();
    return SuiRect(0, 0, w, h);
}

void SuiPainterWin32::fillRect(const SuiRect& rect, const SuiColor& color) {
    if (!isActive() || rect.isEmpty()) return;
    HBRUSH brush = CreateSolidBrush(toColorRef(color));
    if (brush == NULL) return;
    RECT rc = toRect(rect);
    FillRect(hdc_, &rc, brush);
    DeleteObject(brush);
}

void SuiPainterWin32::fillRoundedRect(const SuiRect& rect, const SuiColor& color,
                                      int radius) {
    if (!isActive() || rect.isEmpty()) return;
    if (radius <= 0) {
        fillRect(rect, color);
        return;
    }
    const int r = clampRadius(radius, rect.width, rect.height);
    HBRUSH brush = CreateSolidBrush(toColorRef(color));
    if (brush == NULL) return;
    const HGDIOBJ oldBrush = SelectObject(hdc_, brush);
    const HGDIOBJ oldPen = SelectObject(hdc_, GetStockObject(NULL_PEN));
    RoundRect(hdc_, rect.x, rect.y, rect.right(), rect.bottom(), 2 * r, 2 * r);
    if (oldPen != NULL) SelectObject(hdc_, oldPen);
    if (oldBrush != NULL) SelectObject(hdc_, oldBrush);
    DeleteObject(brush);
}

void SuiPainterWin32::drawBorder(const SuiRect& rect, const SuiColor& color, int width) {
    if (!isActive() || rect.isEmpty()) return;
    const int w = clampBorderWidth(width);
    if (rect.width <= 2 * w || rect.height <= 2 * w) {
        fillRect(rect, color);
        return;
    }
    HBRUSH brush = CreateSolidBrush(toColorRef(color));
    if (brush == NULL) return;
    RECT strip;
    strip.left = rect.x;
    strip.top = rect.y;
    strip.right = rect.right();
    strip.bottom = rect.y + w;
    FillRect(hdc_, &strip, brush);
    strip.top = rect.bottom() - w;
    strip.bottom = rect.bottom();
    FillRect(hdc_, &strip, brush);
    strip.left = rect.x;
    strip.right = rect.x + w;
    strip.top = rect.y + w;
    strip.bottom = rect.bottom() - w;
    FillRect(hdc_, &strip, brush);
    strip.left = rect.right() - w;
    strip.right = rect.right();
    FillRect(hdc_, &strip, brush);
    DeleteObject(brush);
}

void SuiPainterWin32::drawRoundedBorder(const SuiRect& rect, const SuiColor& color,
                                        int width, int radius) {
    if (!isActive() || rect.isEmpty()) return;
    if (radius <= 0) {
        drawBorder(rect, color, width);
        return;
    }
    const int w = clampBorderWidth(width);
    if (rect.width <= 2 * w || rect.height <= 2 * w) {
        fillRoundedRect(rect, color, radius);
        return;
    }
    const int outerR = clampRadius(radius, rect.width, rect.height);
    const int inset = w / 2;
    const int pathW = rect.width - 2 * inset;
    const int pathH = rect.height - 2 * inset;
    const int pathR = clampRadius(outerR - inset, pathW, pathH);
    HPEN pen = CreatePen(PS_SOLID, w, toColorRef(color));
    if (pen == NULL) return;
    const HGDIOBJ oldPen = SelectObject(hdc_, pen);
    const HGDIOBJ oldBrush = SelectObject(hdc_, GetStockObject(NULL_BRUSH));
    RoundRect(hdc_, rect.x + inset, rect.y + inset, rect.right() - inset,
              rect.bottom() - inset, 2 * pathR, 2 * pathR);
    if (oldBrush != NULL) SelectObject(hdc_, oldBrush);
    if (oldPen != NULL) SelectObject(hdc_, oldPen);
    DeleteObject(pen);
}

void SuiPainterWin32::drawLine(const SuiPoint& from, const SuiPoint& to,
                               const SuiColor& color, int width) {
    if (!isActive()) return;
    HPEN pen = CreatePen(PS_SOLID, clampBorderWidth(width), toColorRef(color));
    if (pen == NULL) return;
    const HGDIOBJ oldPen = SelectObject(hdc_, pen);
    MoveToEx(hdc_, from.x, from.y, NULL);
    LineTo(hdc_, to.x, to.y);
    if (oldPen != NULL) SelectObject(hdc_, oldPen);
    DeleteObject(pen);
}

void SuiPainterWin32::drawText(const SuiRect& rect, const SuiFont& font,
                               const SuiColor& color, const std::string& text,
                               const SuiTextOptions& options) {
    if (!isActive() || rect.isEmpty() || text.empty()) return;
    const HFONT hf = fontFor(font);
    if (hf == NULL) return;
    std::wstring wide = toWide(text);
    if (options.elide && !options.wordWrap && rect.width > 0) {
        wide = elidedText(font, wide, rect.width);
        if (wide.empty()) return;
    }
    UINT flags = DT_NOPREFIX | DT_EXPANDTABS | DT_VCENTER;
    switch (options.align) {
        case SuiTextAlign::Left:
            flags |= DT_LEFT;
            break;
        case SuiTextAlign::HCenter:
            flags |= DT_CENTER;
            break;
        case SuiTextAlign::Right:
            flags |= DT_RIGHT;
            break;
        case SuiTextAlign::Justify:
            flags |= DT_LEFT;
            break;
    }
    flags |= options.wordWrap ? DT_WORDBREAK : DT_SINGLELINE;
    const int saved = SaveDC(hdc_);
    if (saved == 0) return;
    const HGDIOBJ oldFont = SelectObject(hdc_, hf);
    SetTextColor(hdc_, toColorRef(color));
    SetBkMode(hdc_, TRANSPARENT);
    IntersectClipRect(hdc_, rect.x, rect.y, rect.right(), rect.bottom());
    RECT rc = toRect(rect);
    DrawTextW(hdc_, wide.c_str(), -1, &rc, flags);
    if (oldFont != NULL) SelectObject(hdc_, oldFont);
    RestoreDC(hdc_, saved);
}

void SuiPainterWin32::drawImage(const SuiRect& destRect, const SuiImageRef& image) {
    if (!isActive() || destRect.isEmpty() || image.isEmpty()) return;
    const std::map<std::string, HBITMAP>::const_iterator rit =
        imageRegistry_.find(image.path);
    if (rit != imageRegistry_.end() && rit->second != NULL) {
        drawBitmap(destRect, rit->second, NULL);
        return;
    }
    const OwnedBitmap* owned = ownedImageFor(image.path);
    if (owned != NULL && owned->bitmap != NULL) {
        drawBitmap(destRect, owned->bitmap, NULL);
    }
}

void SuiPainterWin32::drawImage(const SuiRect& destRect, const SuiImageRef& image,
                                const SuiRect& sourceRect) {
    if (!isActive() || destRect.isEmpty() || sourceRect.isEmpty() ||
        image.isEmpty()) {
        return;
    }
    const std::map<std::string, HBITMAP>::const_iterator rit =
        imageRegistry_.find(image.path);
    if (rit != imageRegistry_.end() && rit->second != NULL) {
        drawBitmap(destRect, rit->second, &sourceRect);
        return;
    }
    const OwnedBitmap* owned = ownedImageFor(image.path);
    if (owned != NULL && owned->bitmap != NULL) {
        drawBitmap(destRect, owned->bitmap, &sourceRect);
    }
}

SuiSize SuiPainterWin32::textExtent(const SuiFont& font, const std::string& text) const {
    if (text.empty()) return SuiSize(0, 0);
    const HFONT hf = fontFor(font);
    if (hf == NULL) return SuiSize(0, 0);
    const std::wstring wideAll = toWide(text);
    int totalW = 0;
    int totalH = 0;
    HDC measureDc = hdc_;
    HDC tmp = NULL;
    int saved = 0;
    HGDIOBJ oldObj = NULL;
    if (measureDc != NULL) {
        saved = SaveDC(measureDc);
        if (saved == 0) return SuiSize(0, 0);
    } else {
        tmp = CreateCompatibleDC(NULL);
        if (tmp == NULL) return SuiSize(0, 0);
        measureDc = tmp;
    }
    oldObj = SelectObject(measureDc, hf);
    std::size_t start = 0;
    while (start <= wideAll.size()) {
        std::size_t end = wideAll.find(L'\n', start);
        if (end == std::wstring::npos) end = wideAll.size();
        std::size_t lineEnd = end;
        if (lineEnd > start && wideAll[lineEnd - 1] == L'\r') --lineEnd;
        const int lineLen = static_cast<int>(lineEnd - start);
        if (lineLen > 0) {
            SIZE size;
            size.cx = 0;
            size.cy = 0;
            GetTextExtentPoint32W(measureDc, wideAll.c_str() + start, lineLen, &size);
            if (size.cx > totalW) totalW = static_cast<int>(size.cx);
            totalH += static_cast<int>(size.cy);
        } else {
            totalH += lineSpacing(font);
        }
        if (end == wideAll.size()) break;
        start = end + 1;
    }
    if (oldObj != NULL) SelectObject(measureDc, oldObj);
    if (saved != 0) RestoreDC(measureDc, saved);
    if (tmp != NULL) DeleteDC(tmp);
    return SuiSize(totalW, totalH);
}

int SuiPainterWin32::fontAscent(const SuiFont& font) const {
    TEXTMETRICW tm;
    if (!textMetricsFor(font, tm)) return font.pixelSize > 0 ? font.pixelSize : kDefaultPixelSize;
    return static_cast<int>(tm.tmAscent);
}

int SuiPainterWin32::fontDescent(const SuiFont& font) const {
    TEXTMETRICW tm;
    if (!textMetricsFor(font, tm)) return 0;
    return static_cast<int>(tm.tmDescent);
}

int SuiPainterWin32::lineSpacing(const SuiFont& font) const {
    TEXTMETRICW tm;
    if (!textMetricsFor(font, tm)) return font.pixelSize > 0 ? font.pixelSize : kDefaultPixelSize;
    return static_cast<int>(tm.tmHeight + tm.tmExternalLeading);
}

SuiSize SuiPainterWin32::imageSize(const SuiImageRef& image) const {
    if (image.isEmpty()) return SuiSize(0, 0);
    const std::map<std::string, HBITMAP>::const_iterator rit =
        imageRegistry_.find(image.path);
    if (rit != imageRegistry_.end() && rit->second != NULL) {
        BITMAP bits;
        if (GetObjectW(rit->second, sizeof(bits), &bits) != 0) {
            return SuiSize(static_cast<int>(bits.bmWidth),
                           static_cast<int>(bits.bmHeight));
        }
        return SuiSize(0, 0);
    }
    const OwnedBitmap* owned = ownedImageFor(image.path);
    if (owned != NULL && owned->bitmap != NULL) {
        return SuiSize(owned->width, owned->height);
    }
    return SuiSize(0, 0);
}

} // namespace UI
} // namespace RobloxPlatform
