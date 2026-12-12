// ================================
// 	ROBLOX ENGINE REWRITE
//
//	RibbonIcons.cpp - verbatim old 2016 ribbon PNGs from resources/icons; drawn chunky glyphs only where no old icon exists.
//
//	TODOS: none.
// ================================
#include "app/RibbonIcons.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/qmath.h>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPixmap>
#include <QtGui/QPolygonF>

namespace {

QColor inkColor() { return QColor(0x26, 0x38, 0x4E); } // dark outline #26384E
QColor strongColor() { return QColor(0x2B, 0x6C, 0xB0); } // chunky primary fill #2B6CB0
QColor accentColor() { return QColor(0x3A, 0x6E, 0xA5); } // secondary fill #3A6EA5
QColor accentMidColor() { return QColor(0x7F, 0xA6, 0xCC); } // mid blue face fill
QColor accentLightColor() { return QColor(0xB9, 0xCD, 0xE3); } // pale blue face fill
QColor paperColor() { return QColor(0xF4, 0xF7, 0xFA); } // near-white page fill
QColor slateColor() { return QColor(0x3D, 0x4E, 0x63); } // dark slate stop fill
QColor greyColor() { return QColor(0x5C, 0x6B, 0x7A); } // blue-grey strokes/text
QColor lineGreyColor() { return QColor(0x7E, 0x8F, 0xA3); } // bold page lines
QColor greenColor() { return QColor(0x3E, 0x9B, 0x4F); } // terrain accent #3E9B4F
QColor greenMidColor() { return QColor(0x74, 0xC4, 0x8A); } // terrain mid fill
QColor greenLightColor() { return QColor(0xB9, 0xE3, 0xC4); } // terrain pale fill
QColor flameColor() { return QColor(0xE0, 0x7B, 0x24); } // effects flame fill (warm exception)
QColor flameCoreColor() { return QColor(0xF2, 0xC1, 0x4E); } // effects flame core

QPen outlinePen(qreal width = 2.4) {
    QPen pen(inkColor());
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

QPen strokePen(const QColor& color, qreal width = 3.0) {
    QPen pen(color);
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

void fillPoly(QPainter& p, const QPolygonF& points, const QColor& fill) {
    p.setPen(outlinePen(2.2));
    p.setBrush(fill);
    p.drawPolygon(points);
}

void drawArrowColor(QPainter& p, const QPointF& from, const QPointF& to, const QColor& color) {
    const qreal dx = to.x() - from.x();
    const qreal dy = to.y() - from.y();
    const qreal len = (dx * dx + dy * dy > 0.0) ? qSqrt(dx * dx + dy * dy) : 1.0;
    const QPointF unit(dx / len, dy / len);
    const QPointF perp(-unit.y(), unit.x());
    const qreal headLen = 6.4;
    const qreal headHalf = 3.6;
    p.setPen(strokePen(color, 3.4));
    p.setBrush(Qt::NoBrush);
    p.drawLine(from, to - unit * headLen * 0.7);
    QPolygonF head;
    head << to << (to - unit * headLen + perp * headHalf) << (to - unit * headLen * 0.45) << (to - unit * headLen - perp * headHalf);
    fillPoly(p, head, color);
}

void drawArrow(QPainter& p, const QPointF& from, const QPointF& to) { drawArrowColor(p, from, to, strongColor()); }

void drawPlus(QPainter& p, qreal cx, qreal cy, qreal arm) {
    const qreal t = arm * 0.38;
    QPolygonF plus;
    plus << QPointF(cx - t, cy - arm) << QPointF(cx + t, cy - arm) << QPointF(cx + t, cy - t)
         << QPointF(cx + arm, cy - t) << QPointF(cx + arm, cy + t) << QPointF(cx + t, cy + t)
         << QPointF(cx + t, cy + arm) << QPointF(cx - t, cy + arm) << QPointF(cx - t, cy + t)
         << QPointF(cx - arm, cy + t) << QPointF(cx - arm, cy - t) << QPointF(cx - t, cy - t);
    fillPoly(p, plus, strongColor());
}

void drawIsoCube(QPainter& p, qreal cx, qreal cy, qreal s) {
    const QPointF top(cx, cy - s * 0.52);
    const QPointF right(cx + s * 0.60, cy - s * 0.26);
    const QPointF bottom(cx, cy + s * 0.52);
    const QPointF left(cx - s * 0.60, cy - s * 0.26);
    const QPointF center(cx, cy);
    const QPointF bottomL(cx - s * 0.60, cy + s * 0.26);
    const QPointF bottomR(cx + s * 0.60, cy + s * 0.26);
    QPolygonF topFace;
    topFace << top << right << center << left;
    fillPoly(p, topFace, accentLightColor());
    QPolygonF leftFace;
    leftFace << left << center << bottom << bottomL;
    fillPoly(p, leftFace, accentMidColor());
    QPolygonF rightFace;
    rightFace << center << right << bottomR << bottom;
    fillPoly(p, rightFace, strongColor());
}

void drawPage(QPainter& p, const QRectF& rect, const QColor& fill, int lineCount) {
    p.setPen(outlinePen(2.4));
    p.setBrush(fill);
    p.drawRect(rect);
    p.setPen(strokePen(lineGreyColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < lineCount; ++i) {
        const qreal y = rect.top() + 5.4 + static_cast<qreal>(i) * 4.6;
        p.drawLine(QPointF(rect.left() + 3.0, y), QPointF(rect.right() - 3.0, y));
    }
}

void drawGear(QPainter& p, qreal cx, qreal cy, qreal r, const QColor& fill) {
    p.save();
    p.translate(cx, cy);
    p.setPen(outlinePen(2.2));
    p.setBrush(fill);
    for (int i = 0; i < 8; ++i) {
        p.save();
        p.rotate(static_cast<qreal>(i) * 45.0);
        p.drawRect(QRectF(-r * 0.22, -r * 1.18, r * 0.44, r * 0.52));
        p.restore();
    }
    p.drawEllipse(QRectF(-r, -r, 2.0 * r, 2.0 * r));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(-r * 0.42, -r * 0.42, r * 0.84, r * 0.84));
    p.restore();
}

void drawPerson(QPainter& p, qreal cx, qreal headY, qreal s, const QColor& fill) {
    p.setPen(outlinePen(2.2));
    p.setBrush(fill);
    p.drawEllipse(QRectF(cx - s * 0.34, headY, s * 0.68, s * 0.68));
    QPolygonF shoulders;
    shoulders << QPointF(cx - s * 0.62, headY + s * 1.55) << QPointF(cx - s * 0.34, headY + s * 0.85)
              << QPointF(cx + s * 0.34, headY + s * 0.85) << QPointF(cx + s * 0.62, headY + s * 1.55);
    fillPoly(p, shoulders, fill);
}

void drawGauge(QPainter& p, qreal cx, qreal cy, qreal r, qreal needleDx, qreal needleDy, const QColor& arc) {
    const qreal pi = 3.14159265358979;
    p.setPen(strokePen(arc, 3.6));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(cx - r, cy - r, 2.0 * r, 2.0 * r), 180 * 16, 180 * 16);
    p.setPen(strokePen(slateColor(), 2.4));
    const qreal angles[5] = {180.0, 135.0, 90.0, 45.0, 0.0};
    for (int i = 0; i < 5; ++i) {
        const qreal rad = angles[i] * pi / 180.0;
        const qreal c = qCos(rad);
        const qreal s = qSin(rad);
        p.drawLine(QPointF(cx + c * (r - 3.2), cy - s * (r - 3.2)), QPointF(cx + c * r, cy - s * r));
    }
    p.setPen(strokePen(slateColor(), 3.2));
    p.drawLine(QPointF(cx, cy), QPointF(cx + needleDx * r * 0.72, cy + needleDy * r * 0.72));
    p.setPen(outlinePen(2.0));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(cx - 1.9, cy - 1.9, 3.8, 3.8));
}

void drawSelect(QPainter& p) {
    QPolygonF cursor;
    cursor << QPointF(7.0, 3.5) << QPointF(24.2, 17.6) << QPointF(16.6, 18.9) << QPointF(20.2, 27.6)
           << QPointF(16.0, 29.4) << QPointF(12.2, 20.3) << QPointF(8.8, 24.7);
    fillPoly(p, cursor, paperColor());
    QPolygonF tail;
    tail << QPointF(12.2, 20.3) << QPointF(16.0, 29.4) << QPointF(20.2, 27.6) << QPointF(17.4, 20.4);
    fillPoly(p, tail, strongColor());
}

void drawMove(QPainter& p) {
    drawArrow(p, QPointF(16.0, 13.0), QPointF(16.0, 3.8));
    drawArrow(p, QPointF(16.0, 19.0), QPointF(16.0, 28.2));
    drawArrow(p, QPointF(13.0, 16.0), QPointF(3.8, 16.0));
    drawArrow(p, QPointF(19.0, 16.0), QPointF(28.2, 16.0));
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawRect(QRectF(12.8, 12.8, 6.4, 6.4));
}

void drawScale(QPainter& p) {
    drawArrow(p, QPointF(11.2, 11.2), QPointF(3.8, 3.8));
    drawArrow(p, QPointF(20.8, 11.2), QPointF(28.2, 3.8));
    drawArrow(p, QPointF(11.2, 20.8), QPointF(3.8, 28.2));
    drawArrow(p, QPointF(20.8, 20.8), QPointF(28.2, 28.2));
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawRect(QRectF(11.2, 11.2, 9.6, 9.6));
}

void drawRotate(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.8));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(5.0, 5.0, 22.0, 22.0), 55 * 16, 305 * 16);
    QPolygonF head;
    head << QPointF(26.4, 10.9) << QPointF(23.2, 17.3) << QPointF(29.9, 17.6);
    fillPoly(p, head, strongColor());
}

void drawToolbox(QPainter& p) {
    p.setPen(strokePen(inkColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    QPolygonF handle;
    handle << QPointF(11.0, 12.2) << QPointF(11.0, 6.2) << QPointF(21.0, 6.2) << QPointF(21.0, 12.2);
    p.drawPolyline(handle);
    p.setPen(outlinePen(2.4));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(4.2, 12.0, 23.6, 15.6));
    p.setBrush(strongColor());
    p.drawRect(QRectF(4.2, 12.0, 23.6, 5.2));
    p.setBrush(paperColor());
    p.drawRect(QRectF(13.8, 15.2, 4.6, 4.4));
}

void drawPart(QPainter& p) { drawIsoCube(p, 16.0, 16.0, 17.0); }

void drawMaterial(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawEllipse(QRectF(5.5, 3.5, 21.0, 21.0));
    p.setPen(strokePen(strongColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(5.5, 12.8, 21.0, 5.2));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(10.0, 7.8, 5.2, 3.6));
    p.setPen(strokePen(strongColor(), 3.0));
    p.drawLine(QPointF(7.5, 26.8), QPointF(16.0, 29.8));
    p.drawLine(QPointF(16.0, 29.8), QPointF(24.5, 26.8));
}

void drawColor(QPainter& p) {
    QPainterPath drop;
    drop.moveTo(16.0, 3.5);
    drop.cubicTo(20.4, 10.8, 24.4, 15.6, 24.4, 20.4);
    drop.cubicTo(24.4, 25.2, 20.8, 28.2, 16.0, 28.2);
    drop.cubicTo(11.2, 28.2, 7.6, 25.2, 7.6, 20.4);
    drop.cubicTo(7.6, 15.6, 11.6, 10.8, 16.0, 3.5);
    p.setPen(outlinePen(2.4));
    p.setBrush(strongColor());
    p.drawPath(drop);
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(12.0, 19.2, 3.2, 4.6));
}

void drawNodeHub(QPainter& p, bool linked) {
    const QPointF center(16.0, 17.5);
    const QPointF nodes[3] = {QPointF(16.0, 6.8), QPointF(6.8, 23.8), QPointF(25.2, 23.8)};
    if (linked) {
        p.setPen(strokePen(strongColor(), 3.4));
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 3; ++i) {
            p.drawLine(center, nodes[i]);
        }
    }
    for (int i = 0; i < 3; ++i) {
        p.setPen(outlinePen(2.4));
        p.setBrush(paperColor());
        p.drawEllipse(QRectF(nodes[i].x() - 3.4, nodes[i].y() - 3.4, 6.8, 6.8));
    }
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(center.x() - 3.8, center.y() - 3.8, 7.6, 7.6));
}

void drawGroup(QPainter& p) { drawNodeHub(p, true); }

void drawUngroup(QPainter& p) {
    drawNodeHub(p, false);
    p.setPen(strokePen(slateColor(), 3.0));
    p.drawLine(QPointF(13.2, 10.8), QPointF(18.8, 16.2));
    p.drawLine(QPointF(18.8, 10.8), QPointF(13.2, 16.2));
}

void drawAnchor(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(7.0, 13.0, 18.0, 14.5), 180 * 16, 180 * 16);
    p.drawLine(QPointF(16.0, 9.5), QPointF(16.0, 26.2));
    p.drawLine(QPointF(9.8, 13.8), QPointF(22.2, 13.8));
    p.setPen(strokePen(strongColor(), 2.8));
    p.drawEllipse(QRectF(13.2, 3.6, 5.6, 5.6));
    QPolygonF leftFluke;
    leftFluke << QPointF(6.2, 17.8) << QPointF(6.2, 23.4) << QPointF(11.6, 21.2);
    fillPoly(p, leftFluke, strongColor());
    QPolygonF rightFluke;
    rightFluke << QPointF(25.8, 17.8) << QPointF(25.8, 23.4) << QPointF(20.4, 21.2);
    fillPoly(p, rightFluke, strongColor());
}

void drawPlay(QPainter& p) {
    QPolygonF tri;
    tri << QPointF(10.0, 6.0) << QPointF(10.0, 26.0) << QPointF(26.2, 16.0);
    fillPoly(p, tri, strongColor());
}

void drawStop(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(8.0, 8.0, 16.0, 16.0));
}

void drawPaste(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(paperColor());
    p.drawRect(QRectF(8.0, 5.5, 16.0, 22.0));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(12.4, 3.2, 7.2, 4.6));
    p.setPen(strokePen(lineGreyColor(), 2.4));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(11.4, 13.2), QPointF(20.6, 13.2));
    p.drawLine(QPointF(11.4, 17.8), QPointF(20.6, 17.8));
    p.drawLine(QPointF(11.4, 22.4), QPointF(18.4, 22.4));
}

void drawCopy(QPainter& p) {
    drawPage(p, QRectF(11.0, 4.5, 15.0, 19.0), accentLightColor(), 0);
    drawPage(p, QRectF(6.0, 9.0, 15.0, 19.0), paperColor(), 3);
}

void drawCut(QPainter& p) {
    p.setPen(strokePen(inkColor(), 4.4));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(9.2, 11.2), QPointF(25.6, 23.6));
    p.drawLine(QPointF(9.2, 20.8), QPointF(25.6, 8.4));
    p.setPen(strokePen(strongColor(), 2.6));
    p.drawLine(QPointF(9.2, 11.2), QPointF(25.6, 23.6));
    p.drawLine(QPointF(9.2, 20.8), QPointF(25.6, 8.4));
    p.setPen(outlinePen(2.4));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(3.4, 5.4, 6.8, 6.8));
    p.drawEllipse(QRectF(3.4, 19.8, 6.8, 6.8));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(14.5, 14.5, 3.2, 3.2));
}

void drawDuplicate(QPainter& p) {
    drawPage(p, QRectF(10.0, 4.0, 14.5, 17.5), accentLightColor(), 0);
    drawPage(p, QRectF(5.5, 8.5, 14.5, 17.5), paperColor(), 2);
    p.setPen(outlinePen(2.4));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(19.0, 19.0, 10.0, 10.0));
    p.setPen(strokePen(paperColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(24.0, 21.0), QPointF(24.0, 27.0));
    p.drawLine(QPointF(21.0, 24.0), QPointF(27.0, 24.0));
}

void drawGenerate(QPainter& p) {
    QPolygonF ridge;
    ridge << QPointF(4.0, 26.5) << QPointF(12.0, 10.0) << QPointF(16.5, 17.5) << QPointF(20.0, 13.0) << QPointF(28.0, 26.5);
    fillPoly(p, ridge, accentLightColor());
    QPolygonF peak;
    peak << QPointF(12.0, 10.0) << QPointF(14.6, 14.2) << QPointF(12.0, 16.4) << QPointF(9.6, 14.0);
    fillPoly(p, peak, paperColor());
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(21.5, 4.5, 5.2, 5.2));
}

void drawAdd(QPainter& p) {
    p.setPen(outlinePen(2.6));
    p.setBrush(accentLightColor());
    p.drawRect(QRectF(6.0, 6.0, 20.0, 20.0));
    drawPlus(p, 16.0, 16.0, 6.2);
}

void drawPaint(QPainter& p) {
    p.setPen(strokePen(inkColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(9.5, 4.5, 13.0, 10.0), 180 * 16, 180 * 16);
    QPolygonF bucket;
    bucket << QPointF(7.5, 13.0) << QPointF(24.5, 13.0) << QPointF(22.3, 26.0) << QPointF(9.7, 26.0);
    fillPoly(p, bucket, accentMidColor());
    p.setPen(strokePen(inkColor(), 3.2));
    p.drawLine(QPointF(6.6, 13.0), QPointF(25.4, 13.0));
    QPolygonF drip;
    drip << QPointF(13.0, 24.6) << QPointF(14.8, 27.2) << QPointF(11.2, 27.2);
    fillPoly(p, drip, strongColor());
    p.setPen(outlinePen(1.8));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(11.4, 26.4, 3.2, 3.2));
}

void drawMound(QPainter& p, qreal peakY) {
    QPolygonF mound;
    mound << QPointF(4.5, 26.5) << QPointF(12.0, peakY) << QPointF(19.5, peakY) << QPointF(27.5, 26.5);
    fillPoly(p, mound, greenLightColor());
    p.setPen(strokePen(greyColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(3.5, 26.5), QPointF(28.5, 26.5));
}

void drawGrow(QPainter& p) {
    drawMound(p, 14.5);
    drawArrowColor(p, QPointF(23.0, 19.5), QPointF(23.0, 8.5), greenColor());
}

void drawErode(QPainter& p) {
    drawMound(p, 18.0);
    drawArrowColor(p, QPointF(23.0, 8.5), QPointF(23.0, 16.8), greenColor());
    p.setPen(outlinePen(2.0));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(7.0, 8.0, 2.8, 2.8));
    p.drawRect(QRectF(11.5, 12.5, 2.5, 2.5));
}

void drawSmooth(QPainter& p) {
    QPolygonF hill;
    hill << QPointF(4.0, 26.5) << QPointF(4.0, 21.0) << QPointF(9.0, 13.5) << QPointF(14.5, 16.5)
         << QPointF(20.0, 12.5) << QPointF(24.5, 17.0) << QPointF(28.0, 16.0) << QPointF(28.0, 26.5);
    fillPoly(p, hill, greenLightColor());
    p.setPen(strokePen(greenColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    QPolygonF crest;
    crest << QPointF(4.0, 21.0) << QPointF(9.0, 13.5) << QPointF(14.5, 16.5) << QPointF(20.0, 12.5)
          << QPointF(24.5, 17.0) << QPointF(28.0, 16.0);
    p.drawPolyline(crest);
    p.setPen(strokePen(greyColor(), 2.8));
    p.drawLine(QPointF(3.5, 26.5), QPointF(28.5, 26.5));
}

void drawJoin(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(4.0, 11.0, 13.0, 10.0));
    p.drawEllipse(QRectF(15.0, 11.0, 13.0, 10.0));
    p.setPen(outlinePen(2.0));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(14.4, 14.4, 3.2, 3.2));
}

void drawCollisions(QPainter& p) {
    drawArrow(p, QPointF(16.0, 3.8), QPointF(16.0, 8.8));
    drawArrow(p, QPointF(16.0, 28.2), QPointF(16.0, 23.2));
    drawArrow(p, QPointF(3.8, 16.0), QPointF(8.8, 16.0));
    drawArrow(p, QPointF(28.2, 16.0), QPointF(23.2, 16.0));
    drawIsoCube(p, 16.0, 16.0, 10.0);
}

void drawTransform(QPainter& p) {
    drawArrow(p, QPointF(11.2, 16.0), QPointF(3.8, 16.0));
    drawArrow(p, QPointF(20.8, 16.0), QPointF(28.2, 16.0));
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawRect(QRectF(11.2, 11.2, 9.6, 9.6));
}

void drawLock(QPainter& p) {
    p.setPen(strokePen(inkColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(11.5, 5.0, 9.0, 10.0), 180 * 16, 180 * 16);
    p.setPen(outlinePen(2.4));
    p.setBrush(strongColor());
    p.drawRect(QRectF(8.5, 14.0, 15.0, 13.0));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(14.6, 18.4, 2.8, 2.8));
    p.setPen(strokePen(paperColor(), 2.6));
    p.drawLine(QPointF(16.0, 20.6), QPointF(16.0, 23.6));
}

void drawSurface(QPainter& p) {
    QPolygonF body;
    body << QPointF(4.0, 13.0) << QPointF(9.0, 10.0) << QPointF(14.0, 13.5) << QPointF(19.0, 10.5)
         << QPointF(24.0, 13.0) << QPointF(28.0, 11.5) << QPointF(28.0, 27.0) << QPointF(4.0, 27.0);
    fillPoly(p, body, greenLightColor());
    p.setPen(strokePen(greenColor(), 3.2));
    p.setBrush(Qt::NoBrush);
    QPolygonF crest;
    crest << QPointF(4.0, 13.0) << QPointF(9.0, 10.0) << QPointF(14.0, 13.5) << QPointF(19.0, 10.5)
          << QPointF(24.0, 13.0) << QPointF(28.0, 11.5);
    p.drawPolyline(crest);
    p.setPen(Qt::NoPen);
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(10.5, 19.5, 3.0, 3.0));
    p.drawEllipse(QRectF(19.5, 22.0, 3.0, 3.0));
}

void drawUnion(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenMidColor());
    p.drawEllipse(QRectF(4.5, 9.0, 14.0, 14.0));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(13.5, 9.0, 14.0, 14.0));
}

void drawNegate(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(4.5, 9.0, 14.0, 14.0));
    p.setPen(strokePen(greenColor(), 2.4));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(13.5, 9.0, 14.0, 14.0));
}

void drawSeparate(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenLightColor());
    p.drawRect(QRectF(4.0, 10.0, 10.0, 12.0));
    p.setBrush(greenColor());
    p.drawRect(QRectF(18.0, 10.0, 10.0, 12.0));
    QPolygonF leftTip;
    leftTip << QPointF(12.8, 13.2) << QPointF(15.2, 10.8) << QPointF(15.2, 15.6);
    fillPoly(p, leftTip, slateColor());
    QPolygonF rightTip;
    rightTip << QPointF(19.2, 13.2) << QPointF(16.8, 10.8) << QPointF(16.8, 15.6);
    fillPoly(p, rightTip, slateColor());
}

void drawEffects(QPainter& p) {
    QPainterPath flame;
    flame.moveTo(16.0, 3.5);
    flame.cubicTo(19.0, 9.0, 25.0, 13.0, 25.0, 20.0);
    flame.cubicTo(25.0, 25.5, 21.0, 28.5, 16.0, 28.5);
    flame.cubicTo(11.0, 28.5, 7.0, 25.5, 7.0, 20.0);
    flame.cubicTo(7.0, 15.0, 10.5, 12.0, 12.0, 9.0);
    flame.cubicTo(12.5, 12.0, 14.0, 13.0, 15.0, 13.5);
    flame.cubicTo(14.5, 9.0, 15.0, 6.0, 16.0, 3.5);
    p.setPen(outlinePen(2.4));
    p.setBrush(flameColor());
    p.drawPath(flame);
    QPainterPath core;
    core.moveTo(16.0, 14.0);
    core.cubicTo(19.0, 18.0, 20.0, 20.5, 20.0, 22.5);
    core.cubicTo(20.0, 25.0, 18.5, 26.5, 16.0, 26.5);
    core.cubicTo(13.5, 26.5, 12.0, 25.0, 12.0, 22.5);
    core.cubicTo(12.0, 20.0, 14.0, 17.0, 16.0, 14.0);
    p.setPen(Qt::NoPen);
    p.setBrush(flameCoreColor());
    p.drawPath(core);
}

void drawSpawn(QPainter& p) {
    const qreal pi = 3.14159265358979;
    QPolygonF star;
    for (int i = 0; i < 16; ++i) {
        const qreal rad = (static_cast<qreal>(i) * 22.5 - 90.0) * pi / 180.0;
        const qreal radLen = (i % 2 == 0) ? 12.5 : 5.6;
        star << QPointF(16.0 + qCos(rad) * radLen, 16.0 + qSin(rad) * radLen);
    }
    fillPoly(p, star, strongColor());
    p.setPen(outlinePen(1.8));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(13.8, 13.8, 4.4, 4.4));
}

void drawAdvanced(QPainter& p) {
    QPolygonF hex;
    hex << QPointF(16.0, 5.0) << QPointF(25.5, 10.5) << QPointF(25.5, 21.5) << QPointF(16.0, 27.0)
        << QPointF(6.5, 21.5) << QPointF(6.5, 10.5);
    fillPoly(p, hex, accentLightColor());
    QPolygonF feather;
    feather << QPointF(11.0, 21.5) << QPointF(13.0, 13.5) << QPointF(21.0, 11.0) << QPointF(20.0, 19.0) << QPointF(14.0, 22.0);
    fillPoly(p, feather, strongColor());
    p.setPen(strokePen(paperColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(12.0, 20.5), QPointF(19.5, 13.5));
    p.drawLine(QPointF(14.5, 16.0), QPointF(17.8, 15.6));
    p.drawLine(QPointF(16.2, 18.2), QPointF(19.4, 17.8));
}

void drawModel(QPainter& p) {
    drawArrow(p, QPointF(19.0, 12.5), QPointF(27.5, 4.5));
    drawIsoCube(p, 13.0, 17.5, 11.5);
}

void drawService(QPainter& p) { drawGear(p, 16.0, 16.0, 10.5, accentMidColor()); }

void drawScript(QPainter& p) {
    drawPage(p, QRectF(7.5, 3.5, 15.0, 24.0), paperColor(), 3);
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(17.5, 17.5, 10.0, 10.0));
    p.setPen(strokePen(paperColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(20.2, 25.0), QPointF(25.0, 20.2));
    QPolygonF tip;
    tip << QPointF(20.2, 25.0) << QPointF(21.8, 25.4) << QPointF(19.8, 25.8);
    fillPoly(p, tip, paperColor());
}

void drawLocalScript(QPainter& p) {
    drawPage(p, QRectF(7.5, 3.5, 15.0, 24.0), paperColor(), 2);
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(17.5, 17.5, 10.0, 10.0));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(21.1, 19.9, 2.8, 2.8));
    QPolygonF shoulders;
    shoulders << QPointF(19.8, 25.6) << QPointF(21.2, 23.0) << QPointF(23.8, 23.0) << QPointF(25.2, 25.6);
    p.drawPolygon(shoulders);
}

void drawModuleScript(QPainter& p) {
    drawPage(p, QRectF(7.5, 3.5, 15.0, 24.0), paperColor(), 2);
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(17.5, 17.5, 10.0, 10.0));
    drawIsoCube(p, 22.5, 22.8, 4.4);
}

void drawGenerator(QPainter& p) {
    QPolygonF ridge;
    ridge << QPointF(4.0, 26.0) << QPointF(12.0, 11.0) << QPointF(16.0, 18.0) << QPointF(20.0, 13.0) << QPointF(28.0, 26.0);
    fillPoly(p, ridge, greenLightColor());
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(20.5, 3.5, 8.0, 8.0));
    p.setPen(strokePen(paperColor(), 2.6));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(24.5, 5.4), QPointF(24.5, 9.6));
    p.drawLine(QPointF(22.4, 7.5), QPointF(26.6, 7.5));
}

void drawBlockStack(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenLightColor());
    p.drawRect(QRectF(4.5, 16.0, 10.0, 10.0));
    p.setBrush(greenColor());
    p.drawRect(QRectF(15.5, 16.0, 10.0, 10.0));
    p.setBrush(greenMidColor());
    p.drawRect(QRectF(10.0, 5.5, 10.0, 10.0));
}

void drawPlusBadge(QPainter& p, qreal cx, qreal cy, const QColor& badge) {
    p.setPen(outlinePen(2.2));
    p.setBrush(badge);
    p.drawEllipse(QRectF(cx - 4.5, cy - 4.5, 9.0, 9.0));
    p.setPen(strokePen(paperColor(), 2.6));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(cx, cy - 2.4), QPointF(cx, cy + 2.4));
    p.drawLine(QPointF(cx - 2.4, cy), QPointF(cx + 2.4, cy));
}

void drawBuilder(QPainter& p) {
    drawBlockStack(p);
    drawPlusBadge(p, 24.5, 24.5, strongColor());
}

void drawRemover(QPainter& p) {
    drawBlockStack(p);
    p.setPen(outlinePen(2.2));
    p.setBrush(slateColor());
    p.drawEllipse(QRectF(20.0, 20.0, 9.0, 9.0));
    p.setPen(strokePen(paperColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(22.2, 24.5), QPointF(26.8, 24.5));
}

void drawElevation(QPainter& p) {
    QPolygonF steps;
    steps << QPointF(4.0, 27.0) << QPointF(4.0, 21.0) << QPointF(11.0, 21.0) << QPointF(11.0, 15.5)
          << QPointF(18.0, 15.5) << QPointF(18.0, 10.0) << QPointF(25.0, 10.0) << QPointF(25.0, 27.0);
    fillPoly(p, steps, greenLightColor());
    p.setPen(strokePen(greenColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(3.5, 27.0), QPointF(28.5, 27.0));
}

void drawBrush(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenColor());
    p.drawRect(QRectF(5.0, 4.5, 17.0, 5.5));
    p.setPen(strokePen(inkColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(13.5, 10.0), QPointF(13.5, 16.5));
    p.drawLine(QPointF(13.5, 16.5), QPointF(21.5, 16.5));
    p.setPen(strokePen(slateColor(), 4.4));
    p.drawLine(QPointF(21.5, 16.5), QPointF(26.5, 23.0));
    p.setPen(outlinePen(2.0));
    p.setBrush(slateColor());
    p.drawEllipse(QRectF(24.8, 21.8, 3.6, 3.6));
    p.setPen(Qt::NoPen);
    p.setBrush(greenMidColor());
    p.drawRect(QRectF(5.0, 12.8, 17.0, 2.8));
}

void drawCrater(QPainter& p) {
    QPolygonF ground;
    ground << QPointF(4.0, 17.0) << QPointF(10.0, 17.0) << QPointF(13.0, 21.5) << QPointF(19.0, 21.5)
           << QPointF(22.0, 17.0) << QPointF(28.0, 17.0) << QPointF(28.0, 27.0) << QPointF(4.0, 27.0);
    fillPoly(p, ground, greenLightColor());
    p.setPen(outlinePen(1.8));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(14.5, 8.5, 3.0, 3.0));
    p.drawEllipse(QRectF(20.5, 12.5, 2.4, 2.4));
}

void drawRoads(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenLightColor());
    p.drawRect(QRectF(4.0, 4.0, 24.0, 24.0));
    p.setPen(Qt::NoPen);
    p.setBrush(slateColor());
    p.drawRect(QRectF(13.0, 4.0, 6.0, 24.0));
    p.drawRect(QRectF(4.0, 13.0, 24.0, 6.0));
    p.setPen(strokePen(paperColor(), 2.2));
    p.drawLine(QPointF(16.0, 6.5), QPointF(16.0, 10.0));
    p.drawLine(QPointF(16.0, 22.0), QPointF(16.0, 25.5));
    p.drawLine(QPointF(6.5, 16.0), QPointF(10.0, 16.0));
    p.drawLine(QPointF(22.0, 16.0), QPointF(25.5, 16.0));
}

void drawMaterialBrush(QPainter& p) {
    QPolygonF handle;
    handle << QPointF(6.5, 22.5) << QPointF(18.5, 10.5) << QPointF(21.5, 13.5) << QPointF(9.5, 25.5);
    fillPoly(p, handle, accentMidColor());
    QPolygonF ferrule;
    ferrule << QPointF(18.5, 10.5) << QPointF(21.5, 13.5) << QPointF(24.0, 11.0) << QPointF(21.0, 8.0);
    fillPoly(p, ferrule, slateColor());
    QPolygonF bristles;
    bristles << QPointF(21.0, 8.0) << QPointF(24.0, 11.0) << QPointF(27.5, 10.5) << QPointF(24.0, 6.5);
    fillPoly(p, bristles, greenColor());
}

void drawStamper(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(13.0, 4.5, 6.0, 4.5));
    p.setBrush(slateColor());
    p.drawRect(QRectF(14.8, 8.5, 2.4, 6.0));
    p.setBrush(greenMidColor());
    p.drawRect(QRectF(7.0, 14.5, 18.0, 5.0));
    QPolygonF impression;
    impression << QPointF(10.5, 23.5) << QPointF(21.5, 23.5) << QPointF(20.0, 28.0) << QPointF(12.0, 28.0);
    fillPoly(p, impression, greenLightColor());
}

void drawFloodFill(QPainter& p) {
    QPolygonF bucket;
    bucket << QPointF(8.0, 5.0) << QPointF(20.0, 5.0) << QPointF(18.6, 15.0) << QPointF(9.4, 15.0);
    fillPoly(p, bucket, greenMidColor());
    p.setPen(strokePen(inkColor(), 3.0));
    p.drawLine(QPointF(7.2, 5.0), QPointF(20.8, 5.0));
    p.setPen(outlinePen(1.8));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(12.6, 16.2, 2.8, 2.8));
    p.setPen(strokePen(greenColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    QPolygonF wave1;
    wave1 << QPointF(5.0, 22.5) << QPointF(9.0, 20.0) << QPointF(13.0, 22.5) << QPointF(17.0, 20.0) << QPointF(21.0, 22.5) << QPointF(25.0, 20.0) << QPointF(27.5, 21.5);
    p.drawPolyline(wave1);
    QPolygonF wave2;
    wave2 << QPointF(7.0, 27.0) << QPointF(11.0, 24.8) << QPointF(15.0, 27.0) << QPointF(19.0, 24.8) << QPointF(23.0, 27.0);
    p.drawPolyline(wave2);
}

void drawConvertToSmooth(QPainter& p) {
    p.setPen(strokePen(slateColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    QPolygonF jagged;
    jagged << QPointF(3.5, 20.0) << QPointF(7.0, 12.0) << QPointF(10.5, 21.0) << QPointF(13.5, 13.0);
    p.drawPolyline(jagged);
    drawArrowColor(p, QPointF(15.0, 16.5), QPointF(19.5, 16.5), greenColor());
    p.setPen(strokePen(greenColor(), 3.2));
    QPolygonF wave;
    wave << QPointF(20.5, 16.0) << QPointF(23.5, 11.0) << QPointF(26.0, 16.0) << QPointF(28.5, 13.0);
    p.drawPolyline(wave);
}

void drawRunScript(QPainter& p) {
    drawPage(p, QRectF(6.0, 5.0, 14.0, 22.0), paperColor(), 2);
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(17.5, 17.5, 9.5, 9.5));
    QPolygonF tri;
    tri << QPointF(20.6, 19.4) << QPointF(20.6, 25.2) << QPointF(25.2, 22.3);
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawPolygon(tri);
}

void drawPause(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(strongColor());
    p.drawRect(QRectF(9.5, 6.0, 4.6, 20.0));
    p.drawRect(QRectF(17.9, 6.0, 4.6, 20.0));
}

void drawPairDevice(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(7.5, 4.0, 12.0, 24.0));
    p.setBrush(paperColor());
    p.drawRect(QRectF(9.8, 7.5, 7.4, 14.0));
    p.drawEllipse(QRectF(14.7, 23.8, 2.6, 2.6));
    drawPlusBadge(p, 22.5, 22.5, strongColor());
}

void drawStartServers(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(6.0, 6.0, 20.0, 9.0));
    p.drawRect(QRectF(6.0, 17.5, 20.0, 9.0));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(8.6, 9.3, 2.4, 2.4));
    p.drawEllipse(QRectF(8.6, 20.8, 2.4, 2.4));
    p.setBrush(greenColor());
    p.drawEllipse(QRectF(22.4, 9.3, 2.2, 2.2));
    p.setPen(strokePen(paperColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(14.0, 10.5), QPointF(20.5, 10.5));
    p.drawLine(QPointF(14.0, 22.0), QPointF(20.5, 22.0));
}

void drawCleanup(QPainter& p) {
    p.setPen(strokePen(inkColor(), 5.6));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(8.0, 8.0), QPointF(24.0, 24.0));
    p.drawLine(QPointF(24.0, 8.0), QPointF(8.0, 24.0));
    p.setPen(strokePen(slateColor(), 3.4));
    p.drawLine(QPointF(8.0, 8.0), QPointF(24.0, 24.0));
    p.drawLine(QPointF(24.0, 8.0), QPointF(8.0, 24.0));
}

void drawChooseDevice(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(5.0, 5.0, 22.0, 15.0));
    p.setBrush(paperColor());
    p.drawRect(QRectF(7.4, 7.4, 17.2, 10.2));
    p.setPen(strokePen(slateColor(), 3.4));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(16.0, 20.0), QPointF(16.0, 24.2));
    p.drawLine(QPointF(10.0, 25.4), QPointF(22.0, 25.4));
    QPolygonF cursor;
    cursor << QPointF(19.5, 14.0) << QPointF(24.5, 19.0) << QPointF(21.8, 19.6) << QPointF(22.8, 22.4)
           << QPointF(20.9, 23.0) << QPointF(19.9, 20.2) << QPointF(18.6, 21.4);
    fillPoly(p, cursor, paperColor());
}

void drawMute(QPainter& p) {
    QPolygonF speaker;
    speaker << QPointF(5.0, 13.0) << QPointF(10.0, 13.0) << QPointF(16.0, 8.0) << QPointF(16.0, 24.0)
            << QPointF(10.0, 19.0) << QPointF(5.0, 19.0);
    fillPoly(p, speaker, strongColor());
    p.setPen(strokePen(slateColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(19.5, 12.5), QPointF(26.5, 19.5));
    p.drawLine(QPointF(26.5, 12.5), QPointF(19.5, 19.5));
}

void drawExplorer(QPainter& p) {
    p.setPen(Qt::NoPen);
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(7.2, 8.2, 2.8, 2.8));
    p.drawEllipse(QRectF(7.2, 14.7, 2.8, 2.8));
    p.drawEllipse(QRectF(7.2, 21.2, 2.8, 2.8));
    p.setPen(strokePen(slateColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(13.0, 9.6), QPointF(26.5, 9.6));
    p.drawLine(QPointF(13.0, 16.1), QPointF(26.5, 16.1));
    p.drawLine(QPointF(13.0, 22.6), QPointF(22.0, 22.6));
}

void drawProperties(QPainter& p) {
    p.setPen(strokePen(slateColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(5.0, 9.5), QPointF(27.0, 9.5));
    p.drawLine(QPointF(5.0, 16.0), QPointF(27.0, 16.0));
    p.drawLine(QPointF(5.0, 22.5), QPointF(27.0, 22.5));
    p.setPen(outlinePen(2.2));
    p.setBrush(strongColor());
    p.drawRect(QRectF(9.0, 7.0, 5.0, 5.0));
    p.drawRect(QRectF(18.0, 13.5, 5.0, 5.0));
    p.drawRect(QRectF(13.0, 20.0, 5.0, 5.0));
}

void drawStartPage(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawRect(QRectF(8.5, 14.0, 15.0, 13.0));
    QPolygonF roof;
    roof << QPointF(5.0, 15.5) << QPointF(16.0, 5.5) << QPointF(27.0, 15.5) << QPointF(23.5, 15.5)
         << QPointF(16.0, 9.8) << QPointF(8.5, 15.5);
    fillPoly(p, roof, strongColor());
    p.setPen(outlinePen(2.0));
    p.setBrush(slateColor());
    p.drawRect(QRectF(13.8, 20.0, 4.6, 7.0));
}

void drawGameExplorer(QPainter& p) {
    QPolygonF map;
    map << QPointF(4.0, 9.0) << QPointF(11.0, 6.0) << QPointF(18.0, 9.0) << QPointF(25.0, 6.0)
        << QPointF(28.0, 7.5) << QPointF(28.0, 23.0) << QPointF(21.0, 26.0) << QPointF(14.0, 23.0)
        << QPointF(7.0, 26.0) << QPointF(4.0, 24.5);
    fillPoly(p, map, accentLightColor());
    p.setPen(strokePen(slateColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(11.0, 7.0), QPointF(11.0, 25.0));
    p.drawLine(QPointF(18.0, 9.5), QPointF(18.0, 22.5));
    p.drawLine(QPointF(25.0, 7.0), QPointF(25.0, 25.0));
    p.setPen(outlinePen(1.8));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(14.2, 11.5, 4.2, 4.2));
    QPolygonF pinTip;
    pinTip << QPointF(16.3, 17.5) << QPointF(18.2, 15.4) << QPointF(14.4, 15.4);
    fillPoly(p, pinTip, strongColor());
}

void drawPromptMarks(QPainter& p, qreal x, qreal y) {
    p.setPen(strokePen(paperColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    QPolygonF chevron;
    chevron << QPointF(x, y) << QPointF(x + 4.5, y + 3.5) << QPointF(x, y + 7.0);
    p.drawPolyline(chevron);
    p.drawLine(QPointF(x + 7.5, y + 7.5), QPointF(x + 14.5, y + 7.5));
}

void drawOutput(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(4.5, 6.0, 23.0, 20.0));
    drawPromptMarks(p, 8.5, 12.5);
    p.setPen(strokePen(paperColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(16.0, 12.8), QPointF(24.0, 12.8));
}

void drawScriptAnalysis(QPainter& p) {
    drawPage(p, QRectF(6.5, 4.0, 14.0, 24.0), paperColor(), 2);
    p.setPen(strokePen(strongColor(), 3.2));
    p.setBrush(QColor(0xF4, 0xF7, 0xFA, 150));
    p.drawEllipse(QRectF(14.5, 9.0, 13.0, 13.0));
    p.drawLine(QPointF(24.5, 19.5), QPointF(28.0, 24.0));
}

void drawCommandBar(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(3.5, 10.0, 25.0, 11.0));
    drawPromptMarks(p, 7.0, 12.0);
}

void drawBreakpoints(QPainter& p) {
    p.setPen(strokePen(slateColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(11.0, 9.0), QPointF(27.0, 9.0));
    p.drawLine(QPointF(11.0, 16.0), QPointF(27.0, 16.0));
    p.drawLine(QPointF(11.0, 23.0), QPointF(27.0, 23.0));
    p.setPen(outlinePen(2.0));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(6.0, 6.4, 5.2, 5.2));
    p.drawEllipse(QRectF(6.0, 13.4, 5.2, 5.2));
    p.drawEllipse(QRectF(6.0, 20.4, 5.2, 5.2));
}

void drawCallStack(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(6.0, 5.0, 18.0, 6.0));
    p.setBrush(strongColor());
    p.drawRect(QRectF(8.5, 13.0, 18.0, 6.0));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(11.0, 21.0, 18.0, 6.0));
}

void drawWatch(QPainter& p) {
    p.setPen(outlinePen(2.6));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(4.5, 10.0, 23.0, 12.0));
    p.setPen(outlinePen(2.0));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(13.2, 13.2, 5.6, 5.6));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(14.3, 14.2, 1.8, 1.8));
}

void drawDiagnostics(QPainter& p) { drawGauge(p, 16.0, 19.0, 11.0, 0.62, -0.78, strongColor()); }

void drawTaskScheduler(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(paperColor());
    p.drawRect(QRectF(5.5, 6.5, 21.0, 20.0));
    p.setBrush(strongColor());
    p.drawRect(QRectF(5.5, 6.5, 21.0, 6.0));
    p.setPen(strokePen(inkColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(11.0, 4.5), QPointF(11.0, 9.0));
    p.drawLine(QPointF(21.0, 4.5), QPointF(21.0, 9.0));
    p.setPen(Qt::NoPen);
    p.setBrush(slateColor());
    const qreal xs[3] = {9.2, 14.7, 20.2};
    for (int i = 0; i < 3; ++i) {
        p.drawEllipse(QRectF(xs[i], 16.0, 2.6, 2.6));
        p.drawEllipse(QRectF(xs[i], 21.5, 2.6, 2.6));
    }
}

void drawScriptPerformance(QPainter& p) { drawGauge(p, 16.0, 19.0, 11.0, 0.30, -0.95, greenColor()); }

void drawFindResults(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(6.5, 10.0, 7.5, 16.0));
    p.drawRect(QRectF(18.0, 10.0, 7.5, 16.0));
    p.drawRect(QRectF(8.0, 6.0, 4.5, 4.5));
    p.drawRect(QRectF(19.5, 6.0, 4.5, 4.5));
    p.drawRect(QRectF(13.0, 13.0, 6.0, 4.0));
    p.setBrush(strongColor());
    p.drawRect(QRectF(6.5, 23.5, 7.5, 3.5));
    p.drawRect(QRectF(18.0, 23.5, 7.5, 3.5));
    p.setPen(Qt::NoPen);
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(9.0, 11.8, 2.4, 2.4));
    p.drawEllipse(QRectF(20.5, 11.8, 2.4, 2.4));
}

void drawTeamCreate(QPainter& p) {
    drawPerson(p, 21.5, 6.5, 6.2, accentMidColor());
    drawPerson(p, 12.5, 12.0, 8.6, strongColor());
}

void drawDisplayAxis(QPainter& p) {
    drawArrowColor(p, QPointF(7.0, 25.0), QPointF(27.0, 25.0), strongColor());
    drawArrowColor(p, QPointF(7.0, 25.0), QPointF(7.0, 6.0), greenColor());
    drawArrowColor(p, QPointF(8.5, 23.5), QPointF(19.5, 13.5), accentMidColor());
    p.setPen(outlinePen(1.6));
    p.setBrush(inkColor());
    p.drawEllipse(QRectF(5.4, 23.4, 3.2, 3.2));
}

void drawFullscreen(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.4));
    p.setBrush(Qt::NoBrush);
    QPolygonF tl;
    tl << QPointF(6.0, 13.0) << QPointF(6.0, 6.0) << QPointF(13.0, 6.0);
    p.drawPolyline(tl);
    QPolygonF tr;
    tr << QPointF(19.0, 6.0) << QPointF(26.0, 6.0) << QPointF(26.0, 13.0);
    p.drawPolyline(tr);
    QPolygonF bl;
    bl << QPointF(6.0, 19.0) << QPointF(6.0, 26.0) << QPointF(13.0, 26.0);
    p.drawPolyline(bl);
    QPolygonF br;
    br << QPointF(19.0, 26.0) << QPointF(26.0, 26.0) << QPointF(26.0, 19.0);
    p.drawPolyline(br);
}

void drawScreenshot(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(slateColor());
    p.drawRect(QRectF(12.5, 6.5, 7.0, 4.0));
    p.drawRect(QRectF(5.0, 10.0, 22.0, 14.0));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(11.5, 13.5, 9.0, 9.0));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(14.0, 16.0, 4.0, 4.0));
    p.setBrush(paperColor());
    p.drawEllipse(QRectF(23.4, 12.4, 2.4, 2.4));
}

void drawVideoRecord(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(strongColor());
    p.drawRect(QRectF(4.5, 10.0, 15.0, 12.0));
    p.setBrush(slateColor());
    QPolygonF lens;
    lens << QPointF(19.5, 12.5) << QPointF(27.5, 7.5) << QPointF(27.5, 24.5) << QPointF(19.5, 19.5);
    p.drawPolygon(lens);
    p.setPen(Qt::NoPen);
    p.setBrush(flameColor());
    p.drawEllipse(QRectF(8.2, 13.2, 3.2, 3.2));
    p.setBrush(paperColor());
    p.drawRect(QRectF(8.0, 19.0, 8.5, 2.2));
}

void drawShowGrid(QPainter& p) {
    p.setPen(outlinePen(2.6));
    p.setBrush(paperColor());
    p.drawRect(QRectF(5.0, 5.0, 22.0, 22.0));
    p.setPen(strokePen(slateColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(12.3, 5.0), QPointF(12.3, 27.0));
    p.drawLine(QPointF(19.7, 5.0), QPointF(19.7, 27.0));
    p.drawLine(QPointF(5.0, 12.3), QPointF(27.0, 12.3));
    p.drawLine(QPointF(5.0, 19.7), QPointF(27.0, 19.7));
}

void drawSwitchWindows(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawRect(QRectF(10.0, 5.0, 17.0, 17.0));
    p.setBrush(paperColor());
    p.drawRect(QRectF(5.0, 10.0, 17.0, 17.0));
    p.setPen(strokePen(strongColor(), 2.8));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(7.5, 14.0), QPointF(19.5, 14.0));
    p.drawLine(QPointF(7.5, 18.0), QPointF(16.0, 18.0));
}

void drawStats(QPainter& p) {
    p.setPen(strokePen(slateColor(), 3.0));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(5.0, 26.0), QPointF(27.0, 26.0));
    p.setPen(outlinePen(2.2));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(7.0, 16.0, 4.6, 10.0));
    p.setBrush(strongColor());
    p.drawRect(QRectF(13.8, 10.0, 4.6, 16.0));
    p.setBrush(greenColor());
    p.drawRect(QRectF(20.6, 5.0, 4.6, 21.0));
}

void drawNetwork(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(accentLightColor());
    p.drawEllipse(QRectF(6.0, 5.0, 20.0, 20.0));
    p.setPen(strokePen(slateColor(), 2.2));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(11.5, 5.0, 9.0, 20.0));
    p.drawLine(QPointF(6.0, 15.5), QPointF(26.0, 15.5));
    p.setPen(outlinePen(1.6));
    p.setBrush(strongColor());
    p.drawEllipse(QRectF(9.5, 9.0, 3.0, 3.0));
    p.drawEllipse(QRectF(21.0, 12.0, 3.0, 3.0));
    p.drawEllipse(QRectF(14.5, 20.0, 3.0, 3.0));
}

void drawClear(QPainter& p) {
    p.setPen(strokePen(slateColor(), 3.4));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(5.5, 5.5, 21.0, 21.0));
    p.setPen(outlinePen(2.0));
    p.setBrush(slateColor());
    p.drawRect(QRectF(12.5, 12.5, 7.0, 7.0));
}

void drawSave(QPainter& p) {
    QPolygonF body;
    body << QPointF(7.0, 8.5) << QPointF(11.0, 4.5) << QPointF(25.0, 4.5) << QPointF(25.0, 27.5) << QPointF(7.0, 27.5);
    fillPoly(p, body, strongColor());
    p.setPen(outlinePen(2.2));
    p.setBrush(slateColor());
    p.drawRect(QRectF(11.5, 4.5, 9.0, 8.0));
    p.setBrush(paperColor());
    p.drawRect(QRectF(13.5, 6.5, 5.0, 4.0));
    p.drawRect(QRectF(11.0, 16.5, 10.0, 8.0));
}

void drawUndo(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.6));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(8.0, 8.0, 16.0, 16.0), 0, 180 * 16);
    QPolygonF head;
    head << QPointF(8.0, 20.5) << QPointF(4.8, 15.5) << QPointF(11.2, 15.5);
    fillPoly(p, head, strongColor());
}

void drawRedo(QPainter& p) {
    p.setPen(strokePen(strongColor(), 3.6));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(8.0, 8.0, 16.0, 16.0), 180 * 16, 180 * 16);
    QPolygonF head;
    head << QPointF(24.0, 11.5) << QPointF(20.8, 16.5) << QPointF(27.2, 16.5);
    fillPoly(p, head, strongColor());
}

void drawManagePlugins(QPainter& p) {
    p.setPen(outlinePen(2.4));
    p.setBrush(accentMidColor());
    p.drawRect(QRectF(9.0, 12.0, 18.0, 15.0));
    drawGear(p, 12.0, 12.0, 7.5, strongColor());
}

void drawPluginsFolder(QPainter& p) {
    QPolygonF folder;
    folder << QPointF(4.5, 9.0) << QPointF(13.0, 9.0) << QPointF(16.0, 12.5) << QPointF(27.5, 12.5)
           << QPointF(27.5, 25.0) << QPointF(4.5, 25.0);
    fillPoly(p, folder, accentMidColor());
    QPolygonF front;
    front << QPointF(4.5, 14.5) << QPointF(27.5, 14.5) << QPointF(27.5, 25.0) << QPointF(4.5, 25.0);
    fillPoly(p, front, accentLightColor());
}

bool drawNamed(const QString& name, QPainter& p) {
    if (name == QLatin1String("select")) { drawSelect(p); return true; }
    if (name == QLatin1String("move")) { drawMove(p); return true; }
    if (name == QLatin1String("scale")) { drawScale(p); return true; }
    if (name == QLatin1String("rotate")) { drawRotate(p); return true; }
    if (name == QLatin1String("toolbox")) { drawToolbox(p); return true; }
    if (name == QLatin1String("part")) { drawPart(p); return true; }
    if (name == QLatin1String("material")) { drawMaterial(p); return true; }
    if (name == QLatin1String("color")) { drawColor(p); return true; }
    if (name == QLatin1String("group")) { drawGroup(p); return true; }
    if (name == QLatin1String("ungroup")) { drawUngroup(p); return true; }
    if (name == QLatin1String("anchor")) { drawAnchor(p); return true; }
    if (name == QLatin1String("play")) { drawPlay(p); return true; }
    if (name == QLatin1String("stop")) { drawStop(p); return true; }
    if (name == QLatin1String("paste")) { drawPaste(p); return true; }
    if (name == QLatin1String("copy")) { drawCopy(p); return true; }
    if (name == QLatin1String("cut")) { drawCut(p); return true; }
    if (name == QLatin1String("duplicate")) { drawDuplicate(p); return true; }
    if (name == QLatin1String("generate")) { drawGenerate(p); return true; }
    if (name == QLatin1String("add")) { drawAdd(p); return true; }
    if (name == QLatin1String("paint")) { drawPaint(p); return true; }
    if (name == QLatin1String("grow")) { drawGrow(p); return true; }
    if (name == QLatin1String("erode")) { drawErode(p); return true; }
    if (name == QLatin1String("smooth")) { drawSmooth(p); return true; }
    if (name == QLatin1String("join")) { drawJoin(p); return true; }
    if (name == QLatin1String("collisions")) { drawCollisions(p); return true; }
    if (name == QLatin1String("transform")) { drawTransform(p); return true; }
    if (name == QLatin1String("lock")) { drawLock(p); return true; }
    if (name == QLatin1String("surface")) { drawSurface(p); return true; }
    if (name == QLatin1String("union")) { drawUnion(p); return true; }
    if (name == QLatin1String("negate")) { drawNegate(p); return true; }
    if (name == QLatin1String("separate")) { drawSeparate(p); return true; }
    if (name == QLatin1String("effects")) { drawEffects(p); return true; }
    if (name == QLatin1String("spawn")) { drawSpawn(p); return true; }
    if (name == QLatin1String("advanced")) { drawAdvanced(p); return true; }
    if (name == QLatin1String("model")) { drawModel(p); return true; }
    if (name == QLatin1String("service")) { drawService(p); return true; }
    if (name == QLatin1String("script")) { drawScript(p); return true; }
    if (name == QLatin1String("localscript")) { drawLocalScript(p); return true; }
    if (name == QLatin1String("modulescript")) { drawModuleScript(p); return true; }
    if (name == QLatin1String("generator")) { drawGenerator(p); return true; }
    if (name == QLatin1String("builder")) { drawBuilder(p); return true; }
    if (name == QLatin1String("remover")) { drawRemover(p); return true; }
    if (name == QLatin1String("elevation")) { drawElevation(p); return true; }
    if (name == QLatin1String("brush")) { drawBrush(p); return true; }
    if (name == QLatin1String("crater")) { drawCrater(p); return true; }
    if (name == QLatin1String("roads")) { drawRoads(p); return true; }
    if (name == QLatin1String("materialbrush")) { drawMaterialBrush(p); return true; }
    if (name == QLatin1String("stamper")) { drawStamper(p); return true; }
    if (name == QLatin1String("floodfill")) { drawFloodFill(p); return true; }
    if (name == QLatin1String("converttosmooth")) { drawConvertToSmooth(p); return true; }
    if (name == QLatin1String("runscipt")) { drawRunScript(p); return true; }
    if (name == QLatin1String("runscript")) { drawRunScript(p); return true; }
    if (name == QLatin1String("pause")) { drawPause(p); return true; }
    if (name == QLatin1String("pairdevice")) { drawPairDevice(p); return true; }
    if (name == QLatin1String("startservers")) { drawStartServers(p); return true; }
    if (name == QLatin1String("cleanup")) { drawCleanup(p); return true; }
    if (name == QLatin1String("choosedevice")) { drawChooseDevice(p); return true; }
    if (name == QLatin1String("mute")) { drawMute(p); return true; }
    if (name == QLatin1String("explorer")) { drawExplorer(p); return true; }
    if (name == QLatin1String("properties")) { drawProperties(p); return true; }
    if (name == QLatin1String("startpage")) { drawStartPage(p); return true; }
    if (name == QLatin1String("gameexplorer")) { drawGameExplorer(p); return true; }
    if (name == QLatin1String("output")) { drawOutput(p); return true; }
    if (name == QLatin1String("scriptanalysis")) { drawScriptAnalysis(p); return true; }
    if (name == QLatin1String("commandbar")) { drawCommandBar(p); return true; }
    if (name == QLatin1String("breakpoints")) { drawBreakpoints(p); return true; }
    if (name == QLatin1String("callstack")) { drawCallStack(p); return true; }
    if (name == QLatin1String("watch")) { drawWatch(p); return true; }
    if (name == QLatin1String("diagnostics")) { drawDiagnostics(p); return true; }
    if (name == QLatin1String("taskscheduler")) { drawTaskScheduler(p); return true; }
    if (name == QLatin1String("scriptperformance")) { drawScriptPerformance(p); return true; }
    if (name == QLatin1String("findresults")) { drawFindResults(p); return true; }
    if (name == QLatin1String("teamcreate")) { drawTeamCreate(p); return true; }
    if (name == QLatin1String("displayaxis")) { drawDisplayAxis(p); return true; }
    if (name == QLatin1String("fullscreen")) { drawFullscreen(p); return true; }
    if (name == QLatin1String("screenshot")) { drawScreenshot(p); return true; }
    if (name == QLatin1String("videorecord")) { drawVideoRecord(p); return true; }
    if (name == QLatin1String("showgrid")) { drawShowGrid(p); return true; }
    if (name == QLatin1String("switchwindows")) { drawSwitchWindows(p); return true; }
    if (name == QLatin1String("stats")) { drawStats(p); return true; }
    if (name == QLatin1String("network")) { drawNetwork(p); return true; }
    if (name == QLatin1String("clear")) { drawClear(p); return true; }
    if (name == QLatin1String("save")) { drawSave(p); return true; }
    if (name == QLatin1String("undo")) { drawUndo(p); return true; }
    if (name == QLatin1String("redo")) { drawRedo(p); return true; }
    if (name == QLatin1String("manageplugins")) { drawManagePlugins(p); return true; }
    if (name == QLatin1String("pluginsfolder")) { drawPluginsFolder(p); return true; }
    return false;
}

QPixmap paintPixmap(const QString& name, int size, bool& known) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (size != 32) {
        painter.scale(static_cast<qreal>(size) / 32.0, static_cast<qreal>(size) / 32.0);
    }
    known = drawNamed(name, painter);
    return pixmap;
}

const QHash<QString, QString>& oldFileTable() {
    static QHash<QString, QString> table;
    if (table.isEmpty()) {
        const QString entries = QLatin1String("select=RibbonIcons/Home/Drag.png;move=RibbonIcons/Home/Translate.png;scale=RibbonIcons/Home/Resize.png;rotate=RibbonIcons/Home/Rotate.png;toolbox=ToolboxIcon.png;part=RibbonIcons/Insert/Part.png;material=RibbonIcons/Home/Material.png;color=RibbonIcons/Home/Color.png;group=RibbonIcons/Home/Group.png;ungroup=RibbonIcons/Home/Ungroup.png;anchor=RibbonIcons/Home/Anchor.png;play=RibbonIcons/Test/Play-Solo.png;stop=RibbonIcons/Test/Stop.png;paste=RibbonIcons/Home/Paste.png;copy=RibbonIcons/Home/Copy-16x16.png;cut=RibbonIcons/Home/Cut-16x16.png;duplicate=RibbonIcons/Home/Copy-16x16.png;generate=RibbonIcons/Terrain/SmoothTerrain/generate.png;add=RibbonIcons/Terrain/SmoothTerrain/add.png;paint=RibbonIcons/Terrain/SmoothTerrain/paint.png;grow=RibbonIcons/Terrain/SmoothTerrain/grow.png;erode=RibbonIcons/Terrain/SmoothTerrain/erode.png;smooth=RibbonIcons/Terrain/SmoothTerrain/smooth.png;join=RibbonIcons/Home/Join.png;collisions=RibbonIcons/Home/Collisions-Enabled-16x16.png;transform=RibbonIcons/Home/Plane.png;lock=RibbonIcons/Home/Lock-16x16.png;surface=RibbonIcons/Home/Surfaces.png;union=RibbonIcons/Home/Union.png;negate=RibbonIcons/Home/Negate.png;separate=RibbonIcons/Home/Separate.png;effects=RibbonIcons/Insert/Effects.png;spawn=Studio 2.0 icons/32x32/spawn_location.png;advanced=RibbonIcons/Insert/Advanced-Objects.png;model=RibbonIcons/Insert/Import-Model.png;service=RibbonIcons/Insert/Service.png;script=RibbonIcons/Insert/Script.png;localscript=RibbonIcons/Insert/LocalScript.png;modulescript=RibbonIcons/Insert/ModuleScript.png;generator=RibbonIcons/Terrain/terrain.png;builder=RibbonIcons/Terrain/builder.png;remover=RibbonIcons/Terrain/destroyer.png;elevation=RibbonIcons/Terrain/elevation.png;brush=RibbonIcons/Terrain/brush.png;crater=RibbonIcons/Terrain/crater.png;roads=RibbonIcons/Terrain/roads.png;materialbrush=RibbonIcons/Terrain/materialBrush.png;stamper=RibbonIcons/Terrain/stamp.png;floodfill=RibbonIcons/Terrain/floodFill.png;converttosmooth=RibbonIcons/Terrain/smooth.png;runscipt=RibbonIcons/Test/Run-Script.png;runscript=RibbonIcons/Test/Run-Script.png;pause=RibbonIcons/Test/Pause.png;pairdevice=RibbonIcons/Test/Pair-Device.png;startservers=RibbonIcons/Test/Start-Server.png;cleanup=Studio 2.0 icons/32x32/delete_x_32.png;choosedevice=Studio 2.0 icons/16x16/emulate_device_16.png;mute=RibbonIcons/Test/Audio-Disabled.png;explorer=RibbonIcons/View/Explorer.png;properties=RibbonIcons/View/Properties.png;startpage=RibbonIcons/View/Start-Page.png;gameexplorer=RibbonIcons/View/Explorer.png;output=RibbonIcons/View/Output.png;scriptanalysis=RibbonIcons/View/Output.png;commandbar=RibbonIcons/View/Output.png;breakpoints=RibbonIcons/View/Breakpoint.png;callstack=RibbonIcons/View/Call-Stack.png;watch=RibbonIcons/Test/Watch-Window.png;diagnostics=RibbonIcons/View/Diagnostics.png;taskscheduler=RibbonIcons/View/Task-Scheduler.png;scriptperformance=RibbonIcons/View/Script-Performance.png;findresults=RibbonIcons/View/Find-Results.png;teamcreate=RibbonIcons/View/TeamCreate.png;displayaxis=RibbonIcons/View/Display-Axis.png;fullscreen=RibbonIcons/View/Fullscreen.png;screenshot=RibbonIcons/View/Screen-Capture.png;videorecord=RibbonIcons/View/Record-Video.png;showgrid=RibbonIcons/View/Show-Grid.png;switchwindows=RibbonIcons/View/Switch-Windows.png;clear=RibbonIcons/Home/Delete.png;save=Studio 2.0 icons/16x16/save_16_h.png;undo=RibbonIcons/Home/Undo.png;redo=RibbonIcons/Home/Redo.png;manageplugins=RibbonIcons/AddOns/Manage-Plugins.png;pluginsfolder=RibbonIcons/AddOns/Plugins-folder.png");
        const QStringList pairs = entries.split(QLatin1Char(';'));
        for (int i = 0; i < pairs.size(); ++i) {
            const int eq = pairs.at(i).indexOf(QLatin1Char('='));
            if (eq > 0) {
                table.insert(pairs.at(i).left(eq), pairs.at(i).mid(eq + 1));
            }
        }
    }
    return table;
}

const QHash<QString, int>& classIndexTable() {
    static QHash<QString, int> table;
    if (table.isEmpty()) {
        const QString entries = QLatin1String("BindableFunction=66;BindableEvent=67;TouchTransmitter=37;ForceField=37;Hat=45;Accessory=32;Weld=34;ClickDetector=41;Smoke=59;ParticleEmitter=80;Sparkles=42;Explosion=36;Fire=61;Seat=35;Platform=35;SkateboardPlatform=35;VehicleSeat=35;Tool=17;Flag=38;FlagStand=39;Decal=7;JointInstance=34;Message=33;Hint=33;IntValue=4;RayValue=4;IntConstrainedValue=4;DoubleConstrainedValue=4;BoolValue=4;CustomEvent=4;CustomEventReceiver=4;TextureTrail=4;FloorWire=4;NumberValue=4;StringValue=4;Vector3Value=4;CFrameValue=4;Color3Value=4;BrickColorValue=4;ObjectValue=4;SpecialMesh=8;BlockMesh=8;CylinderMesh=8;Texture=10;Sound=11;SoundService=31;Backpack=20;StarterPack=20;StarterPlayer=79;StarterGear=20;StarterGui=46;CoreGui=46;MarketplaceService=46;Sky=28;Humanoid=9;Shirt=43;Pants=44;ShirtGraphic=40;BodyGyro=14;BodyPosition=14;RocketPropulsion=14;BodyVelocity=14;BodyAngularVelocity=14;BodyForce=14;BodyThrust=14;Teams=23;Team=24;SpawnLocation=25;NetworkClient=16;NetworkServer=15;Script=6;LocalScript=18;NetworkReplicator=29;Model=2;Status=2;HopperBin=22;Camera=5;Players=21;ReplicatedStorage=70;ReplicatedFirst=70;ServerStorage=69;ServerScriptService=71;Lighting=13;TestService=68;Debris=30;Accoutrement=32;Player=12;Workspace=19;Part=1;TrussPart=1;WedgePart=1;PrismPart=1;PyramidPart=1;ParallelRampPart=1;RightAngleRampPart=1;CornerWedgePart=1;PlayerGui=46;PlayerScripts=78;StarterPlayerScripts=78;StarterCharacterScripts=78;GuiMain=47;ScreenGui=47;BillboardGui=64;SurfaceGui=64;Frame=48;ScrollingFrame=48;ImageLabel=49;TextLabel=50;TextButton=51;TextBox=51;GuiButton=52;ImageButton=52;Handles=53;ArcHandles=56;SelectionBox=54;SelectionSphere=54;SurfaceSelection=55;Configuration=58;Folder=77;SelectionPartLasso=57;SelectionPointLasso=57;PartPairLasso=57;Pose=60;Keyframe=60;Animation=60;AnimationTrack=60;AnimationController=60;CharacterMesh=60;Dialog=62;DialogChoice=63;UnionOperation=73;NegateOperation=72;Terrain=65;PointLight=13;SpotLight=13;SurfaceLight=13;RemoteFunction=74;RemoteEvent=75;TerrainRegion=65;ModuleScript=76;DataModel=25");
        const QStringList pairs = entries.split(QLatin1Char(';'));
        for (int i = 0; i < pairs.size(); ++i) {
            const int eq = pairs.at(i).indexOf(QLatin1Char('='));
            if (eq > 0) {
                table.insert(pairs.at(i).left(eq), pairs.at(i).mid(eq + 1).toInt());
            }
        }
    }
    return table;
}

QString resolveResource(const char* envName, const QString& subdir, const QString& relPath) {
    const QByteArray envDir = qgetenv(envName);
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = QStringList()
        << (envDir.isEmpty() ? QString() : QString::fromUtf8(envDir.constData()) + QLatin1Char('/') + relPath)
        << appDir + QLatin1String("/resources/") + subdir + QLatin1Char('/') + relPath
        << appDir + QLatin1String("/../resources/") + subdir + QLatin1Char('/') + relPath
        << appDir + QLatin1String("/../../../RobloxStudio/resources/") + subdir + QLatin1Char('/') + relPath
        << QLatin1String("RobloxStudio/resources/") + subdir + QLatin1Char('/') + relPath;
    for (int i = 0; i < candidates.size(); ++i) {
        if (!candidates.at(i).isEmpty() && QFileInfo(candidates.at(i)).isFile()) {
            return candidates.at(i);
        }
    }
    return QString();
}

QIcon loadOldIcon(const QString& relPath) {
    const QString path = resolveResource("RBX_ICON_DIR", QLatin1String("icons"), relPath);
    if (path.isEmpty()) {
        return QIcon();
    }
    QPixmap pixmap(path);
    if (pixmap.isNull()) {
        return QIcon();
    }
    QIcon result;
    result.addPixmap(pixmap);
    return result;
}

} // namespace

QIcon RibbonIcons::icon(const QString& name) {
    static QHash<QString, QIcon> cache; // one built QIcon per name for the process lifetime
    QHash<QString, QIcon>::const_iterator cached = cache.constFind(name);
    if (cached != cache.constEnd()) {
        return cached.value();
    }
    const QString relPath = oldFileTable().value(name);
    if (!relPath.isEmpty()) {
        const QIcon loaded = loadOldIcon(relPath);
        if (!loaded.isNull()) {
            cache.insert(name, loaded);
            return loaded;
        }
    }
    bool known = false;
    const QPixmap large = paintPixmap(name, 32, known);
    if (!known) {
        return QIcon();
    }
    bool knownSmall = false;
    const QPixmap small = paintPixmap(name, 16, knownSmall);
    QIcon result;
    result.addPixmap(large);
    result.addPixmap(small);
    cache.insert(name, result);
    return result;
}

QIcon RibbonIcons::classIcon(const QString& className) {
    static QHash<QString, QIcon> cache;
    QHash<QString, QIcon>::const_iterator cached = cache.constFind(className);
    if (cached != cache.constEnd()) {
        return cached.value();
    }
    static QPixmap sheet;
    static bool triedLoad = false;
    if (!triedLoad) {
        triedLoad = true;
        const QString path = resolveResource("RBX_CLASS_ICON_DIR", QLatin1String("class-icons"), QLatin1String("ClassImages.PNG"));
        if (!path.isEmpty()) {
            sheet.load(path);
        }
    }
    QIcon result;
    if (!sheet.isNull()) {
        const int cell = 16;
        const int index = classIndexTable().value(className, 0);
        if (index >= 0 && index * cell + cell <= sheet.width()) {
            const QPixmap cropped = sheet.copy(index * cell, 0, cell, sheet.height());
            if (!cropped.isNull()) {
                result.addPixmap(cropped);
            }
        }
    }
    cache.insert(className, result);
    return result;
}

QString RibbonIcons::oldFile(const QString& name) { return oldFileTable().value(name); }

QStringList RibbonIcons::names() {
    QStringList result;
    result << QLatin1String("select") << QLatin1String("move") << QLatin1String("scale") << QLatin1String("rotate")
           << QLatin1String("toolbox") << QLatin1String("part") << QLatin1String("material") << QLatin1String("color")
           << QLatin1String("group") << QLatin1String("ungroup") << QLatin1String("anchor") << QLatin1String("play")
           << QLatin1String("stop") << QLatin1String("paste") << QLatin1String("copy") << QLatin1String("cut")
           << QLatin1String("duplicate") << QLatin1String("generate") << QLatin1String("add") << QLatin1String("paint")
           << QLatin1String("grow") << QLatin1String("erode") << QLatin1String("smooth") << QLatin1String("join")
           << QLatin1String("collisions") << QLatin1String("transform") << QLatin1String("lock") << QLatin1String("surface")
           << QLatin1String("union") << QLatin1String("negate") << QLatin1String("separate") << QLatin1String("effects")
           << QLatin1String("spawn") << QLatin1String("advanced") << QLatin1String("model") << QLatin1String("service")
           << QLatin1String("script") << QLatin1String("localscript") << QLatin1String("modulescript") << QLatin1String("generator")
           << QLatin1String("builder") << QLatin1String("remover") << QLatin1String("elevation") << QLatin1String("brush")
           << QLatin1String("crater") << QLatin1String("roads") << QLatin1String("materialbrush") << QLatin1String("stamper")
           << QLatin1String("floodfill") << QLatin1String("converttosmooth") << QLatin1String("runscipt") << QLatin1String("pause")
           << QLatin1String("pairdevice") << QLatin1String("startservers") << QLatin1String("cleanup") << QLatin1String("choosedevice")
           << QLatin1String("mute") << QLatin1String("explorer") << QLatin1String("properties") << QLatin1String("startpage")
           << QLatin1String("gameexplorer") << QLatin1String("output") << QLatin1String("scriptanalysis") << QLatin1String("commandbar")
           << QLatin1String("breakpoints") << QLatin1String("callstack") << QLatin1String("watch") << QLatin1String("diagnostics")
           << QLatin1String("taskscheduler") << QLatin1String("scriptperformance") << QLatin1String("findresults") << QLatin1String("teamcreate")
           << QLatin1String("displayaxis") << QLatin1String("fullscreen") << QLatin1String("screenshot") << QLatin1String("videorecord")
           << QLatin1String("showgrid") << QLatin1String("switchwindows") << QLatin1String("stats") << QLatin1String("network")
           << QLatin1String("clear") << QLatin1String("save") << QLatin1String("undo") << QLatin1String("redo")
           << QLatin1String("manageplugins") << QLatin1String("pluginsfolder");
    return result;
}
