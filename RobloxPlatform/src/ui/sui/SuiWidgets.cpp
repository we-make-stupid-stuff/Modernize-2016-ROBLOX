// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiWidgets.cpp - per-type widget paints via SuiPainter.
//
//	TODOS: pixel refinement vs 2016 Studio per panel migration.
// ================================

// CLAIM #6 port; paints via SuiPainter from element props, items live, rowH=px+6 as in SuiRuntime.
#include "RobloxPlatform/ui/Sui.h"

#include <cctype>
#include <sstream>

namespace RobloxPlatform {
namespace UI {

namespace {

SuiElement* elOf(const SuiWidget* widget) { return widget ? widget->element() : NULL; }

std::string strProp(const SuiElement* element, const char* key,
                    const std::string& fallback = "") {
    return element ? element->stringProperty(key, fallback) : fallback;
}

int intProp(const SuiElement* element, const char* key, int fallback) {
    return element ? element->intProperty(key, fallback) : fallback;
}

bool boolProp(const SuiElement* element, const char* key, bool fallback) {
    return element ? element->boolProperty(key, fallback) : fallback;
}

SuiFont fontOf(const SuiElement* element) {
    return element ? element->fontProperty(SuiFont()) : SuiFont();
}

SuiColor fgOf(const SuiElement* element, const SuiColor& fallback) {
    return element ? element->colorProperty("foreground", fallback) : fallback;
}

int cornerRadiusOf(const SuiElement* element) {
    if (!element) return 0;
    int radius = element->intProperty("cornerRadius", element->intProperty("radius", 0));
    return radius < 0 ? 0 : radius;
}

// Fill rect with "background" (or fallback); returns color used, transparent if none.
SuiColor fillBackground(SuiPainter& painter, const SuiRect& rect,
                        const SuiElement* element, const SuiColor& fallback) {
    SuiColor color = element ? element->colorProperty("background", fallback) : fallback;
    if (color.a == 0 || rect.isEmpty()) return SuiColor::transparent();
    int radius = cornerRadiusOf(element);
    if (radius > 0) painter.fillRoundedRect(rect, color, radius);
    else painter.fillRect(rect, color);
    return color;
}

// Border from borderColor/borderWidth if declared, else fallback when asked.
void drawBorder(SuiPainter& painter, const SuiRect& rect, const SuiElement* element,
                const SuiColor& fallback, bool useFallback) {
    if (rect.isEmpty()) return;
    SuiColor color;
    if (element && element->hasProperty("borderColor")) {
        color = element->colorProperty("borderColor", SuiColor::black());
    } else if (useFallback) {
        color = fallback;
    } else {
        return;
    }
    int width = intProp(element, "borderWidth", 1);
    if (width <= 0) return;
    int radius = cornerRadiusOf(element);
    if (radius > 0) painter.drawRoundedBorder(rect, color, width, radius);
    else painter.drawBorder(rect, color, width);
}

SuiTextOptions textOptionsOf(const SuiElement* element, SuiTextAlign defaultAlign) {
    SuiTextOptions options;
    options.align = defaultAlign;
    options.wordWrap = boolProp(element, "wordWrap", false);
    options.elide = boolProp(element, "elide", false);
    std::string align = strProp(element, "textAlign");
    if (align.empty()) {
        const SuiValue* alignValue = element ? element->findProperty("align") : NULL;
        if (alignValue && alignValue->isString()) align = alignValue->asString();
    }
    if (align == "left") options.align = SuiTextAlign::Left;
    else if (align == "center" || align == "hcenter") options.align = SuiTextAlign::HCenter;
    else if (align == "right") options.align = SuiTextAlign::Right;
    else if (align == "justify") options.align = SuiTextAlign::Justify;
    return options;
}

void drawTextIn(SuiPainter& painter, const SuiRect& rect, const SuiFont& font,
                const SuiColor& color, const std::string& text,
                const SuiTextOptions& options) {
    if (rect.isEmpty() || text.empty()) return;
    painter.drawText(rect, font, color, text, options);
}

int clampInt(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

int rangeMinimumOf(const SuiElement* element) { return intProp(element, "minimum", 0); }

int rangeMaximumOf(const SuiElement* element) {
    int minimum = rangeMinimumOf(element);
    int maximum = intProp(element, "maximum", 100);
    return maximum < minimum ? minimum : maximum;
}

bool isVerticalOf(const SuiElement* element) {
    return strProp(element, "orientation") == "vertical";
}

void setCheckedField(SuiElement* element, bool value) {
    if (!element) return;
    element->checked = value;
    element->properties["checked"] = SuiValue(value);
}

void uncheckRadioSiblings(SuiElement* element) {
    if (!element || !element->parent) return;
    for (size_t i = 0; i < element->parent->children.size(); ++i) {
        SuiElement* sibling = element->parent->children[i].get();
        if (sibling && sibling != element &&
            sibling->type == SuiElementType::RadioButton && sibling->checked) {
            setCheckedField(sibling, false);
        }
    }
}

int itemsCountOf(const SuiElement* element) {
    const SuiValue* items = element ? element->findProperty("items") : NULL;
    return (items && items->isArray()) ? items->size() : 0;
}

std::string itemText(const SuiValue& value) {
    if (value.isString()) return value.asString();
    if (value.isInt()) {
        std::ostringstream stream;
        stream << value.asInt();
        return stream.str();
    }
    if (value.isDouble()) {
        std::ostringstream stream;
        stream << value.asDouble();
        return stream.str();
    }
    if (value.isBool()) return value.asBool() ? "true" : "false";
    if (value.isObject()) {
        static const char* const keys[] = {"label", "text", "name", "title"};
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
            const SuiValue* found = value.find(keys[i]);
            if (found && !found->isObject() && !found->isArray())
                return itemText(*found);
        }
    }
    return "";
}

SuiValue itemValueAt(const SuiElement* element, int index) {
    const SuiValue* items = element ? element->findProperty("items") : NULL;
    const SuiValue* item = items ? items->at(index) : NULL;
    return item ? *item : SuiValue();
}

int selectedIndexFor(const SuiElement* element, int count) {
    int fallback = count > 0 ? 0 : -1;
    int value = intProp(element, "value", fallback);
    if (value < -1) value = -1;
    if (count <= 0) return -1;
    if (value >= count) value = count - 1;
    return value;
}

// Shared setSelectedIndex: clamp, store "value", fire only on change, commit.
void setSelectedIndexImpl(SuiWidget* widget, int index, int count) {
    SuiElement* element = elOf(widget);
    if (!element) return;
    if (count <= 0) index = -1;
    else if (index < -1) index = -1;
    else if (index >= count) index = count - 1;
    if (index == selectedIndexFor(element, count)) {
        element->properties["value"] = SuiValue(index);
        return;
    }
    element->properties["value"] = SuiValue(index);
    widget->dispatchSignal(SuiEventType::SelectionChanged, SuiValue(index), index);
    widget->commitBindings();
}

int rowHeightOf(const SuiElement* element) {
    int pixelSize = fontOf(element).pixelSize;
    return pixelSize > 0 ? pixelSize + 6 : 18;
}

std::string lowerOf(const std::string& text) {
    std::string out = text;
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    return out;
}

double luminanceOf(const SuiColor& color) {
    return 0.299 * color.r + 0.587 * color.g + 0.114 * color.b;
}

void drawChevronDown(SuiPainter& painter, int cx, int cy, const SuiColor& color) {
    painter.drawLine(SuiPoint(cx - 4, cy - 2), SuiPoint(cx, cy + 2), color, 1);
    painter.drawLine(SuiPoint(cx, cy + 2), SuiPoint(cx + 4, cy - 2), color, 1);
}

void drawChevronUp(SuiPainter& painter, int cx, int cy, const SuiColor& color) {
    painter.drawLine(SuiPoint(cx - 4, cy + 2), SuiPoint(cx, cy - 2), color, 1);
    painter.drawLine(SuiPoint(cx, cy - 2), SuiPoint(cx + 4, cy + 2), color, 1);
}

// Shared button chrome: flat=true (ToolButton) is transparent at rest.
void paintButtonChrome(SuiPainter& painter, const SuiPaintState& state,
                       const SuiElement* element, bool flat) {
    const SuiRect rect = element ? element->rect : SuiRect();
    if (rect.isEmpty()) return;

    SuiColor background;
    const bool hasBackground = element && element->hasProperty("background");
    if (hasBackground) {
        background = element->colorProperty("background", SuiColor::transparent());
    } else if (flat) {
        if (state.pressed || state.checked) background = SuiColor(205, 205, 205);
        else if (state.hover) background = SuiColor(232, 232, 232);
        else background = SuiColor::transparent();
    } else {
        if (!state.enabled) background = SuiColor(235, 235, 235);
        else if (state.pressed) background = SuiColor(190, 190, 190);
        else if (state.hover) background = SuiColor(240, 240, 240);
        else if (state.checked) background = SuiColor(205, 225, 245);
        else background = SuiColor(225, 225, 225);
    }
    if (background.a > 0) {
        int radius = cornerRadiusOf(element);
        if (radius > 0) painter.fillRoundedRect(rect, background, radius);
        else painter.fillRect(rect, background);
    }

    const bool showBorder = (element && element->hasProperty("borderColor")) || !flat ||
                            state.hover || state.pressed || state.checked;
    if (showBorder) {
        drawBorder(painter, rect, element, SuiColor(160, 160, 160), true);
    }

    SuiColor foreground;
    if (element && element->hasProperty("foreground")) {
        foreground = fgOf(element, SuiColor::black());
    } else if (hasBackground && background.a > 0 && luminanceOf(background) < 140.0) {
        foreground = SuiColor::white();
    } else if (!state.enabled) {
        foreground = SuiColor(128, 128, 128);
    } else {
        foreground = fgOf(element, SuiColor::black());
    }

    SuiRect textRect = rect;
    std::string icon = strProp(element, "icon");
    if (icon.empty()) icon = strProp(element, "image");
    if (!icon.empty()) {
        int iconSize = rect.height < 16 ? rect.height : 16;
        SuiRect iconRect(rect.x + 4, rect.y + (rect.height - iconSize) / 2, iconSize,
                         iconSize);
        if (!iconRect.isEmpty()) painter.drawImage(iconRect, SuiImageRef(icon));
        textRect = SuiRect(iconRect.right() + 2, rect.y,
                           rect.right() - (iconRect.right() + 2), rect.height);
    }
    drawTextIn(painter, textRect, fontOf(element), foreground,
               strProp(element, "text"), textOptionsOf(element, SuiTextAlign::HCenter));
}

// Window/Dialog chrome: background (light fallback), border, title text.
void paintWindowChrome(SuiPainter& painter, const SuiRect& rect,
                       const SuiElement* element) {
    fillBackground(painter, rect, element, SuiColor(240, 240, 240));
    drawBorder(painter, rect, element, SuiColor(180, 180, 180), true);
    std::string title = strProp(element, "title");
    if (title.empty()) title = strProp(element, "text");
    if (!title.empty() && rect.width > 8 && rect.height > 4) {
        SuiRect titleRect(rect.x + 4, rect.y + 2, rect.width - 8, rect.height - 4);
        drawTextIn(painter, titleRect, fontOf(element),
                   fgOf(element, SuiColor::black()), title,
                   textOptionsOf(element, SuiTextAlign::Left));
    }
}

struct TreeFlatRow {
    int depth;
    std::string label;
    SuiValue value;
    bool hasChildren;
    TreeFlatRow() : depth(0), hasChildren(false) {}
};

void flattenTreeItems(const SuiValue* items, int depth,
                      std::vector<TreeFlatRow>& out) {
    if (!items || !items->isArray()) return;
    for (int i = 0; i < items->size(); ++i) {
        const SuiValue* item = items->at(i);
        if (!item) continue;
        TreeFlatRow row;
        row.depth = depth;
        row.label = itemText(*item);
        row.value = *item;
        const SuiValue* kids = item->find("children");
        row.hasChildren = kids && kids->isArray() && kids->size() > 0;
        out.push_back(row);
        if (kids && kids->isArray()) flattenTreeItems(kids, depth + 1, out);
    }
}

std::vector<TreeFlatRow> treeRowsOf(const SuiElement* element) {
    std::vector<TreeFlatRow> rows;
    const SuiValue* items = element ? element->findProperty("items") : NULL;
    flattenTreeItems(items, 0, rows);
    return rows;
}

std::string tableCellText(const SuiValue& item, int column, const std::string& title) {
    if (item.isObject()) {
        const SuiValue* cell = item.find(title);
        if (!cell) cell = item.find(lowerOf(title));
        return cell ? itemText(*cell) : "";
    }
    if (item.isArray()) {
        const SuiValue* cell = item.at(column);
        return cell ? itemText(*cell) : "";
    }
    if (column == 0) return itemText(item);
    return "";
}

}  // namespace

// --- Window / Dialog / Panel ------------------------------------------------

SuiWindowWidget::SuiWindowWidget(SuiElement* element) : SuiWidget(element) {}
void SuiWindowWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    paintWindowChrome(painter, rect, element());
    paintChildren(painter, state);
    painter.popClip();
}

SuiDialogWidget::SuiDialogWidget(SuiElement* element) : SuiWidget(element) {}
void SuiDialogWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    paintWindowChrome(painter, rect, element());
    paintChildren(painter, state);
    painter.popClip();
}

SuiPanelWidget::SuiPanelWidget(SuiElement* element) : SuiWidget(element) {}
void SuiPanelWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    SuiWidget::paint(painter, state);
}

// --- Ribbon -----------------------------------------------------------------

SuiRibbonTabWidget::SuiRibbonTabWidget(SuiElement* element) : SuiWidget(element) {}
void SuiRibbonTabWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    SuiColor background = fillBackground(painter, rect, element(),
                                         state.checked ? SuiColor(255, 255, 255)
                                                       : SuiColor::transparent());
    (void)background;
    drawBorder(painter, rect, element(), SuiColor::transparent(), false);
    drawTextIn(painter, rect, fontOf(element()),
               fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
               strProp(element(), "text"),
               textOptionsOf(element(), SuiTextAlign::HCenter));
    if (state.checked || state.hover) {
        SuiColor accent = element()->colorProperty("borderColor", SuiColor(46, 124, 214));
        painter.drawLine(SuiPoint(rect.x, rect.bottom() - 1),
                         SuiPoint(rect.right() - 1, rect.bottom() - 1), accent, 2);
    }
    paintChildren(painter, state);
    painter.popClip();
}

SuiRibbonGroupWidget::SuiRibbonGroupWidget(SuiElement* element) : SuiWidget(element) {}
void SuiRibbonGroupWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    drawBorder(painter, rect, element(), SuiColor::transparent(), false);
    std::string title = strProp(element(), "text");
    if (!title.empty() && rect.height > 4) {
        SuiRect titleRect(rect.x + 4, rect.y + 1, rect.width - 8,
                          rect.height < 16 ? rect.height : 16);
        drawTextIn(painter, titleRect, fontOf(element()),
                   fgOf(element(), SuiColor::black()), title,
                   textOptionsOf(element(), SuiTextAlign::Left));
    }
    paintChildren(painter, state);
    painter.popClip();
}

SuiRibbonButtonWidget::SuiRibbonButtonWidget(SuiElement* element) : SuiWidget(element) {}
void SuiRibbonButtonWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    paintButtonChrome(painter, state, element(), false);
    paintChildren(painter, state);
    painter.popClip();
}
std::string SuiRibbonButtonWidget::text() const { return strProp(element(), "text"); }
void SuiRibbonButtonWidget::setText(const std::string& value) {
    if (element()) element()->properties["text"] = SuiValue(value);
}

// --- Button / ToolButton ----------------------------------------------------

SuiButtonWidget::SuiButtonWidget(SuiElement* element) : SuiWidget(element) {}
void SuiButtonWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    paintButtonChrome(painter, state, element(), false);
    paintChildren(painter, state);
    painter.popClip();
}
std::string SuiButtonWidget::text() const { return strProp(element(), "text"); }
void SuiButtonWidget::setText(const std::string& value) {
    if (element()) element()->properties["text"] = SuiValue(value);
    commitBindings();
}

SuiToolButtonWidget::SuiToolButtonWidget(SuiElement* element) : SuiWidget(element) {}
void SuiToolButtonWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    paintButtonChrome(painter, state, element(), true);
    paintChildren(painter, state);
    painter.popClip();
}
bool SuiToolButtonWidget::isChecked() const {
    return element() ? element()->checked : false;
}
void SuiToolButtonWidget::setChecked(bool value) {
    // ToolButton setChecked is silent (header omits "fires toggled"); clicks toggle+fire.
    setCheckedField(element(), value);
    commitBindings();
}

// --- Label ------------------------------------------------------------------

SuiLabelWidget::SuiLabelWidget(SuiElement* element) : SuiWidget(element) {}
void SuiLabelWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    const SuiFont baseFont = fontOf(element());
    const SuiColor baseColor =
        fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128));
    const SuiValue* runs = element()->findProperty("runs");
    if (runs && runs->isArray() && runs->size() > 0) {
        int x = rect.x;
        for (int i = 0; i < runs->size() && x < rect.right(); ++i) {
            const SuiValue* run = runs->at(i);
            if (!run || !run->isObject()) continue;
            std::string runText;
            const SuiValue* textValue = run->find("text");
            if (textValue) runText = textValue->asString();
            if (runText.empty()) continue;
            const SuiValue* runFontValue = run->find("font");
            SuiFont runFont = runFontValue
                                  ? SuiFont::fontFromValue(*runFontValue, baseFont)
                                  : baseFont;
            SuiColor runColor = baseColor;
            const SuiValue* runColorValue = run->find("color");
            if (runColorValue && runColorValue->isString()) {
                SuiColor parsed;
                if (SuiColor::parseHex(runColorValue->asString(), parsed))
                    runColor = parsed;
            }
            SuiSize extent = painter.textExtent(runFont, runText);
            int runWidth = extent.width > 0 ? extent.width : rect.right() - x;
            SuiRect runRect(x, rect.y, runWidth, rect.height);
            SuiTextOptions options;
            options.align = SuiTextAlign::Left;
            drawTextIn(painter, runRect, runFont, runColor, runText, options);
            x += runWidth;
        }
    } else {
        drawTextIn(painter, rect, baseFont, baseColor, strProp(element(), "text"),
                   textOptionsOf(element(), SuiTextAlign::Left));
    }
    paintChildren(painter, state);
    painter.popClip();
}
std::string SuiLabelWidget::text() const { return strProp(element(), "text"); }
void SuiLabelWidget::setText(const std::string& value) {
    if (element()) element()->properties["text"] = SuiValue(value);
    commitBindings();
}

// --- TextBox ----------------------------------------------------------------

// TextBox input: "textInput" inserts string, "keyPress" edits, TextChanged sets w/o re-fire.
namespace {

std::string clippedTextOf(const SuiElement* element) {
    return strProp(element, "text");
}

void applyTextEdit(SuiTextBoxWidget* widget, const std::string& newText, int newCursor) {
    widget->setText(newText);
    widget->setCursorPosition(newCursor);
    widget->commitBindings();
    widget->dispatchSignal(SuiEventType::TextChanged, SuiValue(newText));
}

}  // namespace

SuiTextBoxWidget::SuiTextBoxWidget(SuiElement* element) : SuiWidget(element) {}
void SuiTextBoxWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    if (element()->hasProperty("borderColor")) {
        drawBorder(painter, rect, element(), SuiColor::black(), false);
    } else {
        drawBorder(painter, rect, element(),
                   state.focused ? SuiColor(46, 124, 214) : SuiColor(160, 160, 160), true);
    }
    const SuiRect content =
        SuiRect(rect.x + 2, rect.y, rect.width > 4 ? rect.width - 4 : rect.width,
                rect.height);
    std::string shown = text();
    SuiFont font = fontOf(element());
    SuiColor color;
    if (shown.empty()) {
        shown = strProp(element(), "placeholder");
        font.italic = true;
        color = SuiColor(128, 128, 128);
    } else {
        color = fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128));
    }
    drawTextIn(painter, content, font, color, shown,
               textOptionsOf(element(), SuiTextAlign::Left));
    if (state.focused) {
        std::string prefix = clippedTextOf(element()).substr(
            0, static_cast<size_t>(cursorPosition() < 0 ? 0 : cursorPosition()));
        int caretX = content.x + painter.textExtent(fontOf(element()), prefix).width;
        if (caretX < rect.right() - 1 && rect.height > 4) {
            painter.drawLine(SuiPoint(caretX, rect.y + 2),
                             SuiPoint(caretX, rect.bottom() - 3), color, 1);
        }
    }
    paintChildren(painter, state);
    painter.popClip();
}

bool SuiTextBoxWidget::onEvent(const SuiEvent& event) {
    SuiElement* element = this->element();
    if (!element) return false;

    if (event.type == SuiEventType::Custom && event.signalName == "textInput") {
        if (event.payload.isString() && !event.payload.asString().empty()) {
            std::string current = text();
            int cursor = cursorPosition();
            std::string inserted = event.payload.asString();
            std::string updated = current.substr(0, static_cast<size_t>(cursor)) +
                                  inserted +
                                  current.substr(static_cast<size_t>(cursor));
            applyTextEdit(this, updated, cursor + static_cast<int>(inserted.size()));
        }
        return true;
    }
    if (event.type == SuiEventType::Custom && event.signalName == "keyPress") {
        std::string current = text();
        int cursor = cursorPosition();
        if (event.payload.isString()) {
            const std::string& key = event.payload.asString();
            if (key == "Backspace") {
                if (cursor > 0) {
                    applyTextEdit(this,
                                  current.substr(0, static_cast<size_t>(cursor - 1)) +
                                      current.substr(static_cast<size_t>(cursor)),
                                  cursor - 1);
                }
            } else if (key == "Delete") {
                if (cursor >= 0 && cursor < static_cast<int>(current.size())) {
                    applyTextEdit(this,
                                  current.substr(0, static_cast<size_t>(cursor)) +
                                      current.substr(static_cast<size_t>(cursor + 1)),
                                  cursor);
                }
            } else if (key == "Left") {
                setCursorPosition(cursor - 1);
            } else if (key == "Right") {
                setCursorPosition(cursor + 1);
            } else if (key == "Home") {
                setCursorPosition(0);
            } else if (key == "End") {
                setCursorPosition(static_cast<int>(current.size()));
            } else if (key.size() == 1) {
                applyTextEdit(this,
                              current.substr(0, static_cast<size_t>(cursor)) + key +
                                  current.substr(static_cast<size_t>(cursor)),
                              cursor + 1);
            }
        } else if (event.payload.isInt()) {
            int code = static_cast<int>(event.payload.asInt());
            if (code == 8) {  // Backspace
                if (cursor > 0) {
                    applyTextEdit(this,
                                  current.substr(0, static_cast<size_t>(cursor - 1)) +
                                      current.substr(static_cast<size_t>(cursor)),
                                  cursor - 1);
                }
            } else if (code == 127) {  // Delete
                if (cursor >= 0 && cursor < static_cast<int>(current.size())) {
                    applyTextEdit(this,
                                  current.substr(0, static_cast<size_t>(cursor)) +
                                      current.substr(static_cast<size_t>(cursor + 1)),
                                  cursor);
                }
            } else if (code >= 32 && code <= 126) {
                std::string ch(1, static_cast<char>(code));
                applyTextEdit(this,
                              current.substr(0, static_cast<size_t>(cursor)) + ch +
                                  current.substr(static_cast<size_t>(cursor)),
                              cursor + 1);
            }
        }
        return true;
    }
    if (event.type == SuiEventType::TextChanged && event.payload.isString()) {
        setText(event.payload.asString());  // commits; handleEvent emits once
        setCursorPosition(static_cast<int>(text().size()));
        return false;
    }
    if (event.type == SuiEventType::Click) {
        // No painter in onEvent: click caret approximates to end-of-text.
        setCursorPosition(static_cast<int>(text().size()));
        return SuiWidget::onEvent(event);
    }
    return SuiWidget::onEvent(event);
}

std::string SuiTextBoxWidget::text() const { return strProp(element(), "text"); }
void SuiTextBoxWidget::setText(const std::string& value) {
    SuiElement* element = this->element();
    if (!element) return;
    element->properties["text"] = SuiValue(value);
    if (element->hasProperty("cursorPosition")) {
        int cursor = element->intProperty("cursorPosition", 0);
        element->properties["cursorPosition"] =
            SuiValue(clampInt(cursor, 0, static_cast<int>(value.size())));
    }
    commitBindings();
}
int SuiTextBoxWidget::cursorPosition() const {
    SuiElement* element = this->element();
    if (!element) return 0;
    int size = static_cast<int>(text().size());
    int cursor = element->hasProperty("cursorPosition")
                     ? element->intProperty("cursorPosition", size)
                     : size;
    return clampInt(cursor, 0, size);
}
void SuiTextBoxWidget::setCursorPosition(int position) {
    SuiElement* element = this->element();
    if (!element) return;
    element->properties["cursorPosition"] =
        SuiValue(clampInt(position, 0, static_cast<int>(text().size())));
}

// --- ComboBox ---------------------------------------------------------------

SuiComboBoxWidget::SuiComboBoxWidget(SuiElement* element) : SuiWidget(element) {}
void SuiComboBoxWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    std::string shown = text();
    const int arrowZone = 16;
    SuiRect textRect(rect.x + 4, rect.y,
                     rect.width > arrowZone + 4 ? rect.width - arrowZone - 4 : rect.width,
                     rect.height);
    drawTextIn(painter, textRect, fontOf(element()),
               fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
               shown, textOptionsOf(element(), SuiTextAlign::Left));
    if (rect.width > arrowZone) {
        drawChevronDown(painter, rect.right() - arrowZone / 2, rect.y + rect.height / 2,
                        SuiColor(80, 80, 80));
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiComboBoxWidget::itemCount() const { return itemsCountOf(element()); }
int SuiComboBoxWidget::selectedIndex() const {
    return selectedIndexFor(element(), itemCount());
}
void SuiComboBoxWidget::setSelectedIndex(int index) {
    setSelectedIndexImpl(this, index, itemCount());
}
std::string SuiComboBoxWidget::text() const {
    int index = selectedIndex();
    if (index >= 0) return itemText(itemValueAt(element(), index));
    return strProp(element(), "text");
}

// --- CheckBox / RadioButton -------------------------------------------------

SuiCheckBoxWidget::SuiCheckBoxWidget(SuiElement* element) : SuiWidget(element) {}
void SuiCheckBoxWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    int box = rect.height - 4;
    if (box > 13) box = 13;
    if (box < 1) box = 1;
    SuiRect boxRect(rect.x + 2, rect.y + (rect.height - box) / 2, box, box);
    SuiColor boxFill = state.checked
                           ? (state.enabled ? SuiColor(46, 124, 214) : SuiColor(150, 150, 150))
                           : (state.enabled ? SuiColor::white() : SuiColor(240, 240, 240));
    painter.fillRoundedRect(boxRect, boxFill, 2);
    painter.drawRoundedBorder(boxRect,
                              element()->hasProperty("borderColor")
                                  ? element()->colorProperty("borderColor", SuiColor(120, 120, 120))
                                  : SuiColor(120, 120, 120),
                              1, 2);
    if (state.checked && box >= 6) {
        SuiColor mark = SuiColor::white();
        painter.drawLine(SuiPoint(boxRect.x + 2, boxRect.y + box / 2),
                         SuiPoint(boxRect.x + box / 2 - 1, boxRect.bottom() - 3), mark, 2);
        painter.drawLine(SuiPoint(boxRect.x + box / 2 - 1, boxRect.bottom() - 3),
                         SuiPoint(boxRect.right() - 3, boxRect.y + 2), mark, 2);
    }
    SuiRect textRect(boxRect.right() + 4, rect.y,
                     rect.right() - (boxRect.right() + 4), rect.height);
    drawTextIn(painter, textRect, fontOf(element()),
               fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
               strProp(element(), "text"), textOptionsOf(element(), SuiTextAlign::Left));
    paintChildren(painter, state);
    painter.popClip();
}
bool SuiCheckBoxWidget::isChecked() const {
    return element() ? element()->checked : false;
}
void SuiCheckBoxWidget::setChecked(bool value) {
    SuiElement* element = this->element();
    if (!element) return;
    bool changed = element->checked != value;
    setCheckedField(element, value);
    if (changed) dispatchSignal(SuiEventType::Toggled, SuiValue(value));
    commitBindings();
}
std::string SuiCheckBoxWidget::text() const { return strProp(element(), "text"); }

SuiRadioButtonWidget::SuiRadioButtonWidget(SuiElement* element) : SuiWidget(element) {}
void SuiRadioButtonWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    int box = rect.height - 4;
    if (box > 13) box = 13;
    if (box < 1) box = 1;
    SuiRect boxRect(rect.x + 2, rect.y + (rect.height - box) / 2, box, box);
    painter.fillRoundedRect(boxRect, SuiColor::white(), box / 2);
    painter.drawRoundedBorder(boxRect, SuiColor(120, 120, 120), 1, box / 2);
    if (state.checked && box >= 6) {
        int inner = box - 6;
        SuiRect innerRect(boxRect.x + 3, boxRect.y + 3, inner, inner);
        painter.fillRoundedRect(innerRect,
                                state.enabled ? SuiColor(46, 124, 214)
                                              : SuiColor(150, 150, 150),
                                inner / 2);
    }
    SuiRect textRect(boxRect.right() + 4, rect.y,
                     rect.right() - (boxRect.right() + 4), rect.height);
    drawTextIn(painter, textRect, fontOf(element()),
               fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
               strProp(element(), "text"), textOptionsOf(element(), SuiTextAlign::Left));
    paintChildren(painter, state);
    painter.popClip();
}
bool SuiRadioButtonWidget::isChecked() const {
    return element() ? element()->checked : false;
}
void SuiRadioButtonWidget::setChecked(bool value) {
    SuiElement* element = this->element();
    if (!element) return;
    bool changed = element->checked != value;
    if (value) uncheckRadioSiblings(element);
    setCheckedField(element, value);
    if (changed) dispatchSignal(SuiEventType::Toggled, SuiValue(value));
    commitBindings();
}
std::string SuiRadioButtonWidget::text() const { return strProp(element(), "text"); }

// --- Slider / SpinBox -------------------------------------------------------

SuiSliderWidget::SuiSliderWidget(SuiElement* element) : SuiWidget(element) {}
void SuiSliderWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    int minimum = rangeMinimumOf(element());
    int maximum = rangeMaximumOf(element());
    double fraction = maximum > minimum
                          ? static_cast<double>(value() - minimum) / (maximum - minimum)
                          : 0.0;
    SuiColor track = SuiColor(180, 180, 180);
    SuiColor thumb = state.enabled ? SuiColor(225, 225, 225) : SuiColor(235, 235, 235);
    if (isVerticalOf(element())) {
        int cx = rect.x + rect.width / 2;
        painter.drawLine(SuiPoint(cx, rect.y + 2), SuiPoint(cx, rect.bottom() - 3), track, 3);
        int thumbH = 12;
        int thumbW = rect.width > 6 ? rect.width - 4 : rect.width;
        int cy = rect.y + 2 + static_cast<int>((1.0 - fraction) *
                                               (rect.height - 4 - thumbH >= 0
                                                    ? rect.height - 4 - thumbH
                                                    : 0));
        SuiRect thumbRect(cx - thumbW / 2, cy, thumbW, thumbH);
        painter.fillRoundedRect(thumbRect, thumb, 3);
        painter.drawRoundedBorder(thumbRect, SuiColor(140, 140, 140), 1, 3);
    } else {
        int cy = rect.y + rect.height / 2;
        painter.drawLine(SuiPoint(rect.x + 2, cy), SuiPoint(rect.right() - 3, cy), track, 3);
        int thumbW = 12;
        int thumbH = rect.height > 6 ? rect.height - 4 : rect.height;
        int span = rect.width - 4 - thumbW;
        int cx = rect.x + 2 + static_cast<int>(fraction * (span > 0 ? span : 0));
        SuiRect thumbRect(cx, rect.y + (rect.height - thumbH) / 2, thumbW, thumbH);
        painter.fillRoundedRect(thumbRect, thumb, 3);
        painter.drawRoundedBorder(thumbRect, SuiColor(140, 140, 140), 1, 3);
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiSliderWidget::value() const {
    int minimum = rangeMinimumOf(element());
    return clampInt(intProp(element(), "value", minimum), minimum,
                    rangeMaximumOf(element()));
}
void SuiSliderWidget::setValue(int v) {
    SuiElement* element = this->element();
    if (!element) return;
    int clamped = clampInt(v, rangeMinimumOf(element), rangeMaximumOf(element));
    if (clamped == value()) {
        element->properties["value"] = SuiValue(clamped);
        return;
    }
    element->properties["value"] = SuiValue(clamped);
    dispatchSignal(SuiEventType::ValueChanged, SuiValue(clamped));
    commitBindings();
}
int SuiSliderWidget::minimum() const { return rangeMinimumOf(element()); }
int SuiSliderWidget::maximum() const { return rangeMaximumOf(element()); }

SuiSpinBoxWidget::SuiSpinBoxWidget(SuiElement* element) : SuiWidget(element) {}
void SuiSpinBoxWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    const int strip = 16;
    if (rect.width > strip) {
        int stripX = rect.right() - strip;
        painter.drawLine(SuiPoint(stripX, rect.y), SuiPoint(stripX, rect.bottom() - 1),
                         SuiColor(180, 180, 180), 1);
        int midY = rect.y + rect.height / 2;
        drawChevronUp(painter, stripX + strip / 2, rect.y + rect.height / 4,
                      SuiColor(80, 80, 80));
        drawChevronDown(painter, stripX + strip / 2, midY + rect.height / 4,
                        SuiColor(80, 80, 80));
        SuiRect textRect(rect.x + 4, rect.y, rect.width - strip - 4, rect.height);
        std::ostringstream stream;
        stream << value();
        drawTextIn(painter, textRect, fontOf(element()),
                   fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
                   stream.str(), textOptionsOf(element(), SuiTextAlign::Left));
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiSpinBoxWidget::value() const {
    int minimum = rangeMinimumOf(element());
    return clampInt(intProp(element(), "value", minimum), minimum,
                    rangeMaximumOf(element()));
}
void SuiSpinBoxWidget::setValue(int v) {
    SuiElement* element = this->element();
    if (!element) return;
    int clamped = clampInt(v, rangeMinimumOf(element), rangeMaximumOf(element));
    if (clamped == value()) {
        element->properties["value"] = SuiValue(clamped);
        return;
    }
    element->properties["value"] = SuiValue(clamped);
    dispatchSignal(SuiEventType::ValueChanged, SuiValue(clamped));
    commitBindings();
}
int SuiSpinBoxWidget::minimum() const { return rangeMinimumOf(element()); }
int SuiSpinBoxWidget::maximum() const { return rangeMaximumOf(element()); }

// List/Tree/Table shells: items read live from "items" prop (no setItems API).

SuiListBoxWidget::SuiListBoxWidget(SuiElement* element) : SuiWidget(element) {}
void SuiListBoxWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    int rh = rowHeightOf(element());
    int count = itemCount();
    int selected = selectedIndex();
    for (int i = 0; i < count; ++i) {
        int rowY = rect.y + i * rh;
        if (rowY >= rect.bottom()) break;
        SuiRect rowRect(rect.x, rowY, rect.width, rh);
        if (i == selected) painter.fillRect(rowRect, SuiColor(204, 229, 255));
        SuiRect textRect(rect.x + 4, rowY, rect.width - 8, rh);
        drawTextIn(painter, textRect, fontOf(element()),
                   fgOf(element(), SuiColor::black()),
                   itemText(itemValueAt(element(), i)),
                   textOptionsOf(element(), SuiTextAlign::Left));
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiListBoxWidget::itemCount() const { return itemsCountOf(element()); }
int SuiListBoxWidget::selectedIndex() const {
    return selectedIndexFor(element(), itemCount());
}
void SuiListBoxWidget::setSelectedIndex(int index) {
    setSelectedIndexImpl(this, index, itemCount());
}

SuiTreeWidget::SuiTreeWidget(SuiElement* element) : SuiWidget(element) {}
void SuiTreeWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    std::vector<TreeFlatRow> rows = treeRowsOf(element());
    int rh = rowHeightOf(element());
    int selected = selectedIndex();
    for (size_t i = 0; i < rows.size(); ++i) {
        int rowY = rect.y + static_cast<int>(i) * rh;
        if (rowY >= rect.bottom()) break;
        SuiRect rowRect(rect.x, rowY, rect.width, rh);
        if (static_cast<int>(i) == selected)
            painter.fillRect(rowRect, SuiColor(204, 229, 255));
        int textX = rect.x + 4 + rows[i].depth * 14;
        if (rows[i].hasChildren) {
            painter.drawLine(SuiPoint(textX, rowY + rh / 2),
                             SuiPoint(textX + 6, rowY + rh / 2), SuiColor(100, 100, 100), 1);
            textX += 8;
        }
        SuiRect textRect(textX, rowY, rect.right() - textX, rh);
        drawTextIn(painter, textRect, fontOf(element()),
                   fgOf(element(), SuiColor::black()), rows[i].label,
                   textOptionsOf(element(), SuiTextAlign::Left));
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiTreeWidget::selectedIndex() const {
    return selectedIndexFor(element(),
                            static_cast<int>(treeRowsOf(element()).size()));
}
void SuiTreeWidget::setSelectedIndex(int index) {
    setSelectedIndexImpl(this, index,
                         static_cast<int>(treeRowsOf(element()).size()));
}
bool SuiTreeWidget::onEvent(const SuiEvent& event) {
    if (event.type == SuiEventType::DoubleClick) {
        SuiElement* element = this->element();
        if (!element || !element->enabled) return false;
        std::vector<TreeFlatRow> rows = treeRowsOf(element);
        int rh = rowHeightOf(element);
        int relY = event.point.y - element->rect.y;
        int index = rh > 0 ? relY / rh : -1;
        if (index < 0 || index >= static_cast<int>(rows.size())) return false;
        if (index != selectedIndex()) setSelectedIndex(index);
        dispatchSignal(SuiEventType::ItemActivated, rows[static_cast<size_t>(index)].value,
                       index);
        return true;
    }
    return SuiWidget::onEvent(event);
}

SuiTableWidget::SuiTableWidget(SuiElement* element) : SuiWidget(element) {}
void SuiTableWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);

    std::vector<std::string> titles;
    std::vector<int> widths;
    const SuiValue* columns = element()->findProperty("columns");
    if (columns && columns->isArray()) {
        for (int i = 0; i < columns->size(); ++i) {
            const SuiValue* column = columns->at(i);
            const SuiValue* titleValue = column ? column->find("title") : NULL;
            titles.push_back(titleValue ? itemText(*titleValue) : "");
            const SuiValue* widthValue = column ? column->find("width") : NULL;
            int w = widthValue ? static_cast<int>(widthValue->asInt(0)) : 0;
            widths.push_back(w > 0 ? w : 0);
        }
    }
    int columnsTotal = 0;
    for (size_t i = 0; i < widths.size(); ++i) columnsTotal += widths[i];
    int rh = rowHeightOf(element());
    int x = rect.x;
    for (size_t c = 0; c < titles.size(); ++c) {
        int w = widths[c] > 0 ? widths[c]
                              : (titles.empty() ? rect.width
                                                : (rect.width - columnsTotal) /
                                                      static_cast<int>(titles.size()));
        if (c + 1 == titles.size()) w = rect.right() - x;
        if (w < 0) w = 0;
        SuiRect headerRect(x, rect.y, w, rh);
        painter.fillRect(headerRect, SuiColor(240, 240, 240));
        SuiRect textRect(x + 4, rect.y, w > 8 ? w - 8 : w, rh);
        drawTextIn(painter, textRect, fontOf(element()),
                   fgOf(element(), SuiColor::black()), titles[c],
                   textOptionsOf(element(), SuiTextAlign::Left));
        x += w;
        if (x >= rect.right()) break;
    }
    painter.drawLine(SuiPoint(rect.x, rect.y + rh - 1),
                     SuiPoint(rect.right() - 1, rect.y + rh - 1), SuiColor(180, 180, 180), 1);

    // Recompute cell x positions identically for body rows.
    std::vector<int> cellX;
    {
        int cx = rect.x;
        int total = 0;
        for (size_t i = 0; i < widths.size(); ++i) total += widths[i];
        for (size_t c = 0; c < titles.size(); ++c) {
            int w = widths[c] > 0 ? widths[c]
                                  : (titles.empty() ? rect.width
                                                    : (rect.width - total) /
                                                          static_cast<int>(titles.size()));
            if (c + 1 == titles.size()) w = rect.right() - cx;
            if (w < 0) w = 0;
            cellX.push_back(cx);
            cx += w;
            if (cx >= rect.right()) break;
        }
    }
    int selected = selectedIndex();
    int rows = rowCount();
    for (int i = 0; i < rows; ++i) {
        int rowY = rect.y + rh + i * rh;
        if (rowY >= rect.bottom()) break;
        if (i == selected) {
            painter.fillRect(SuiRect(rect.x, rowY, rect.width, rh),
                             SuiColor(204, 229, 255));
        }
        SuiValue item = itemValueAt(element(), i);
        for (size_t c = 0; c < cellX.size() && c < titles.size(); ++c) {
            int cellRight = (c + 1 < cellX.size()) ? cellX[c + 1] : rect.right();
            SuiRect cellRect(cellX[c] + 4, rowY, cellRight - cellX[c] - 8, rh);
            drawTextIn(painter, cellRect, fontOf(element()),
                       fgOf(element(), SuiColor::black()),
                       tableCellText(item, static_cast<int>(c), titles[c]),
                       textOptionsOf(element(), SuiTextAlign::Left));
        }
        if (rowY + rh < rect.bottom()) {
            painter.drawLine(SuiPoint(rect.x, rowY + rh - 1),
                             SuiPoint(rect.right() - 1, rowY + rh - 1),
                             SuiColor(220, 220, 220), 1);
        }
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiTableWidget::columnCount() const {
    const SuiValue* columns = element() ? element()->findProperty("columns") : NULL;
    return (columns && columns->isArray()) ? columns->size() : itemsCountOf(element());
}
int SuiTableWidget::rowCount() const { return itemsCountOf(element()); }
int SuiTableWidget::selectedIndex() const {
    return selectedIndexFor(element(), rowCount());
}
void SuiTableWidget::setSelectedIndex(int index) {
    setSelectedIndexImpl(this, index, rowCount());
}

// --- Image / Splitter -------------------------------------------------------

SuiImageWidget::SuiImageWidget(SuiElement* element) : SuiWidget(element) {}
void SuiImageWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::transparent());
    SuiImageRef ref = image();
    if (!ref.isEmpty()) {
        painter.drawImage(rect, ref);
    } else {
        drawBorder(painter, rect, element(), SuiColor::transparent(), false);
    }
    paintChildren(painter, state);
    painter.popClip();
}
SuiImageRef SuiImageWidget::image() const {
    std::string path = strProp(element(), "image");
    if (path.empty()) path = strProp(element(), "icon");
    return SuiImageRef(path);
}
void SuiImageWidget::setImage(const SuiImageRef& ref) {
    if (element()) element()->properties["image"] = SuiValue(ref.path);
}

SuiSplitterWidget::SuiSplitterWidget(SuiElement* element) : SuiWidget(element) {}
void SuiSplitterWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor(220, 220, 220));
    if (isVerticalOf(element())) {
        int cx = rect.x + rect.width / 2;
        painter.drawLine(SuiPoint(cx, rect.y), SuiPoint(cx, rect.bottom() - 1),
                         SuiColor(150, 150, 150), 1);
    } else {
        int cy = rect.y + rect.height / 2;
        painter.drawLine(SuiPoint(rect.x, cy), SuiPoint(rect.right() - 1, cy),
                         SuiColor(150, 150, 150), 1);
    }
    paintChildren(painter, state);
    painter.popClip();
}
bool SuiSplitterWidget::onEvent(const SuiEvent& event) {
    bool isDrag =
        event.type == SuiEventType::Pressed || event.type == SuiEventType::Click ||
        (event.type == SuiEventType::Custom &&
         (event.signalName == "splitterMoved" || event.signalName == "drag"));
    if (!isDrag || !element()) return SuiWidget::onEvent(event);
    int position = isVerticalOf(element()) ? event.point.y : event.point.x;
    if (event.payload.isInt()) position = static_cast<int>(event.payload.asInt());
    else if (event.payload.isNumber())
        position = static_cast<int>(event.payload.asInt());
    dispatchSignal(SuiEventType::ValueChanged, SuiValue(position));
    return true;
}

// --- Tabs -------------------------------------------------------------------

SuiTabWidget::SuiTabWidget(SuiElement* element) : SuiWidget(element) {}
void SuiTabWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) return;
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor(240, 240, 240));
    int pages = pageCount();
    const int stripHeight = 24;
    int current = currentIndex();
    if (pages > 0 && rect.width > 0) {
        int tabWidth = rect.width / pages;
        for (int i = 0; i < pages; ++i) {
            SuiWidget* page = childAt(i);
            SuiRect tabRect(rect.x + i * tabWidth, rect.y,
                            i + 1 == pages ? rect.right() - (rect.x + i * tabWidth)
                                           : tabWidth,
                            stripHeight < rect.height ? stripHeight : rect.height);
            painter.fillRect(tabRect,
                             i == current ? SuiColor::white() : SuiColor(230, 230, 230));
            painter.drawBorder(tabRect, SuiColor(180, 180, 180), 1);
            std::string title;
            if (page && page->element()) {
                title = strProp(page->element(), "text");
                if (title.empty()) title = strProp(page->element(), "title");
                if (title.empty()) title = page->element()->id;
            }
            SuiRect textRect(tabRect.x + 4, tabRect.y,
                             tabRect.width > 8 ? tabRect.width - 8 : tabRect.width,
                             tabRect.height);
            drawTextIn(painter, textRect, fontOf(element()),
                       fgOf(element(), SuiColor::black()), title,
                       textOptionsOf(element(), SuiTextAlign::HCenter));
        }
    }
    // Only current page paints; pages overlap (same content rect from layout).
    if (current >= 0 && current < pages) {
        SuiWidget* page = childAt(current);
        if (page && page->element() && page->element()->visible) {
            page->paint(painter, page->paintState());
        }
    }
    painter.popClip();
}
int SuiTabWidget::pageCount() const { return childCount(); }
int SuiTabWidget::currentIndex() const {
    int pages = pageCount();
    if (pages <= 0) return -1;
    int index = intProp(element(), "value", intProp(element(), "currentIndex", 0));
    return clampInt(index, 0, pages - 1);
}
void SuiTabWidget::setCurrentIndex(int index) {
    SuiElement* element = this->element();
    if (!element) return;
    int pages = pageCount();
    if (pages <= 0) {
        element->properties["value"] = SuiValue(-1);
        element->properties["currentIndex"] = SuiValue(-1);
        return;
    }
    int clamped = clampInt(index, 0, pages - 1);
    if (clamped == currentIndex()) {
        element->properties["value"] = SuiValue(clamped);
        element->properties["currentIndex"] = SuiValue(clamped);
        return;
    }
    element->properties["value"] = SuiValue(clamped);
    element->properties["currentIndex"] = SuiValue(clamped);
    dispatchSignal(SuiEventType::SelectionChanged, SuiValue(clamped), clamped);
    commitBindings();
}

SuiTabPageWidget::SuiTabPageWidget(SuiElement* element) : SuiWidget(element) {}
void SuiTabPageWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor::transparent(), false);
    paintChildren(painter, state);
    painter.popClip();
}

// --- Menus ------------------------------------------------------------------

SuiMenuBarWidget::SuiMenuBarWidget(SuiElement* element) : SuiWidget(element) {}
void SuiMenuBarWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor(240, 240, 240));
    if (!(element() && element()->hasProperty("borderColor"))) {
        painter.drawLine(SuiPoint(rect.x, rect.bottom() - 1),
                         SuiPoint(rect.right() - 1, rect.bottom() - 1),
                         SuiColor(180, 180, 180), 1);
    } else {
        drawBorder(painter, rect, element(), SuiColor::black(), false);
    }
    paintChildren(painter, state);
    painter.popClip();
}

SuiMenuWidget::SuiMenuWidget(SuiElement* element) : SuiWidget(element) {}
void SuiMenuWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    paintChildren(painter, state);
    painter.popClip();
}

SuiMenuItemWidget::SuiMenuItemWidget(SuiElement* element) : SuiWidget(element) {}
void SuiMenuItemWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    if (state.hover || state.pressed) {
        painter.fillRect(rect, state.enabled ? SuiColor(204, 229, 255)
                                             : SuiColor(235, 235, 235));
    } else {
        fillBackground(painter, rect, element(), SuiColor::transparent());
    }
    if (state.checked) {
        painter.drawLine(SuiPoint(rect.x + 3, rect.y + rect.height / 2),
                         SuiPoint(rect.x + 6, rect.bottom() - 4), SuiColor::black(), 1);
        painter.drawLine(SuiPoint(rect.x + 6, rect.bottom() - 4),
                         SuiPoint(rect.x + 10, rect.y + 3), SuiColor::black(), 1);
    }
    SuiRect textRect(rect.x + 16, rect.y,
                     rect.width > 16 ? rect.width - 16 : rect.width, rect.height);
    drawTextIn(painter, textRect, fontOf(element()),
               fgOf(element(), state.enabled ? SuiColor::black() : SuiColor(128, 128, 128)),
               strProp(element(), "text"), textOptionsOf(element(), SuiTextAlign::Left));
    std::string shortcut = strProp(element(), "shortcut");
    if (!shortcut.empty()) {
        SuiRect shortcutRect(rect.x + 16, rect.y,
                             rect.width > 20 ? rect.width - 20 : rect.width, rect.height);
        SuiTextOptions right;
        right.align = SuiTextAlign::Right;
        drawTextIn(painter, shortcutRect, fontOf(element()),
                   fgOf(element(), SuiColor(100, 100, 100)), shortcut, right);
    }
    paintChildren(painter, state);
    painter.popClip();
}
bool SuiMenuItemWidget::isChecked() const {
    return element() ? element()->checked : false;
}
void SuiMenuItemWidget::setChecked(bool value) {
    SuiElement* element = this->element();
    if (!element) return;
    bool changed = element->checked != value;
    setCheckedField(element, value);
    if (changed) dispatchSignal(SuiEventType::Toggled, SuiValue(value));
    commitBindings();
}
std::string SuiMenuItemWidget::text() const { return strProp(element(), "text"); }

// --- ProgressBar / ScrollBar ------------------------------------------------

SuiProgressBarWidget::SuiProgressBarWidget(SuiElement* element) : SuiWidget(element) {}
void SuiProgressBarWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor(235, 235, 235));
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    int minimum = rangeMinimumOf(element());
    int maximum = rangeMaximumOf(element());
    double fraction = maximum > minimum
                          ? static_cast<double>(value() - minimum) / (maximum - minimum)
                          : 0.0;
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    int fillWidth = static_cast<int>(rect.width * fraction);
    if (fillWidth > 0) {
        SuiColor color = fgOf(element(), SuiColor(46, 124, 214));
        SuiRect fillRect(rect.x, rect.y, fillWidth, rect.height);
        int radius = cornerRadiusOf(element());
        if (radius > 0) painter.fillRoundedRect(fillRect, color, radius);
        else painter.fillRect(fillRect, color);
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiProgressBarWidget::value() const {
    int minimum = rangeMinimumOf(element());
    return clampInt(intProp(element(), "value", minimum), minimum,
                    rangeMaximumOf(element()));
}
void SuiProgressBarWidget::setValue(int v) {
    SuiElement* element = this->element();
    if (!element) return;
    int clamped = clampInt(v, rangeMinimumOf(element), rangeMaximumOf(element));
    element->properties["value"] = SuiValue(clamped);
    commitBindings();
}

SuiScrollBarWidget::SuiScrollBarWidget(SuiElement* element) : SuiWidget(element) {}
void SuiScrollBarWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor(235, 235, 235));
    int minimum = rangeMinimumOf(element());
    int maximum = rangeMaximumOf(element());
    int range = maximum - minimum;
    int pageStep = intProp(element(), "pageStep", 10);
    if (pageStep < 1) pageStep = 1;
    double thumbFraction = range > 0 ? static_cast<double>(pageStep) / range : 1.0;
    if (thumbFraction > 1.0) thumbFraction = 1.0;
    if (thumbFraction < 0.0) thumbFraction = 0.0;
    double fraction = range > 0
                          ? static_cast<double>(value() - minimum) / range
                          : 0.0;
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    SuiColor thumbColor = state.enabled ? SuiColor(195, 195, 195) : SuiColor(220, 220, 220);
    if (isVerticalOf(element())) {
        int thumbH = static_cast<int>(rect.height * thumbFraction);
        if (thumbH < 8 && rect.height >= 8) thumbH = 8;
        int span = rect.height - thumbH;
        int thumbY = rect.y + static_cast<int>(fraction * (span > 0 ? span : 0));
        SuiRect thumbRect(rect.x + 1, thumbY, rect.width > 2 ? rect.width - 2 : rect.width,
                          thumbH);
        painter.fillRect(thumbRect, thumbColor);
        painter.drawBorder(thumbRect, SuiColor(160, 160, 160), 1);
    } else {
        int thumbW = static_cast<int>(rect.width * thumbFraction);
        if (thumbW < 8 && rect.width >= 8) thumbW = 8;
        int span = rect.width - thumbW;
        int thumbX = rect.x + static_cast<int>(fraction * (span > 0 ? span : 0));
        SuiRect thumbRect(thumbX, rect.y + 1, thumbW,
                          rect.height > 2 ? rect.height - 2 : rect.height);
        painter.fillRect(thumbRect, thumbColor);
        painter.drawBorder(thumbRect, SuiColor(160, 160, 160), 1);
    }
    paintChildren(painter, state);
    painter.popClip();
}
int SuiScrollBarWidget::value() const {
    int minimum = rangeMinimumOf(element());
    return clampInt(intProp(element(), "value", minimum), minimum,
                    rangeMaximumOf(element()));
}
void SuiScrollBarWidget::setValue(int v) {
    SuiElement* element = this->element();
    if (!element) return;
    int clamped = clampInt(v, rangeMinimumOf(element), rangeMaximumOf(element));
    if (clamped == value()) {
        element->properties["value"] = SuiValue(clamped);
        return;
    }
    element->properties["value"] = SuiValue(clamped);
    dispatchSignal(SuiEventType::ValueChanged, SuiValue(clamped));
    commitBindings();
}
int SuiScrollBarWidget::minimum() const { return rangeMinimumOf(element()); }
int SuiScrollBarWidget::maximum() const { return rangeMaximumOf(element()); }

// --- WebViewPlaceholder / Spacer --------------------------------------------

SuiWebViewPlaceholderWidget::SuiWebViewPlaceholderWidget(SuiElement* element)
    : SuiWidget(element) {}
void SuiWebViewPlaceholderWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element() || !state.visible) return;
    const SuiRect rect = element()->rect;
    if (rect.isEmpty()) { paintChildren(painter, state); return; }
    painter.pushClip(rect);
    fillBackground(painter, rect, element(), SuiColor::white());
    drawBorder(painter, rect, element(), SuiColor(160, 160, 160), true);
    std::string label = strProp(element(), "placeholderText");
    if (label.empty()) label = strProp(element(), "text");
    SuiTextOptions options = textOptionsOf(element(), SuiTextAlign::HCenter);
    if (!element()->hasProperty("textAlign")) options.align = SuiTextAlign::HCenter;
    if (!element()->hasProperty("wordWrap")) options.wordWrap = true;
    SuiRect textRect(rect.x + 8, rect.y,
                     rect.width > 16 ? rect.width - 16 : rect.width, rect.height);
    drawTextIn(painter, textRect, fontOf(element()),
               fgOf(element(), SuiColor(100, 100, 100)), label, options);
    paintChildren(painter, state);
    painter.popClip();
}
std::string SuiWebViewPlaceholderWidget::url() const {
    return strProp(element(), "url");
}

SuiSpacerWidget::SuiSpacerWidget(SuiElement* element) : SuiWidget(element) {}
void SuiSpacerWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    (void)painter;
    (void)state;
    // No-op by contract (Sui.h): spacers occupy layout space only.
}

} // namespace UI
} // namespace RobloxPlatform
