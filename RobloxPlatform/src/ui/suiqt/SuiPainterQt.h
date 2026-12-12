// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiPainterQt.h - Qt4 QPainter backend for SuiPainter.
//
//	TODOS: Qt6 port later (agents/otto/qt6-painter-design.md)
// ================================

#ifndef ROBLOX_PLATFORM_UI_SUIQTPAINTERQT_H
#define ROBLOX_PLATFORM_UI_SUIQTPAINTERQT_H

#pragma once

#include <RobloxPlatform/ui/Sui.h>

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include <QtGui/QPixmap>

class QColor;
class QFont;
class QFontMetrics;
class QPainter;
class QPaintDevice;
class QRect;
class QRectF;

namespace RobloxPlatform {
namespace UI {

// Qt4 SuiPainterQt: wraps a host QPainter (never begun/ended here).
class SuiPainterQt : public SuiPainter {
public:
    explicit SuiPainterQt(QPainter* painter);
    explicit SuiPainterQt(QPainter& painter);
    ~SuiPainterQt() override;

    SuiPainterQt(const SuiPainterQt&) = delete;
    SuiPainterQt& operator=(const SuiPainterQt&) = delete;

    QPainter* qtPainter() const { return painter_; }
    bool isActive() const;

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
    static QColor toQColor(const SuiColor& color);
    static QRect toQRect(const SuiRect& rect);
    static QRectF toQRectF(const SuiRect& rect);
    static SuiRect fromQRectF(const QRectF& rect);

    static QFont toQFont(const SuiFont& font);
    QFontMetrics metricsFor(const SuiFont& font) const;
    QPaintDevice* metricsDevice() const;
    const QPixmap& pixmapFor(const std::string& path) const;

    QPainter* painter_;
    mutable std::map<std::string, QPixmap> imageCache_;
    std::vector<SuiRect> clipStack_;
    std::vector<std::size_t> saveClipSizes_;
};

} // namespace UI
} // namespace RobloxPlatform

#endif // ROBLOX_PLATFORM_UI_SUIQTPAINTERQT_H
