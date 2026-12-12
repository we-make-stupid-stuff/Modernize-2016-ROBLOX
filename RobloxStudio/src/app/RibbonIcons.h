// ================================
// 	ROBLOX ENGINE REWRITE
//
//	RibbonIcons.h - old 2016 Studio ribbon PNGs loaded verbatim (resources/icons), drawn glyphs fallback-only.
//
//	TODOS: raster art pass only if a shipped pack ever replaces these honest simple glyphs.
// ================================
#pragma once

#include <QtCore/QStringList>
#include <QtGui/QIcon>

// Ribbon icon factory; Otto's ribbon consumes RibbonIcons::icon(name) verbatim.
class RibbonIcons {
public:
    // Cached QIcon: verbatim old PNG when mapped (see oldFile), else drawn glyph (stats/network); unknown -> empty.
    static QIcon icon(const QString& name);

    // Explorer class icon cropped from the old ClassImages.PNG sprite sheet; unknown class -> cell 0, missing sheet -> empty.
    static QIcon classIcon(const QString& className);

    // Old images-relative PNG path for a ribbon name, or empty when the name uses the drawn fallback / is unknown.
    static QString oldFile(const QString& name);

    // All 86 known names in ribbon order (select..pluginsfolder), for enumeration/tests.
    static QStringList names();
};
