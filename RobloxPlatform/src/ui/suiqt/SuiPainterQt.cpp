// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiPainterQt.cpp - Qt4 QPainter backend for SuiPainter.
//
//	TODOS: Qt6 port later (agents/otto/qt6-painter-design.md)
// ================================

#include "SuiPainterQt.h"

#include <QtCore/qmath.h>
#include <QtCore/QPoint>
#include <QtCore/QRect>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtGui/QApplication>
#include <QtGui/QBrush>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPaintDevice>
#include <QtGui/QPen>
#include <QtGui/QPixmap>

namespace {

QString suiToQString(const std::string& text) {
    return QString::fromUtf8(text.c_str(), static_cast<int>(text.size()));
}

int clampBorderWidth(int width) { return width < 1 ? 1 : width; }

}  // namespace

namespace RobloxPlatform {
namespace UI {

SuiPainterQt::SuiPainterQt(QPainter* painter) : painter_(painter) {}

SuiPainterQt::SuiPainterQt(QPainter& painter) : painter_(&painter) {}

SuiPainterQt::~SuiPainterQt() {}

bool SuiPainterQt::isActive() const {
    return painter_ != NULL && painter_->isActive();
}

void SuiPainterQt::clearImageCache() { imageCache_.clear(); }

int SuiPainterQt::cachedImageCount() const {
    return static_cast<int>(imageCache_.size());
}

QColor SuiPainterQt::toQColor(const SuiColor& color) {
    return QColor(static_cast<int>(color.r), static_cast<int>(color.g),
                  static_cast<int>(color.b), static_cast<int>(color.a));
}

QRect SuiPainterQt::toQRect(const SuiRect& rect) {
    return QRect(rect.x, rect.y, rect.width, rect.height);
}

QRectF SuiPainterQt::toQRectF(const SuiRect& rect) {
    return QRectF(static_cast<qreal>(rect.x), static_cast<qreal>(rect.y),
                  static_cast<qreal>(rect.width), static_cast<qreal>(rect.height));
}

SuiRect SuiPainterQt::fromQRectF(const QRectF& rect) {
    const int left = static_cast<int>(qFloor(rect.left()));
    const int top = static_cast<int>(qFloor(rect.top()));
    const int right = static_cast<int>(qCeil(rect.right()));
    const int bottom = static_cast<int>(qCeil(rect.bottom()));
    return SuiRect(left, top, right - left, bottom - top);
}

QFont SuiPainterQt::toQFont(const SuiFont& font) {
    QFont result;
    if (QApplication::instance() != NULL) {
        result = QApplication::font();
    }

    const bool allDefault = font.family.empty() && font.pixelSize == 0 &&
                            font.weight == SuiFontWeight::Normal && !font.italic &&
                            !font.bold;
    if (allDefault) {
        return result;
    }

    if (!font.family.empty()) {
        result.setFamily(suiToQString(font.family));
    }
    if (font.pixelSize > 0) {
        result.setPixelSize(font.pixelSize);
    }

    // CSS 100..900 -> Qt4 0..99.
    int qtWeight = (static_cast<int>(font.weight) * 99) / 900;
    if (qtWeight < 0) qtWeight = 0;
    if (qtWeight > 99) qtWeight = 99;
    if (font.effectiveBold() && qtWeight < static_cast<int>(QFont::Bold)) {
        qtWeight = static_cast<int>(QFont::Bold);
    }
    result.setWeight(qtWeight);
    result.setItalic(font.italic);
    return result;
}

QPaintDevice* SuiPainterQt::metricsDevice() const {
    if (painter_ != NULL && painter_->isActive()) {
        return painter_->device();
    }
    return NULL;
}

QFontMetrics SuiPainterQt::metricsFor(const SuiFont& font) const {
    return QFontMetrics(toQFont(font), metricsDevice());
}

const QPixmap& SuiPainterQt::pixmapFor(const std::string& path) const {
    std::map<std::string, QPixmap>::const_iterator it = imageCache_.find(path);
    if (it != imageCache_.end()) {
        return it->second;
    }
    const QPixmap loaded(suiToQString(path));
    std::pair<std::map<std::string, QPixmap>::iterator, bool> inserted =
        imageCache_.insert(std::make_pair(path, loaded));
    return inserted.first->second;
}

void SuiPainterQt::save() {
    if (!isActive()) return;
    painter_->save();
    saveClipSizes_.push_back(clipStack_.size());
}

void SuiPainterQt::restore() {
    if (!isActive() || saveClipSizes_.empty()) return;
    painter_->restore();
    const std::size_t clipDepth = saveClipSizes_.back();
    saveClipSizes_.pop_back();
    if (clipStack_.size() > clipDepth) {
        clipStack_.resize(clipDepth);
    }
}

void SuiPainterQt::pushClip(const SuiRect& rect) {
    if (!isActive()) return;
    painter_->save();
    painter_->setClipRect(toQRect(rect), Qt::IntersectClip);
    const SuiRect current =
        clipStack_.empty() ? rect : clipStack_.back().intersected(rect);
    clipStack_.push_back(current);
}

void SuiPainterQt::popClip() {
    if (!isActive() || clipStack_.empty()) return;
    clipStack_.pop_back();
    painter_->restore();
}

SuiRect SuiPainterQt::clipRect() const {
    if (!clipStack_.empty()) {
        return clipStack_.back();
    }
    if (painter_ == NULL || !painter_->isActive()) {
        return SuiRect();
    }
    if (painter_->hasClipping()) {
        return fromQRectF(painter_->clipBoundingRect());
    }
    QPaintDevice* device = painter_->device();
    if (device != NULL) {
        return SuiRect(0, 0, device->width(), device->height());
    }
    return SuiRect();
}

void SuiPainterQt::fillRect(const SuiRect& rect, const SuiColor& color) {
    if (!isActive() || rect.isEmpty()) return;
    painter_->fillRect(toQRect(rect), toQColor(color));
}

void SuiPainterQt::fillRoundedRect(const SuiRect& rect, const SuiColor& color,
                                   int radius) {
    if (!isActive() || rect.isEmpty()) return;
    if (radius <= 0) {
        fillRect(rect, color);
        return;
    }
    const qreal halfMin = qMin(static_cast<qreal>(rect.width),
                               static_cast<qreal>(rect.height)) / 2.0;
    const qreal r = qMin(static_cast<qreal>(radius), halfMin);
    QPainterPath path;
    path.addRoundedRect(toQRectF(rect), r, r, Qt::AbsoluteSize);
    painter_->fillPath(path, QBrush(toQColor(color)));
}

void SuiPainterQt::drawBorder(const SuiRect& rect, const SuiColor& color, int width) {
    if (!isActive() || rect.isEmpty()) return;
    const int w = clampBorderWidth(width);
    if (rect.width <= 2 * w || rect.height <= 2 * w) {
        fillRect(rect, color);
        return;
    }
    // Filled ring, not a centred pen stroke.
    QPainterPath ring;
    ring.setFillRule(Qt::OddEvenFill);
    ring.addRect(toQRectF(rect));
    ring.addRect(QRectF(static_cast<qreal>(rect.x + w),
                        static_cast<qreal>(rect.y + w),
                        static_cast<qreal>(rect.width - 2 * w),
                        static_cast<qreal>(rect.height - 2 * w)));
    painter_->fillPath(ring, QBrush(toQColor(color)));
}

void SuiPainterQt::drawRoundedBorder(const SuiRect& rect, const SuiColor& color,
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
    const qreal halfMinOuter = qMin(static_cast<qreal>(rect.width),
                                    static_cast<qreal>(rect.height)) / 2.0;
    const qreal outerR = qMin(static_cast<qreal>(radius), halfMinOuter);
    const QRectF innerRect(static_cast<qreal>(rect.x + w),
                           static_cast<qreal>(rect.y + w),
                           static_cast<qreal>(rect.width - 2 * w),
                           static_cast<qreal>(rect.height - 2 * w));
    qreal innerR = outerR - static_cast<qreal>(w);
    if (innerR < 0.0) innerR = 0.0;
    const qreal halfMinInner =
        qMin(innerRect.width(), innerRect.height()) / 2.0;
    if (innerR > halfMinInner) innerR = halfMinInner;
    QPainterPath ring;
    ring.setFillRule(Qt::OddEvenFill);
    ring.addRoundedRect(toQRectF(rect), outerR, outerR, Qt::AbsoluteSize);
    ring.addRoundedRect(innerRect, innerR, innerR, Qt::AbsoluteSize);
    painter_->fillPath(ring, QBrush(toQColor(color)));
}

void SuiPainterQt::drawLine(const SuiPoint& from, const SuiPoint& to,
                            const SuiColor& color, int width) {
    if (!isActive()) return;
    painter_->save();
    QPen pen(toQColor(color));
    pen.setWidth(clampBorderWidth(width));
    painter_->setPen(pen);
    painter_->drawLine(QPoint(from.x, from.y), QPoint(to.x, to.y));
    painter_->restore();
}

void SuiPainterQt::drawText(const SuiRect& rect, const SuiFont& font,
                            const SuiColor& color, const std::string& text,
                            const SuiTextOptions& options) {
    if (!isActive() || rect.isEmpty() || text.empty()) return;

    const QFont qtFont = toQFont(font);
    QString qtext = suiToQString(text);

    int flags = Qt::AlignVCenter;
    switch (options.align) {
        case SuiTextAlign::Left:
            flags |= Qt::AlignLeft;
            break;
        case SuiTextAlign::HCenter:
            flags |= Qt::AlignHCenter;
            break;
        case SuiTextAlign::Right:
            flags |= Qt::AlignRight;
            break;
        case SuiTextAlign::Justify:
            flags |= Qt::AlignJustify;
            break;
    }
    if (options.wordWrap) {
        flags |= Qt::TextWordWrap;
    } else {
        flags |= Qt::TextSingleLine;
    }

    if (options.elide && !options.wordWrap && rect.width > 0) {
        const QFontMetrics fm(qtFont, metricsDevice());
        qtext = fm.elidedText(qtext, Qt::ElideRight, rect.width, 0);
    }

    painter_->save();
    painter_->setFont(qtFont);
    painter_->setPen(toQColor(color));
    painter_->setBackgroundMode(Qt::TransparentMode);
    // Text clipped to rect intersect current clip.
    painter_->setClipRect(toQRect(rect), Qt::IntersectClip);
    painter_->drawText(toQRect(rect), flags, qtext);
    painter_->restore();
}

void SuiPainterQt::drawImage(const SuiRect& destRect, const SuiImageRef& image) {
    if (!isActive() || destRect.isEmpty() || image.isEmpty()) return;
    const QPixmap& pixmap = pixmapFor(image.path);
    if (pixmap.isNull()) return;
    painter_->drawPixmap(toQRect(destRect), pixmap);
}

void SuiPainterQt::drawImage(const SuiRect& destRect, const SuiImageRef& image,
                             const SuiRect& sourceRect) {
    if (!isActive() || destRect.isEmpty() || sourceRect.isEmpty() ||
        image.isEmpty()) {
        return;
    }
    const QPixmap& pixmap = pixmapFor(image.path);
    if (pixmap.isNull()) return;
    painter_->drawPixmap(toQRectF(destRect), pixmap, toQRectF(sourceRect));
}

SuiSize SuiPainterQt::textExtent(const SuiFont& font,
                                 const std::string& text) const {
    if (text.empty()) return SuiSize(0, 0);
    const QRect bounds = metricsFor(font).boundingRect(suiToQString(text));
    return SuiSize(bounds.width(), bounds.height());
}

int SuiPainterQt::fontAscent(const SuiFont& font) const {
    return metricsFor(font).ascent();
}

int SuiPainterQt::fontDescent(const SuiFont& font) const {
    return metricsFor(font).descent();
}

int SuiPainterQt::lineSpacing(const SuiFont& font) const {
    return metricsFor(font).lineSpacing();
}

SuiSize SuiPainterQt::imageSize(const SuiImageRef& image) const {
    if (image.isEmpty()) return SuiSize(0, 0);
    const QPixmap& pixmap = pixmapFor(image.path);
    if (pixmap.isNull()) return SuiSize(0, 0);
    return SuiSize(pixmap.width(), pixmap.height());
}

} // namespace UI
} // namespace RobloxPlatform
