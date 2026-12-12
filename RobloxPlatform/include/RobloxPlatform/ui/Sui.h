// ================================
// 	ROBLOX ENGINE REWRITE
//
//	Sui.h - Frozen Sui public API (parser/layout/widget/painter contract).
//
//	TODOS: F1-F12 header clarifications pending Rowan.
// ================================

#ifndef ROBLOX_PLATFORM_UI_SUI_H
#define ROBLOX_PLATFORM_UI_SUI_H

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Version macros.
#define SUI_VERSION_MAJOR 1
#define SUI_VERSION_MINOR 0
#define SUI_VERSION_PATCH 0
#define SUI_VERSION "1.0.0"
#define SUI_FORMAT_VERSION 1

// Painter backend tags accepted by SuiWidgetFactory::buildTree.
#define SUI_BACKEND_QT "qt"
#define SUI_BACKEND_NATIVE "native"

namespace RobloxPlatform {
namespace UI {

// Forward declarations (full definitions below, in dependency order).
class SuiElement;
class SuiWidget;
class SuiPainter;
class SuiDocument;
class SuiBinding;

// SuiError: parse/validation diagnostic; line/col 1-based when known, else 0.
struct SuiError {
    std::string message;
    int line;
    int column;
    std::string context;

    SuiError() : line(0), column(0) {}
    SuiError(const std::string& msg, int ln, int col, const std::string& ctx)
        : message(msg), line(ln), column(col), context(ctx) {}
};

// SuiValue: minimal JSON DOM (null/bool/int64/double/string/array/object, map-sorted keys).
enum class SuiValueType {
    Null,
    Bool,
    Int,
    Double,
    String,
    Array,
    Object
};

class SuiValue;
typedef std::vector<SuiValue> SuiArray;
typedef std::map<std::string, SuiValue> SuiObject;

class SuiValue {
public:
    SuiValue() : type_(SuiValueType::Null), bool_(false), int_(0), double_(0.0) {}
    SuiValue(bool value) : type_(SuiValueType::Bool), bool_(value), int_(0), double_(0.0) {}
    SuiValue(int value) : type_(SuiValueType::Int), bool_(false), int_(value), double_(0.0) {}
    SuiValue(int64_t value) : type_(SuiValueType::Int), bool_(false), int_(value), double_(0.0) {}
    SuiValue(double value) : type_(SuiValueType::Double), bool_(false), int_(0), double_(value) {}
    SuiValue(const char* value)
        : type_(SuiValueType::String), bool_(false), int_(0), double_(0.0),
          string_(value ? value : "") {}
    SuiValue(const std::string& value)
        : type_(SuiValueType::String), bool_(false), int_(0), double_(0.0), string_(value) {}

    static SuiValue makeNull() { return SuiValue(); }
    static SuiValue makeArray() {
        SuiValue v; v.type_ = SuiValueType::Array; return v;
    }
    static SuiValue makeObject() {
        SuiValue v; v.type_ = SuiValueType::Object; return v;
    }

    // Type queries.
    SuiValueType type() const { return type_; }
    bool isNull() const { return type_ == SuiValueType::Null; }
    bool isBool() const { return type_ == SuiValueType::Bool; }
    bool isInt() const { return type_ == SuiValueType::Int; }
    bool isDouble() const { return type_ == SuiValueType::Double; }
    bool isNumber() const { return type_ == SuiValueType::Int || type_ == SuiValueType::Double; }
    bool isString() const { return type_ == SuiValueType::String; }
    bool isArray() const { return type_ == SuiValueType::Array; }
    bool isObject() const { return type_ == SuiValueType::Object; }

    // Accessors never throw: wrong type yields default/empty; Int<->Double coerce.
    bool asBool(bool defaultValue = false) const {
        return type_ == SuiValueType::Bool ? bool_ : defaultValue;
    }
    int64_t asInt(int64_t defaultValue = 0) const {
        if (type_ == SuiValueType::Int) return int_;
        if (type_ == SuiValueType::Double) return static_cast<int64_t>(double_);
        return defaultValue;
    }
    double asDouble(double defaultValue = 0.0) const {
        if (type_ == SuiValueType::Double) return double_;
        if (type_ == SuiValueType::Int) return static_cast<double>(int_);
        return defaultValue;
    }
    const std::string& asString() const {
        static const std::string kEmpty;
        return type_ == SuiValueType::String ? string_ : kEmpty;
    }
    std::string asString(const std::string& defaultValue) const {
        return type_ == SuiValueType::String ? string_ : defaultValue;
    }
    const SuiArray& asArray() const {
        static const SuiArray kEmpty;
        return type_ == SuiValueType::Array ? array_ : kEmpty;
    }
    const SuiObject& asObject() const {
        static const SuiObject kEmpty;
        return type_ == SuiValueType::Object ? object_ : kEmpty;
    }

    // Container access. size() is 0 for scalars/null.
    int size() const {
        if (type_ == SuiValueType::Array) return static_cast<int>(array_.size());
        if (type_ == SuiValueType::Object) return static_cast<int>(object_.size());
        if (type_ == SuiValueType::String) return static_cast<int>(string_.size());
        return 0;
    }
    bool empty() const { return size() == 0; }
    const SuiValue* at(int index) const {
        if (type_ != SuiValueType::Array || index < 0 ||
            index >= static_cast<int>(array_.size())) {
            return NULL;
        }
        return &array_[static_cast<size_t>(index)];
    }
    const SuiValue* find(const std::string& key) const {
        if (type_ != SuiValueType::Object) return NULL;
        SuiObject::const_iterator it = object_.find(key);
        return it == object_.end() ? NULL : &it->second;
    }
    bool has(const std::string& key) const { return find(key) != NULL; }

    // Mutation helpers: wrong-typed value silently converts null->array/object.
    void arrayPush(const SuiValue& value);
    void objectSet(const std::string& key, const SuiValue& value);
    void clear() { *this = SuiValue(); }

    bool operator==(const SuiValue& other) const;
    bool operator!=(const SuiValue& other) const { return !(*this == other); }

    // Parse strict JSON; integral int64-fit numbers become Int, else Double; failure nulls out.
    static bool parse(const std::string& text, SuiValue& out, SuiError& error);
    // Serialize back to JSON text; indent >= 0 pretty-prints with 2 spaces.
    std::string toJson(int indent) const;

private:
    SuiValueType type_;
    bool bool_;
    int64_t int_;
    double double_;
    std::string string_;
    SuiArray array_;
    SuiObject object_;
};

// Free-function spelling of SuiValue::parse (same contract).
bool suiParseJson(const std::string& text, SuiValue& out, SuiError& error);

// Geometry + color: design-space px ints, no scaling (host sizes root).
struct SuiPoint {
    int x;
    int y;
    SuiPoint() : x(0), y(0) {}
    SuiPoint(int px, int py) : x(px), y(py) {}
    SuiPoint operator+(const SuiPoint& o) const { return SuiPoint(x + o.x, y + o.y); }
    SuiPoint operator-(const SuiPoint& o) const { return SuiPoint(x - o.x, y - o.y); }
    bool operator==(const SuiPoint& o) const { return x == o.x && y == o.y; }
    bool operator!=(const SuiPoint& o) const { return !(*this == o); }
};

struct SuiSize {
    int width;
    int height;
    SuiSize() : width(0), height(0) {}
    SuiSize(int w, int h) : width(w), height(h) {}
    bool isEmpty() const { return width <= 0 || height <= 0; }
    bool operator==(const SuiSize& o) const { return width == o.width && height == o.height; }
    bool operator!=(const SuiSize& o) const { return !(*this == o); }
};

struct SuiMargins {
    int left;
    int top;
    int right;
    int bottom;
    SuiMargins() : left(0), top(0), right(0), bottom(0) {}
    SuiMargins(int l, int t, int r, int b) : left(l), top(t), right(r), bottom(b) {}
    SuiMargins(int all) : left(all), top(all), right(all), bottom(all) {}
    bool operator==(const SuiMargins& o) const {
        return left == o.left && top == o.top && right == o.right && bottom == o.bottom;
    }
};

struct SuiRect {
    int x;
    int y;
    int width;
    int height;
    SuiRect() : x(0), y(0), width(0), height(0) {}
    SuiRect(int px, int py, int w, int h) : x(px), y(py), width(w), height(h) {}
    SuiRect(const SuiPoint& origin, const SuiSize& sz)
        : x(origin.x), y(origin.y), width(sz.width), height(sz.height) {}

    int right() const { return x + width; }    // exclusive
    int bottom() const { return y + height; }  // exclusive
    SuiPoint topLeft() const { return SuiPoint(x, y); }
    SuiSize size() const { return SuiSize(width, height); }
    bool isEmpty() const { return width <= 0 || height <= 0; }
    bool contains(const SuiPoint& p) const {
        return p.x >= x && p.x < right() && p.y >= y && p.y < bottom();
    }
    SuiRect inset(const SuiMargins& m) const {
        return SuiRect(x + m.left, y + m.top, width - m.left - m.right,
                       height - m.top - m.bottom);
    }
    SuiRect intersected(const SuiRect& o) const {
        int nx = x > o.x ? x : o.x;
        int ny = y > o.y ? y : o.y;
        int nr = right() < o.right() ? right() : o.right();
        int nb = bottom() < o.bottom() ? bottom() : o.bottom();
        if (nr < nx) nr = nx;
        if (nb < ny) nb = ny;
        return SuiRect(nx, ny, nr - nx, nb - ny);
    }
    bool operator==(const SuiRect& o) const {
        return x == o.x && y == o.y && width == o.width && height == o.height;
    }
    bool operator!=(const SuiRect& o) const { return !(*this == o); }
};

// RGBA8, straight (non-premultiplied) alpha, sRGB.
struct SuiColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
    SuiColor() : r(0), g(0), b(0), a(255) {}
    SuiColor(uint8_t pr, uint8_t pg, uint8_t pb, uint8_t pa = 255)
        : r(pr), g(pg), b(pb), a(pa) {}
    static SuiColor transparent() { return SuiColor(0, 0, 0, 0); }
    static SuiColor black() { return SuiColor(0, 0, 0, 255); }
    static SuiColor white() { return SuiColor(255, 255, 255, 255); }
    bool isTransparent() const { return a == 0; }
    bool operator==(const SuiColor& o) const {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
    bool operator!=(const SuiColor& o) const { return !(*this == o); }
    // Accepts "#RGB", "#RRGGBB", "#AARRGGBB" (alpha first when 8 digits).
    static bool parseHex(const std::string& text, SuiColor& out);
};

// Font weight values mirror CSS/Qt numeric weights so backends map 1:1.
enum class SuiFontWeight {
    Thin = 100,
    ExtraLight = 200,
    Light = 300,
    Normal = 400,
    Medium = 500,
    SemiBold = 600,
    Bold = 700,
    ExtraBold = 800,
    Black = 900
};

// Font defaults: empty family/0 pixelSize = backend default; effective bold = bold or weight>=Bold.
struct SuiFont {
    std::string family;
    int pixelSize;
    SuiFontWeight weight;
    bool italic;
    bool bold;
    SuiFont() : pixelSize(0), weight(SuiFontWeight::Normal), italic(false), bold(false) {}
    SuiFont(const std::string& fam, int px, SuiFontWeight w = SuiFontWeight::Normal,
            bool ital = false, bool b = false)
        : family(fam), pixelSize(px), weight(w), italic(ital), bold(b) {}
    bool effectiveBold() const { return bold || weight >= SuiFontWeight::Bold; }
    bool operator==(const SuiFont& o) const {
        return family == o.family && pixelSize == o.pixelSize && weight == o.weight &&
               italic == o.italic && bold == o.bold;
    }
    bool operator!=(const SuiFont& o) const { return !(*this == o); }
    // Decode a .sui font object/property value over `base` defaults.
    static SuiFont fontFromValue(const SuiValue& value, const SuiFont& base);
};

// Asset ref as written in .sui; backend resolves to image object.
struct SuiImageRef {
    std::string path;
    SuiImageRef() {}
    explicit SuiImageRef(const std::string& p) : path(p) {}
    bool isEmpty() const { return path.empty(); }
    bool operator==(const SuiImageRef& o) const { return path == o.path; }
    bool operator!=(const SuiImageRef& o) const { return !(*this == o); }
};

// Layout value types: decoded by parser, consumed by SuiLayoutSolver.
enum class SuiOrientation { Horizontal, Vertical };

// Cross/main-axis placement of a box-layout child (and, for text, see below).
enum class SuiAlign { Start, Center, End, Stretch };

enum class SuiTextAlign { Left, HCenter, Right, Justify };

struct SuiTextOptions {
    SuiTextAlign align;
    bool wordWrap;
    bool elide;
    SuiTextOptions() : align(SuiTextAlign::Left), wordWrap(false), elide(false) {}
};

// Anchor: parent inset by offsets; explicit width/height (>=0) beats right/bottom.
struct SuiAnchor {
    int left;
    int top;
    int right;
    int bottom;
    SuiAnchor() : left(0), top(0), right(0), bottom(0) {}
    SuiAnchor(int l, int t, int r, int b) : left(l), top(t), right(r), bottom(b) {}
    static bool fromValue(const SuiValue& value, SuiAnchor& out);
    bool operator==(const SuiAnchor& o) const {
        return left == o.left && top == o.top && right == o.right && bottom == o.bottom;
    }
};

// BoxLayout: explicit main fixed, weight>0 shares rest, weight-0 sizeHint; Stretch fills cross.
struct SuiBoxLayout {
    SuiOrientation orientation;
    int spacing;
    SuiMargins margins;
    SuiBoxLayout() : orientation(SuiOrientation::Vertical), spacing(0) {}
    static bool fromValue(const SuiValue& value, SuiBoxLayout& out);
};

// Per-child box placement (from the child's "layoutItem" property).
struct SuiBoxItem {
    int weight;
    SuiAlign align;
    SuiBoxItem() : weight(0), align(SuiAlign::Stretch) {}
    static bool fromValue(const SuiValue& value, SuiBoxItem& out);
};

// SuiElementType: enumerator names are exact .sui "type" strings; append-only, never renumber.
enum class SuiElementType {
    Window,
    Dialog,
    Panel,
    RibbonTab,
    RibbonGroup,
    RibbonButton,
    Button,
    ToolButton,
    Label,
    TextBox,
    ComboBox,
    CheckBox,
    RadioButton,
    Slider,
    SpinBox,
    ListBox,
    TreeView,
    TableView,
    ImageView,
    Splitter,
    TabWidget,
    TabPage,
    MenuBar,
    Menu,
    MenuItem,
    ProgressBar,
    ScrollBar,
    WebViewPlaceholder,  // legacy web surfaces (Toolbox web content etc.)
    Spacer
};

const char* suiElementTypeName(SuiElementType type);
bool suiElementTypeFromName(const std::string& name, SuiElementType& out);

// SuiElement: unique_ptr-owned node; resolved props, solver-only rect, mirrored bindings/events.
class SuiElement {
public:
    SuiElementType type;
    std::string id;
    std::map<std::string, SuiValue> properties;
    std::map<std::string, std::string> bindingPaths;
    std::string bindingPath;
    std::map<std::string, std::string> eventSlots;

    std::vector<std::unique_ptr<SuiElement> > children;
    SuiElement* parent;
    SuiRect rect;

    bool visible;
    bool enabled;
    bool checked;
    bool hover;
    bool pressed;
    bool focused;

    SuiAnchor anchor;
    bool hasBoxLayout;
    SuiBoxLayout boxLayout;
    SuiBoxItem boxItem;

    explicit SuiElement(SuiElementType elementType, const std::string& elementId = "");
    virtual ~SuiElement();
    SuiElement(const SuiElement&) = delete;
    SuiElement& operator=(const SuiElement&) = delete;

    // Takes ownership; sets the child's parent to this element.
    void addChild(std::unique_ptr<SuiElement> child);
    int childCount() const { return static_cast<int>(children.size()); }

    // Search this subtree (including self) by id; NULL when absent.
    SuiElement* findById(const std::string& searchId);
    const SuiElement* findById(const std::string& searchId) const;

    // Trivial property accessors over the resolved bag.
    const SuiValue* findProperty(const std::string& key) const {
        std::map<std::string, SuiValue>::const_iterator it = properties.find(key);
        return it == properties.end() ? NULL : &it->second;
    }
    bool hasProperty(const std::string& key) const { return findProperty(key) != NULL; }
    std::string stringProperty(const std::string& key,
                               const std::string& defaultValue = "") const {
        const SuiValue* v = findProperty(key);
        return v ? v->asString(defaultValue) : defaultValue;
    }
    int intProperty(const std::string& key, int defaultValue = 0) const {
        const SuiValue* v = findProperty(key);
        return v ? static_cast<int>(v->asInt(defaultValue)) : defaultValue;
    }
    bool boolProperty(const std::string& key, bool defaultValue = false) const {
        const SuiValue* v = findProperty(key);
        return v ? v->asBool(defaultValue) : defaultValue;
    }
    double doubleProperty(const std::string& key, double defaultValue = 0.0) const {
        const SuiValue* v = findProperty(key);
        return v ? v->asDouble(defaultValue) : defaultValue;
    }

    // Typed decodings of known properties (implemented beside parser).
    SuiColor colorProperty(const std::string& key, const SuiColor& defaultValue) const;
    SuiFont fontProperty(const SuiFont& defaultValue) const;
    SuiImageRef imageProperty(const std::string& key) const;
    int widthProperty() const;   // "width" or -1 when unset
    int heightProperty() const;  // "height" or -1 when unset

    // bindProperty: records bindingPaths; "value"/"text" also set primary bindingPath.
    void bindProperty(const std::string& propertyName, const std::string& path);
    void clearBinding(const std::string& propertyName);
    const std::string* bindingPathFor(const std::string& propertyName) const;

    // eventSlotFor: slot name for signal, or NULL when no "onX" declared.
    const std::string* eventSlotFor(const std::string& signalName) const;
};

// SuiDocument: raw/resolved DOM + vars + tree; loadFrom* true iff errors() empty.
class SuiDocument {
public:
    SuiDocument();
    ~SuiDocument();
    SuiDocument(const SuiDocument&) = delete;
    SuiDocument& operator=(const SuiDocument&) = delete;
    SuiDocument(SuiDocument&& other);
    SuiDocument& operator=(SuiDocument&& other);

    bool loadFromString(const std::string& text);
    bool loadFromFile(const std::string& path);
    void clear();

    bool isValid() const { return errors_.empty() && rootElement_ != NULL; }
    const std::vector<SuiError>& errors() const { return errors_; }
    int formatVersion() const { return formatVersion_; }
    const std::string& name() const { return name_; }

    const SuiValue& rawRootValue() const { return rawRoot_; }         // pre-resolution
    const SuiValue& resolvedRootValue() const { return resolvedRoot_; } // post-$vars: the "root" object
    const SuiValue& vars() const { return vars_; }                    // resolved "vars" object (empty object if absent)

    SuiElement* rootElement() { return rootElement_.get(); }
    const SuiElement* rootElement() const { return rootElement_.get(); }
    SuiElement* findElementById(const std::string& id) {
        return rootElement_ ? rootElement_->findById(id) : NULL;
    }
    const SuiElement* findElementById(const std::string& id) const {
        return rootElement_ ? rootElement_->findById(id) : NULL;
    }

    // resolveVariables: deep-copy with exact "$name" substitution (max 16 hops), one error per bad name.
    static bool resolveVariables(const SuiValue& raw, const SuiValue& varsTable,
                                 SuiValue& outResolved, std::vector<SuiError>& errors);

    // buildElementTree: build from RESOLVED object; out owns subtree, seenIds spans document.
    static bool buildElementTree(const SuiValue& elementObject, SuiElement* parent,
                                 std::unique_ptr<SuiElement>& out,
                                 std::vector<SuiError>& errors,
                                 std::map<std::string, int>& seenIds);

private:
    SuiValue rawRoot_;
    SuiValue resolvedRoot_;
    SuiValue vars_;
    std::unique_ptr<SuiElement> rootElement_;
    std::vector<SuiError> errors_;
    int formatVersion_;
    std::string name_;
};

// SuiLayoutSolver: stateless; box layout if boxLayout else anchor; invisible children still get rects.
class SuiLayoutSolver {
public:
    SuiLayoutSolver();

    void compute(SuiElement& root, const SuiRect& rootRect, const SuiValue& vars,
                 SuiPainter* metricsPainter);
    void compute(SuiElement& root, const SuiRect& rootRect);
    void layoutChildren(SuiElement& parent, SuiPainter* metricsPainter);

    SuiRect anchorRect(const SuiRect& parentRect, const SuiElement& child) const;
    SuiSize sizeHint(const SuiElement& element, SuiPainter* metricsPainter) const;

    // Decoders shared by parser and solver (single home for spellings).
    static bool boxLayoutFromElement(const SuiElement& container, SuiBoxLayout& out);
    static bool anchorFromElement(const SuiElement& element, SuiAnchor& out);
    static bool boxItemFromElement(const SuiElement& element, SuiBoxItem& out);
};

// SuiPainter: pure-virtual backend abstraction (Qt today, native later), identical signatures.
class SuiPainter {
public:
    virtual ~SuiPainter() {}

    // State stack. save/restore and pushClip/popClip must balance per paint.
    virtual void save() = 0;
    virtual void restore() = 0;
    virtual void pushClip(const SuiRect& rect) = 0;  // intersects current clip
    virtual void popClip() = 0;
    virtual SuiRect clipRect() const = 0;

    // Primitives (design-space px, y down).
    virtual void fillRect(const SuiRect& rect, const SuiColor& color) = 0;
    virtual void fillRoundedRect(const SuiRect& rect, const SuiColor& color, int radius) = 0;
    virtual void drawBorder(const SuiRect& rect, const SuiColor& color, int width = 1) = 0;
    virtual void drawRoundedBorder(const SuiRect& rect, const SuiColor& color, int width,
                                   int radius) = 0;
    virtual void drawLine(const SuiPoint& from, const SuiPoint& to, const SuiColor& color,
                          int width = 1) = 0;
    // Text is clipped to `rect` intersected with the current clip.
    virtual void drawText(const SuiRect& rect, const SuiFont& font, const SuiColor& color,
                          const std::string& text, const SuiTextOptions& options) = 0;
    virtual void drawImage(const SuiRect& destRect, const SuiImageRef& image) = 0;
    virtual void drawImage(const SuiRect& destRect, const SuiImageRef& image,
                           const SuiRect& sourceRect) = 0;

    // Metrics: textExtent must be exact; imageSize may return (0,0) if unknown without load.
    virtual SuiSize textExtent(const SuiFont& font, const std::string& text) const = 0;
    virtual int fontAscent(const SuiFont& font) const = 0;
    virtual int fontDescent(const SuiFont& font) const = 0;
    virtual int lineSpacing(const SuiFont& font) const = 0;
    virtual SuiSize imageSize(const SuiImageRef& image) const = 0;
};

// SuiEvent: signalName canonical ("click"); slotName from .sui "onX" when declared.
enum class SuiEventType {
    Click,
    DoubleClick,
    TextChanged,
    SelectionChanged,
    ValueChanged,
    Toggled,
    ItemActivated,
    FocusIn,
    FocusOut,
    HoverEnter,
    HoverLeave,
    Pressed,
    Released,
    Resized,
    Custom
};

const char* suiSignalName(SuiEventType type);

struct SuiEvent {
    SuiEventType type;
    std::string signalName;  // canonical, e.g. "click"
    std::string slotName;    // .sui "onClick" value, or "" when undeclared
    std::string sourceId;    // SuiElement id of the source ("" when anonymous)
    SuiValue payload;        // text / int / bool / item object per type
    SuiPoint point;          // design-space point for pointer events
    int itemIndex;           // selection events; -1 when not applicable

    SuiEvent() : type(SuiEventType::Custom), point(0, 0), itemIndex(-1) {}
    explicit SuiEvent(SuiEventType t) : type(t), point(0, 0), itemIndex(-1) {
        signalName = suiSignalName(type);
    }
};

typedef std::function<void(const SuiEvent&)> SuiEventHandler;

// SuiBinding: live property<->model link via dot path; empty/no closures = inert.
class SuiBinding {
public:
    std::string path;
    std::function<SuiValue()> getter;
    std::function<void(const SuiValue&)> setter;

    SuiBinding() {}
    SuiBinding(const std::string& p, const std::function<SuiValue()>& get,
               const std::function<void(const SuiValue&)>& set)
        : path(p), getter(get), setter(set) {}

    bool isValid() const { return !path.empty() && (getter || setter); }
    SuiValue get() const { return getter ? getter() : SuiValue(); }  // model -> widget
    void set(const SuiValue& value) const {                          // widget -> model
        if (setter) setter(value);
    }
};

// Resolver: unresolvable path -> inert binding (widget keeps static value).
typedef std::function<SuiBinding(const std::string& path)> SuiBindingResolver;

// Snapshot of interaction state handed to paint(). Mirrors the element flags.
struct SuiPaintState {
    bool visible;
    bool enabled;
    bool checked;
    bool hover;
    bool pressed;
    bool focused;
    SuiPaintState()
        : visible(true), enabled(true), checked(false), hover(false), pressed(false),
          focused(false) {}
};

// SuiWidget: 1:1 runtime twin of SuiElement; default paint/hit-test, child-first events, bindings.
class SuiWidget {
public:
    explicit SuiWidget(SuiElement* element);
    virtual ~SuiWidget();
    SuiWidget(const SuiWidget&) = delete;
    SuiWidget& operator=(const SuiWidget&) = delete;

    SuiElement* element() const { return element_; }
    SuiElementType type() const {
        return element_ ? element_->type : SuiElementType::Panel;
    }
    const std::string& id() const {
        static const std::string kEmpty;
        return element_ ? element_->id : kEmpty;
    }
    SuiRect rect() const { return element_ ? element_->rect : SuiRect(); }
    SuiPaintState paintState() const {
        SuiPaintState s;
        if (element_) {
            s.visible = element_->visible;
            s.enabled = element_->enabled;
            s.checked = element_->checked;
            s.hover = element_->hover;
            s.pressed = element_->pressed;
            s.focused = element_->focused;
        }
        return s;
    }

    // paint(): design-space coords; push clips for own rect where 2016 look requires.
    virtual void paint(SuiPainter& painter, const SuiPaintState& state);
    // True when `point` (design space) hits this widget.
    virtual bool hitTest(const SuiPoint& point) const;
    // handleEvent(): true when consumed; default onEvent() then signal handlers.
    virtual bool handleEvent(const SuiEvent& event);
    // Override point for widget-specific behavior; default returns false.
    virtual bool onEvent(const SuiEvent& event);

    // Handler registration by canonical signal name (see header comment).
    void on(const std::string& signalName, SuiEventHandler handler);
    void onClick(SuiEventHandler handler);
    void onTextChanged(SuiEventHandler handler);
    void onSelectionChanged(SuiEventHandler handler);
    void onValueChanged(SuiEventHandler handler);
    void onToggled(SuiEventHandler handler);
    void onItemActivated(SuiEventHandler handler);
    void clearHandlers(const std::string& signalName);
    void clearAllHandlers();

    // emitEvent: fires signalName handlers, fills slotName from "onX"; true if consumed.
    bool emitEvent(const SuiEvent& event);
    // Convenience: build an event of the given type with a payload and emit.
    bool dispatchSignal(SuiEventType type, const SuiValue& payload);
    bool dispatchSignal(SuiEventType type, const SuiValue& payload, int itemIndex);

    // Owned child widgets (mirrors element children, same order).
    void addChild(std::unique_ptr<SuiWidget> child);
    int childCount() const { return static_cast<int>(children_.size()); }
    SuiWidget* childAt(int index) const {
        if (index < 0 || index >= static_cast<int>(children_.size())) return NULL;
        return children_[static_cast<size_t>(index)].get();
    }
    const std::vector<std::unique_ptr<SuiWidget> >& children() const { return children_; }
    SuiWidget* findById(const std::string& searchId);
    const SuiWidget* findById(const std::string& searchId) const;

    // Bindings: setBinding registers active; applyBindings model->element, commitBindings reverse.
    void setBinding(const std::string& propertyName, SuiBinding binding);
    SuiBinding* bindingFor(const std::string& propertyName);
    const SuiBinding* bindingFor(const std::string& propertyName) const;
    void applyBindings();
    void commitBindings();

protected:
    // paintChildren: paint children in order with this widget's paint state.
    void paintChildren(SuiPainter& painter, const SuiPaintState& state);
    // Route an event to children topmost-first (reverse paint order).
    bool handleEventInChildren(const SuiEvent& event);

private:
    SuiElement* element_;  // non-owning; document outlives the widget tree
    std::vector<std::unique_ptr<SuiWidget> > children_;
    std::map<std::string, std::vector<SuiEventHandler> > handlers_;
    std::map<std::string, SuiBinding> bindings_;
};

// Per-type widgets: paint from resolved properties + SuiPaintState, fire documented signals.
class SuiWindowWidget : public SuiWidget {
public:
    explicit SuiWindowWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiDialogWidget : public SuiWidget {
public:
    explicit SuiDialogWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiPanelWidget : public SuiWidget {
public:
    explicit SuiPanelWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiRibbonTabWidget : public SuiWidget {
public:
    explicit SuiRibbonTabWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiRibbonGroupWidget : public SuiWidget {
public:
    explicit SuiRibbonGroupWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiRibbonButtonWidget : public SuiWidget {
public:
    explicit SuiRibbonButtonWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    std::string text() const;
    void setText(const std::string& value);
};
class SuiButtonWidget : public SuiWidget {
public:
    explicit SuiButtonWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    std::string text() const;
    void setText(const std::string& value);
};
class SuiToolButtonWidget : public SuiWidget {
public:
    explicit SuiToolButtonWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool isChecked() const;
    void setChecked(bool value);
};
// Label: paints "text" (font/foreground) or optional "runs" array when present.
class SuiLabelWidget : public SuiWidget {
public:
    explicit SuiLabelWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    std::string text() const;
    void setText(const std::string& value);
};
class SuiTextBoxWidget : public SuiWidget {
public:
    explicit SuiTextBoxWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool onEvent(const SuiEvent& event) override;  // fires textChanged
    std::string text() const;
    void setText(const std::string& value);
    int cursorPosition() const;
    void setCursorPosition(int position);
};
class SuiComboBoxWidget : public SuiWidget {
public:
    explicit SuiComboBoxWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int itemCount() const;
    int selectedIndex() const;
    void setSelectedIndex(int index);  // fires selectionChanged
    std::string text() const;
};
class SuiCheckBoxWidget : public SuiWidget {
public:
    explicit SuiCheckBoxWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool isChecked() const;
    void setChecked(bool value);  // fires toggled
    std::string text() const;
};
class SuiRadioButtonWidget : public SuiWidget {
public:
    explicit SuiRadioButtonWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool isChecked() const;
    void setChecked(bool value);  // fires toggled
    std::string text() const;
};
class SuiSliderWidget : public SuiWidget {
public:
    explicit SuiSliderWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int value() const;
    void setValue(int v);  // fires valueChanged
    int minimum() const;
    int maximum() const;
};
class SuiSpinBoxWidget : public SuiWidget {
public:
    explicit SuiSpinBoxWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int value() const;
    void setValue(int v);  // fires valueChanged
    int minimum() const;
    int maximum() const;
};
class SuiListBoxWidget : public SuiWidget {
public:
    explicit SuiListBoxWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int itemCount() const;
    int selectedIndex() const;
    void setSelectedIndex(int index);  // fires selectionChanged
};
class SuiTreeWidget : public SuiWidget {
public:
    explicit SuiTreeWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int selectedIndex() const;
    void setSelectedIndex(int index);  // fires selectionChanged
    bool onEvent(const SuiEvent& event) override;  // fires itemActivated
};
class SuiTableWidget : public SuiWidget {
public:
    explicit SuiTableWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int columnCount() const;
    int rowCount() const;
    int selectedIndex() const;
    void setSelectedIndex(int index);  // fires selectionChanged
};
class SuiImageWidget : public SuiWidget {
public:
    explicit SuiImageWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    SuiImageRef image() const;
    void setImage(const SuiImageRef& ref);
};
class SuiSplitterWidget : public SuiWidget {
public:
    explicit SuiSplitterWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool onEvent(const SuiEvent& event) override;  // fires valueChanged (pos)
};
class SuiTabWidget : public SuiWidget {
public:
    explicit SuiTabWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int pageCount() const;
    int currentIndex() const;
    void setCurrentIndex(int index);  // fires selectionChanged
};
class SuiTabPageWidget : public SuiWidget {
public:
    explicit SuiTabPageWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiMenuBarWidget : public SuiWidget {
public:
    explicit SuiMenuBarWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiMenuWidget : public SuiWidget {
public:
    explicit SuiMenuWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
};
class SuiMenuItemWidget : public SuiWidget {
public:
    explicit SuiMenuItemWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    bool isChecked() const;
    void setChecked(bool value);  // fires toggled
    std::string text() const;
};
class SuiProgressBarWidget : public SuiWidget {
public:
    explicit SuiProgressBarWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int value() const;  // 0..100 ("value" property; maximum defaults to 100)
    void setValue(int v);
};
class SuiScrollBarWidget : public SuiWidget {
public:
    explicit SuiScrollBarWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    int value() const;
    void setValue(int v);  // fires valueChanged
    int minimum() const;
    int maximum() const;
};
// WebViewPlaceholder: legacy surface; paints placeholderText, no-ops url (whole-doc only).
class SuiWebViewPlaceholderWidget : public SuiWidget {
public:
    explicit SuiWebViewPlaceholderWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;
    std::string url() const;
};
class SuiSpacerWidget : public SuiWidget {
public:
    explicit SuiSpacerWidget(SuiElement* element);
    void paint(SuiPainter& painter, const SuiPaintState& state) override;  // no-op
};

// SuiWidgetFactory: mirrors element tree; host owns root sizing/layout, factory wires bindings.
class SuiWidgetFactory {
public:
    static bool isSupportedBackendTag(const std::string& painterBackendTag);

    // Create the single widget for one element (no children attached).
    static std::unique_ptr<SuiWidget> createWidget(SuiElement* element);

    // buildTree: full recursive tree; empty resolver = declared bindings only, none active.
    static std::unique_ptr<SuiWidget> buildTree(SuiDocument& document,
                                                const std::string& painterBackendTag);
    static std::unique_ptr<SuiWidget> buildTree(SuiDocument& document,
                                                const std::string& painterBackendTag,
                                                const SuiBindingResolver& resolver);
};

// Free-function convenience spelling of SuiWidgetFactory::buildTree.
std::unique_ptr<SuiWidget> suiBuildTree(SuiDocument& document,
                                        const std::string& painterBackendTag,
                                        const SuiBindingResolver& resolver);
std::unique_ptr<SuiWidget> suiBuildTree(SuiDocument& document,
                                        const std::string& painterBackendTag);

} // namespace UI
} // namespace RobloxPlatform

#endif  // ROBLOX_PLATFORM_UI_SUI_H
