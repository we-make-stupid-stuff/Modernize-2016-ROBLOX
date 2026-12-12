// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiLayout.cpp - box layout solver (explicit>anchor>weight).
//
//	TODOS: textAdvance width hint (Rowan).
// ================================

// fromValue owned by SuiValue.cpp; decode* mirror it (+$vars on compute path).

// Precedence (round-16): explicit>weight+anchor-edge, min-wins clamp no-redistribute, floor shares leftover-first, center-floor, text h=lineSpacing>ascent+descent>ink.

#include "RobloxPlatform/ui/Sui.h"

namespace RobloxPlatform {
namespace UI {

namespace {

// Integer helpers.
int clampAtLeast(int v, int lo) { return v < lo ? lo : v; }
int clampAtMost(int v, int hi) { return v > hi ? hi : v; }

// floor(v / 2) for possibly-negative v (center alignment).
int floorDiv2(int v) {
    return v >= 0 ? v / 2 : -((-v + 1) / 2);
}

// Extract the name from an exact "$name" string. Returns false otherwise.
bool varNameOf(const std::string& text, std::string& name) {
    if (text.size() < 2 || text[0] != '$') return false;
    char first = text[1];
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') ||
          first == '_')) {
        return false;
    }
    for (size_t i = 2; i < text.size(); ++i) {
        char c = text[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    name = text.substr(1);
    return true;
}

// Follow "$name" chains (max 16 hops).
const SuiValue* resolveVar(const SuiValue* value, const SuiValue* vars) {
    if (!value || !vars || !value->isString()) return NULL;
    const SuiValue* cur = value;
    for (int hop = 0; hop < 16; ++hop) {
        std::string name;
        if (!cur->isString() || !varNameOf(cur->asString(), name)) return cur;
        if (!vars->isObject()) return NULL;
        const SuiValue* next = vars->find(name);
        if (!next) return NULL;
        cur = next;
    }
    return NULL;  // hop limit / cycle
}

// Integer leaf with optional $var resolution (compute-with-vars path only).
bool intLeaf(const SuiValue* value, const SuiValue* vars, int& out) {
    if (!value) return false;
    const SuiValue* v = value;
    if (value->isString()) {
        v = resolveVar(value, vars);
        if (!v) return false;
    }
    if (!v->isNumber()) return false;
    out = static_cast<int>(v->asInt(0));
    return true;
}

bool stringLeaf(const SuiValue* value, const SuiValue* vars, std::string& out) {
    if (!value) return false;
    const SuiValue* v = value;
    if (value->isString()) {
        const SuiValue* r = resolveVar(value, vars);
        v = r ? r : value;
        if (!v->isString()) {
            out = std::string();
            return false;
        }
    }
    if (!v->isString()) return false;
    out = v->asString();
    return true;
}

// Read an int property (default when absent / non-numeric / unresolved $).
int intPropertyResolved(const SuiElement& el, const char* key, int def,
                        const SuiValue* vars) {
    const SuiValue* v = el.findProperty(key);
    int out = def;
    if (v && intLeaf(v, vars, out)) return out;
    return def;
}

std::string stringPropertyResolved(const SuiElement& el, const char* key,
                                   const SuiValue* vars) {
    const SuiValue* v = el.findProperty(key);
    std::string out;
    if (v && stringLeaf(v, vars, out)) return out;
    return std::string();
}

int explicitWidth(const SuiElement& el, const SuiValue* vars) {
    return intPropertyResolved(el, "width", -1, vars);
}
int explicitHeight(const SuiElement& el, const SuiValue* vars) {
    return intPropertyResolved(el, "height", -1, vars);
}

// Clamp one axis: max first, then min wins.
int clampAxisSize(int size, const SuiElement& el, bool widthAxis,
                  const SuiValue* vars) {
    size = clampAtLeast(size, 0);
    const char* maxKey = widthAxis ? "maxWidth" : "maxHeight";
    const char* minKey = widthAxis ? "minWidth" : "minHeight";
    int maxV = intPropertyResolved(el, maxKey, -1, vars);
    int minV = intPropertyResolved(el, minKey, -1, vars);
    if (maxV >= 0) size = clampAtMost(size, maxV);
    if (minV >= 0) size = clampAtLeast(size, minV);
    return size;
}

SuiSize clampSize(const SuiSize& size, const SuiElement& el,
                  const SuiValue* vars) {
    return SuiSize(clampAxisSize(size.width, el, true, vars),
                   clampAxisSize(size.height, el, false, vars));
}

// Decoders: out unchanged on failure.
bool decodeAnchor(const SuiValue& value, const SuiValue* vars, SuiAnchor& out) {
    const SuiValue* v = &value;
    if (value.isString()) {
        v = resolveVar(&value, vars);
        if (!v) return false;
    }
    if (!v->isObject()) return false;
    SuiAnchor result;  // missing keys default to 0
    const char* keys[4] = {"left", "top", "right", "bottom"};
    int* fields[4] = {&result.left, &result.top, &result.right, &result.bottom};
    for (int i = 0; i < 4; ++i) {
        const SuiValue* leaf = v->find(keys[i]);
        if (!leaf) continue;
        if (!intLeaf(leaf, vars, *fields[i])) return false;
    }
    out = result;
    return true;
}

bool decodeBoxLayout(const SuiValue& value, const SuiValue* vars,
                     SuiBoxLayout& out) {
    const SuiValue* v = &value;
    if (value.isString()) {
        v = resolveVar(&value, vars);
        if (!v) return false;
    }
    if (!v->isObject()) return false;
    SuiBoxLayout result;  // defaults: Vertical, spacing 0, margins 0
    const SuiValue* orient = v->find("orientation");
    if (orient) {
        std::string s;
        if (!stringLeaf(orient, vars, s)) return false;
        if (s == "horizontal") {
            result.orientation = SuiOrientation::Horizontal;
        } else if (s == "vertical") {
            result.orientation = SuiOrientation::Vertical;
        } else {
            return false;
        }
    }
    const SuiValue* spacing = v->find("spacing");
    if (spacing && !intLeaf(spacing, vars, result.spacing)) return false;
    const SuiValue* margins = v->find("margins");
    if (margins) {
        const SuiValue* m = margins;
        if (margins->isString()) {
            m = resolveVar(margins, vars);
            if (!m) return false;
        }
        if (!m->isArray() || m->size() != 4) return false;
        int vals[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            if (!intLeaf(m->at(i), vars, vals[i])) return false;
        }
        result.margins = SuiMargins(vals[0], vals[1], vals[2], vals[3]);
    }
    out = result;
    return true;
}

bool decodeBoxItem(const SuiValue& value, const SuiValue* vars,
                   SuiBoxItem& out) {
    const SuiValue* v = &value;
    if (value.isString()) {
        v = resolveVar(&value, vars);
        if (!v) return false;
    }
    if (!v->isObject()) return false;
    SuiBoxItem result;  // defaults: weight 0, align Stretch
    const SuiValue* weight = v->find("weight");
    if (weight && !intLeaf(weight, vars, result.weight)) return false;
    const SuiValue* align = v->find("align");
    if (align) {
        std::string s;
        if (!stringLeaf(align, vars, s)) return false;
        if (s == "start") {
            result.align = SuiAlign::Start;
        } else if (s == "center") {
            result.align = SuiAlign::Center;
        } else if (s == "end") {
            result.align = SuiAlign::End;
        } else if (s == "stretch") {
            result.align = SuiAlign::Stretch;
        } else {
            return false;
        }
    }
    out = result;
    return true;
}

// Property wins if valid; else element field.
SuiAnchor effectiveAnchor(const SuiElement& el, const SuiValue* vars) {
    const SuiValue* p = el.findProperty("anchor");
    if (p) {
        SuiAnchor decoded;
        if (decodeAnchor(*p, vars, decoded)) return decoded;
    }
    return el.anchor;
}

SuiBoxItem effectiveBoxItem(const SuiElement& el, const SuiValue* vars) {
    const SuiValue* p = el.findProperty("layoutItem");
    if (p) {
        SuiBoxItem decoded;
        if (decodeBoxItem(*p, vars, decoded)) return decoded;
    }
    return el.boxItem;
}

bool effectiveBoxLayout(const SuiElement& el, const SuiValue* vars,
                        SuiBoxLayout& out) {
    const SuiValue* p = el.findProperty("boxLayout");
    if (p && decodeBoxLayout(*p, vars, out)) return true;
    if (el.hasBoxLayout) {
        out = el.boxLayout;
        return true;
    }
    return false;
}

// Size hints.
SuiFont fontForElement(const SuiElement& el, const SuiValue* vars) {
    const SuiValue* p = el.findProperty("font");
    if (p && vars) {
        const SuiValue* r = resolveVar(p, vars);
        if (r && r->isObject()) return SuiFont::fontFromValue(*r, SuiFont());
    }
    return el.fontProperty(SuiFont());
}

SuiSize sizeHintInternal(const SuiElement& el, SuiPainter* painter,
                         const SuiValue* vars);

// Height: lineSpacing > ascent+descent > ink.
int textLineHeight(SuiPainter* painter, const SuiFont& font, int inkHeight) {
    const int spacing = painter->lineSpacing(font);
    if (spacing > 0) return spacing;
    const int ascentDescent =
        painter->fontAscent(font) + painter->fontDescent(font);
    if (ascentDescent > 0) return ascentDescent;
    return clampAtLeast(inkHeight, 0);
}

// Container intrinsic hint.
SuiSize containerHint(const SuiElement& el, SuiPainter* painter,
                      const SuiValue* vars) {
    SuiSize hint(0, 0);
    const int n = el.childCount();
    if (n == 0) return hint;
    const bool horiz = el.hasBoxLayout || el.hasProperty("boxLayout");
    SuiBoxLayout box;
    if (horiz && effectiveBoxLayout(el, vars, box)) {
        const bool horizontal = box.orientation == SuiOrientation::Horizontal;
        const int spacing = clampAtLeast(box.spacing, 0);
        int mainSum = 0;
        int mainMargins = horizontal
                              ? box.margins.left + box.margins.right
                              : box.margins.top + box.margins.bottom;
        int crossMargins = horizontal
                               ? box.margins.top + box.margins.bottom
                               : box.margins.left + box.margins.right;
        int crossMax = 0;
        for (int i = 0; i < n; ++i) {
            SuiSize cs = sizeHintInternal(*el.children[static_cast<size_t>(i)],
                                          painter, vars);
            int childMain = horizontal ? cs.width : cs.height;
            int childCross = horizontal ? cs.height : cs.width;
            mainSum += childMain;
            if (childCross > crossMax) crossMax = childCross;
        }
        int mainHint = mainMargins + mainSum +
                       (n > 1 ? spacing * (n - 1) : 0);
        int crossHint = crossMargins + crossMax;
        hint = horizontal ? SuiSize(mainHint, crossHint)
                          : SuiSize(crossHint, mainHint);
        return hint;
    }
    // Anchor container: explicit size drops trailing offset.
    for (int i = 0; i < n; ++i) {
        const SuiElement& child = *el.children[static_cast<size_t>(i)];
        SuiSize cs = sizeHintInternal(child, painter, vars);
        SuiAnchor a = effectiveAnchor(child, vars);
        int candW = a.left + cs.width +
                    (explicitWidth(child, vars) >= 0 ? 0 : a.right);
        int candH = a.top + cs.height +
                    (explicitHeight(child, vars) >= 0 ? 0 : a.bottom);
        if (candW > hint.width) hint.width = candW;
        if (candH > hint.height) hint.height = candH;
    }
    return hint;
}

SuiSize sizeHintInternal(const SuiElement& el, SuiPainter* painter,
                         const SuiValue* vars) {
    const int ew = explicitWidth(el, vars);
    const int eh = explicitHeight(el, vars);
    SuiSize hint(0, 0);

    if (painter) {
        // Text: width=extent, height=line height; runs summed.
        SuiSize textSize(0, 0);
        bool haveText = false;
        const SuiValue* runsProp = el.findProperty("runs");
        const SuiValue* runs = runsProp;
        if (runsProp && runsProp->isString()) {
            runs = resolveVar(runsProp, vars);
        }
        if (el.type == SuiElementType::Label && runs && runs->isArray() &&
            runs->size() > 0) {
            const SuiFont baseFont = fontForElement(el, vars);
            int w = 0;
            int h = 0;
            for (int i = 0; i < runs->size(); ++i) {
                const SuiValue* run = runs->at(i);
                if (!run || !run->isObject()) continue;
                std::string runText;
                const SuiValue* rt = run->find("text");
                if (rt) stringLeaf(rt, vars, runText);
                SuiFont runFont = baseFont;
                const SuiValue* rf = run->find("font");
                if (rf) {
                    const SuiValue* rfr = rf->isString() ? resolveVar(rf, vars) : rf;
                    if (rfr && rfr->isObject()) {
                        runFont = SuiFont::fontFromValue(*rfr, baseFont);
                    }
                }
                SuiSize ext = painter->textExtent(runFont, runText);
                w += clampAtLeast(ext.width, 0);
                if (!runText.empty()) {
                    const int lineHeight =
                        textLineHeight(painter, runFont, ext.height);
                    if (lineHeight > h) h = lineHeight;
                }
                haveText = true;
            }
            textSize = SuiSize(w, h);
        } else {
            std::string text = stringPropertyResolved(el, "text", vars);
            if (el.type == SuiElementType::TextBox && text.empty()) {
                text = stringPropertyResolved(el, "placeholder", vars);
            }
            if (!text.empty()) {
                const SuiFont textFont = fontForElement(el, vars);
                SuiSize ext = painter->textExtent(textFont, text);
                textSize = SuiSize(
                    clampAtLeast(ext.width, 0),
                    textLineHeight(painter, textFont, ext.height));
                haveText = true;
            }
        }
        // Image/icon extent.
        std::string imagePath = stringPropertyResolved(el, "icon", vars);
        if (imagePath.empty()) {
            imagePath = stringPropertyResolved(el, "image", vars);
        }
        SuiSize imageSize(0, 0);
        if (!imagePath.empty()) {
            imageSize = painter->imageSize(SuiImageRef(imagePath));
            imageSize.width = clampAtLeast(imageSize.width, 0);
            imageSize.height = clampAtLeast(imageSize.height, 0);
        }
        if (haveText || !imageSize.isEmpty() || imageSize.width > 0 ||
            imageSize.height > 0) {
            hint.width = textSize.width + imageSize.width;
            hint.height = textSize.height > imageSize.height
                              ? textSize.height
                              : imageSize.height;
        }
    }

    // Container intrinsic size fills any axis without an explicit size.
    if (el.childCount() > 0 && (ew < 0 || eh < 0)) {
        SuiSize ch = containerHint(el, painter, vars);
        if (ew < 0) hint.width = ch.width;
        if (eh < 0) hint.height = ch.height;
    }

    // Explicit size wins per axis, then min/max clamp.
    if (ew >= 0) hint.width = ew;
    if (eh >= 0) hint.height = eh;
    return clampSize(hint, el, vars);
}

// Anchor rect core.
SuiRect anchorRectInternal(const SuiRect& parentRect, const SuiElement& child,
                           const SuiValue* vars) {
    SuiAnchor a = effectiveAnchor(child, vars);
    const int ew = explicitWidth(child, vars);
    const int eh = explicitHeight(child, vars);
    const int x = parentRect.x + a.left;
    const int y = parentRect.y + a.top;
    int w = ew >= 0 ? ew : parentRect.width - a.left - a.right;
    int h = eh >= 0 ? eh : parentRect.height - a.top - a.bottom;
    SuiSize clamped = clampSize(SuiSize(w, h), child, vars);
    return SuiRect(x, y, clamped.width, clamped.height);
}

// Recursive layout.
void layoutChildrenInternal(SuiElement& parent, SuiPainter* painter,
                            const SuiValue* vars) {
    const int n = parent.childCount();
    SuiBoxLayout box;
    const bool useBox = effectiveBoxLayout(parent, vars, box);

    if (!useBox) {
        for (int i = 0; i < n; ++i) {
            SuiElement& child = *parent.children[static_cast<size_t>(i)];
            child.rect = anchorRectInternal(parent.rect, child, vars);
            layoutChildrenInternal(child, painter, vars);
        }
        return;
    }

    const bool horizontal = box.orientation == SuiOrientation::Horizontal;
    const int spacing = clampAtLeast(box.spacing, 0);
    const SuiRect content = parent.rect.inset(box.margins);
    const int contentMainStart = horizontal ? content.x : content.y;
    const int contentMain = horizontal ? content.width : content.height;
    const int contentCrossStart = horizontal ? content.y : content.x;
    const int contentCross = horizontal ? content.height : content.width;

    struct Plan {
        int mainSize;
        int crossExplicit;
        int hintMain;
        int hintCross;
        int weight;
        int category;  // 0 fixed, 1 weighted, 2 hint
        SuiAlign align;
    };
    // First pass: sizes before rects.
    std::vector<Plan> plans;
    plans.reserve(static_cast<size_t>(n > 0 ? n : 0));

    int64_t totalSpacing =
        spacing * static_cast<int64_t>(n > 1 ? n - 1 : 0);
    int64_t consumed = totalSpacing;
    int64_t totalWeight = 0;
    int weightedCount = 0;

    for (int i = 0; i < n; ++i) {
        const SuiElement& child = *parent.children[static_cast<size_t>(i)];
        SuiBoxItem item = effectiveBoxItem(child, vars);
        const int ew = explicitWidth(child, vars);
        const int eh = explicitHeight(child, vars);
        const int explMain = horizontal ? ew : eh;
        const int explCross = horizontal ? eh : ew;
        SuiSize hint = sizeHintInternal(child, painter, vars);

        Plan plan;
        plan.mainSize = 0;
        plan.crossExplicit = explCross;
        plan.hintMain = horizontal ? hint.width : hint.height;
        plan.hintCross = horizontal ? hint.height : hint.width;
        plan.weight = clampAtLeast(item.weight, 0);
        plan.align = item.align;

        if (explMain >= 0) {
            plan.category = 0;  // fixed: explicit wins over weight
            // Main axis is width for Horizontal, height for Vertical.
            plan.mainSize = clampAxisSize(explMain, child, horizontal, vars);
        } else if (plan.weight > 0) {
            plan.category = 1;
            totalWeight += plan.weight;
            ++weightedCount;
            plan.mainSize = 0;  // filled below
        } else {
            plan.category = 2;
            plan.mainSize = plan.hintMain;  // already min/max clamped
        }
        if (plan.category != 1) consumed += plan.mainSize;
        plans.push_back(plan);
    }

    if (weightedCount > 0 && totalWeight > 0) {
        int64_t remaining = static_cast<int64_t>(contentMain) - consumed;
        if (remaining < 0) remaining = 0;
        int64_t distributed = 0;
        std::vector<int64_t> shares(static_cast<size_t>(weightedCount), 0);
        int wi = 0;
        for (int i = 0; i < n; ++i) {
            if (plans[static_cast<size_t>(i)].category != 1) continue;
            int64_t share = (remaining * plans[static_cast<size_t>(i)].weight) /
                            totalWeight;
            shares[static_cast<size_t>(wi)] = share;
            distributed += share;
            ++wi;
        }
        // Leftover px to first weighted children.
        int64_t leftover = remaining - distributed;
        for (int64_t k = 0; leftover > 0 && k < weightedCount; ++k) {
            shares[static_cast<size_t>(k)] += 1;
            --leftover;
        }
        wi = 0;
        for (int i = 0; i < n; ++i) {
            if (plans[static_cast<size_t>(i)].category != 1) continue;
            const SuiElement& child =
                *parent.children[static_cast<size_t>(i)];
            int64_t share = shares[static_cast<size_t>(wi)];
            plans[static_cast<size_t>(i)].mainSize = clampAxisSize(
                static_cast<int>(share), child, horizontal, vars);
            ++wi;
        }
    }

    int64_t cursor = contentMainStart;
    for (int i = 0; i < n; ++i) {
        SuiElement& child = *parent.children[static_cast<size_t>(i)];
        const Plan& plan = plans[static_cast<size_t>(i)];
        const int mainPos = static_cast<int>(cursor);
        const int mainSize = plan.mainSize;

        int crossSizeRaw;
        if (plan.align == SuiAlign::Stretch) {
            crossSizeRaw = contentCross;  // clamped inside clampAxisSize
        } else if (plan.crossExplicit >= 0) {
            crossSizeRaw = plan.crossExplicit;
        } else {
            crossSizeRaw = plan.hintCross;
        }
        // Cross axis is width for Vertical, height for Horizontal.
        const int crossSize =
            clampAxisSize(crossSizeRaw, child, !horizontal, vars);
        int crossPos;
        if (plan.align == SuiAlign::Center) {
            crossPos = contentCrossStart + floorDiv2(contentCross - crossSize);
        } else if (plan.align == SuiAlign::End) {
            crossPos = contentCrossStart + contentCross - crossSize;
        } else {  // Start and Stretch pin to the content cross start
            crossPos = contentCrossStart;
        }

        if (horizontal) {
            child.rect = SuiRect(mainPos, crossPos, mainSize, crossSize);
        } else {
            child.rect = SuiRect(crossPos, mainPos, crossSize, mainSize);
        }
        cursor += mainSize + spacing;
        layoutChildrenInternal(child, painter, vars);
    }
}

}  // namespace

// fromValue owned by SuiValue.cpp; decode* mirror it above.

// SuiLayoutSolver.
SuiLayoutSolver::SuiLayoutSolver() {}

void SuiLayoutSolver::compute(SuiElement& root, const SuiRect& rootRect,
                              const SuiValue& vars, SuiPainter* metricsPainter) {
    root.rect = SuiRect(rootRect.x, rootRect.y,
                        clampAtLeast(rootRect.width, 0),
                        clampAtLeast(rootRect.height, 0));
    layoutChildrenInternal(root, metricsPainter, &vars);
}

void SuiLayoutSolver::compute(SuiElement& root, const SuiRect& rootRect) {
    root.rect = SuiRect(rootRect.x, rootRect.y,
                        clampAtLeast(rootRect.width, 0),
                        clampAtLeast(rootRect.height, 0));
    layoutChildrenInternal(root, NULL, NULL);
}

void SuiLayoutSolver::layoutChildren(SuiElement& parent,
                                     SuiPainter* metricsPainter) {
    // parent.rect is used as-is (compute() is the usual way to set it).
    layoutChildrenInternal(parent, metricsPainter, NULL);
}

SuiRect SuiLayoutSolver::anchorRect(const SuiRect& parentRect,
                                    const SuiElement& child) const {
    return anchorRectInternal(parentRect, child, NULL);
}

SuiSize SuiLayoutSolver::sizeHint(const SuiElement& element,
                                  SuiPainter* metricsPainter) const {
    return sizeHintInternal(element, metricsPainter, NULL);
}

bool SuiLayoutSolver::boxLayoutFromElement(const SuiElement& container,
                                           SuiBoxLayout& out) {
    const SuiValue* p = container.findProperty("boxLayout");
    if (p) return decodeBoxLayout(*p, NULL, out);
    if (container.hasBoxLayout) {
        out = container.boxLayout;
        return true;
    }
    return false;
}

bool SuiLayoutSolver::anchorFromElement(const SuiElement& element,
                                        SuiAnchor& out) {
    const SuiValue* p = element.findProperty("anchor");
    if (p) return decodeAnchor(*p, NULL, out);
    out = element.anchor;  // field fallback; no declared property
    return false;
}

bool SuiLayoutSolver::boxItemFromElement(const SuiElement& element,
                                         SuiBoxItem& out) {
    const SuiValue* p = element.findProperty("layoutItem");
    if (p) return decodeBoxItem(*p, NULL, out);
    out = element.boxItem;  // field fallback; no declared property
    return false;
}

} // namespace UI
} // namespace RobloxPlatform
