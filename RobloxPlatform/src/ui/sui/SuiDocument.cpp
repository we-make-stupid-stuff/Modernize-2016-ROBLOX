// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiDocument.cpp - SuiElement tree build, $vars resolution, document load.
//
//	TODOS: none
// ================================

#include "RobloxPlatform/ui/Sui.h"

#include <fstream>
#include <iterator>
#include <utility>

namespace RobloxPlatform {
namespace UI {

namespace {

void addError(std::vector<SuiError>& errors, const std::string& message,
              const std::string& context) {
    errors.push_back(SuiError(message, 0, 0, context));
}

// $name resolution (exact-match only, max 16 hops).

bool isVarNameStart(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}
bool isVarNameChar(char c) {
    return isVarNameStart(c) || (c >= '0' && c <= '9');
}

// True iff `s` is exactly "$name" with name matching [A-Za-z_][A-Za-z0-9_]*.
bool exactVarName(const std::string& s, std::string& nameOut) {
    if (s.size() < 2 || s[0] != '$') return false;
    if (!isVarNameStart(s[1])) return false;
    for (size_t i = 2; i < s.size(); ++i) {
        if (!isVarNameChar(s[i])) return false;
    }
    nameOut = s.substr(1);
    return true;
}

bool chainContains(const std::vector<std::string>& chain, const std::string& name) {
    for (size_t i = 0; i < chain.size(); ++i) {
        if (chain[i] == name) return true;
    }
    return false;
}

std::string chainDescription(const std::vector<std::string>& chain, const std::string& name) {
    std::string out;
    for (size_t i = 0; i < chain.size(); ++i) {
        if (!out.empty()) out += " -> ";
        out += "$" + chain[i];
    }
    if (!out.empty()) out += " -> ";
    out += "$" + name;
    return out;
}

const int kMaxVarHops = 16;

// resolveNode: per-path chain (push/pop) + hops detect cycles; containers recurse same chain.
SuiValue resolveNode(const SuiValue& value, const SuiValue& varsTable,
                     std::vector<SuiError>& errors, std::vector<std::string>& chain,
                     int hops) {
    if (value.isString()) {
        std::string name;
        if (!exactVarName(value.asString(), name)) {
            return value;  // embedded "$name" in a longer string stays literal
        }
        const std::string context = "$" + name;
        if (chainContains(chain, name)) {
            addError(errors,
                     "cyclic variable reference '" + context + "' (" +
                         chainDescription(chain, name) + ")",
                     context);
            return SuiValue();
        }
        if (hops >= kMaxVarHops) {
            addError(errors,
                     "variable resolution exceeds maximum 16 hops at '" + context + "'",
                     context);
            return SuiValue();
        }
        const SuiValue* varValue = varsTable.isObject() ? varsTable.find(name) : NULL;
        if (!varValue) {
            addError(errors, "undefined variable '" + context + "'", context);
            return SuiValue();
        }
        chain.push_back(name);
        SuiValue resolved = resolveNode(*varValue, varsTable, errors, chain, hops + 1);
        chain.pop_back();
        return resolved;
    }
    if (value.isArray()) {
        SuiValue result = SuiValue::makeArray();
        const SuiArray& arr = value.asArray();
        for (size_t i = 0; i < arr.size(); ++i) {
            result.arrayPush(resolveNode(arr[i], varsTable, errors, chain, hops));
        }
        return result;
    }
    if (value.isObject()) {
        SuiValue result = SuiValue::makeObject();
        for (SuiObject::const_iterator it = value.asObject().begin();
             it != value.asObject().end(); ++it) {
            // Keys are names, not values: never substituted.
            result.objectSet(it->first, resolveNode(it->second, varsTable, errors, chain, hops));
        }
        return result;
    }
    return value;
}

// Known property keys: unknown allowed, known shape-checked only.

bool keyInList(const std::string& key, const char* const* list, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (key == list[i]) return true;
    }
    return false;
}

bool isStringPropertyKey(const std::string& key) {
    static const char* const kKeys[] = {
        "text", "placeholder", "tooltip", "icon", "image", "url",
        "placeholderText", "background", "foreground", "borderColor", "bind",
    };
    return keyInList(key, kKeys, sizeof(kKeys) / sizeof(kKeys[0]));
}
bool isBoolPropertyKey(const std::string& key) {
    static const char* const kKeys[] = {"visible", "enabled", "checked"};
    return keyInList(key, kKeys, sizeof(kKeys) / sizeof(kKeys[0]));
}
bool isIntPropertyKey(const std::string& key) {
    static const char* const kKeys[] = {
        "width", "height", "minWidth", "minHeight", "maxWidth", "maxHeight",
        "value", "minimum", "maximum", "pageStep",
    };
    return keyInList(key, kKeys, sizeof(kKeys) / sizeof(kKeys[0]));
}
bool isArrayPropertyKey(const std::string& key) {
    static const char* const kKeys[] = {"items", "columns", "runs"};
    return keyInList(key, kKeys, sizeof(kKeys) / sizeof(kKeys[0]));
}

// "onClick" -> signal "click". Requires "on" + an uppercase letter.
bool eventSignalForProperty(const std::string& key, std::string& signalOut) {
    if (key.size() < 3 || key[0] != 'o' || key[1] != 'n') return false;
    const char c = key[2];
    if (c < 'A' || c > 'Z') return false;
    signalOut = key.substr(2);
    signalOut[0] = static_cast<char>(c - 'A' + 'a');
    return true;
}

bool isIntegralNumber(const SuiValue& v) {
    if (v.isInt()) return true;
    if (!v.isDouble()) return false;
    const double d = v.asDouble();
    if (!(d >= -9.0e18 && d <= 9.0e18)) return false;  // also rejects NaN
    return d == static_cast<double>(static_cast<int64_t>(d));
}

std::string elementContext(const std::string& id, const std::string& typeName) {
    if (!id.empty()) return id;
    if (!typeName.empty()) return typeName;
    return "<element>";
}

// Primary bindingPath: bindings value > text > "bind" property > "".
std::string primaryBindingPath(const SuiElement& element) {
    const std::string* p = element.bindingPathFor("value");
    if (p) return *p;
    p = element.bindingPathFor("text");
    if (p) return *p;
    const SuiValue* bind = element.findProperty("bind");
    if (bind && bind->isString()) return bind->asString();
    return "";
}

void resetDocumentState(SuiValue& rawRoot, SuiValue& resolvedRoot, SuiValue& vars,
                        std::unique_ptr<SuiElement>& rootElement,
                        std::vector<SuiError>& errors, int& formatVersion,
                        std::string& name) {
    rawRoot = SuiValue();
    resolvedRoot = SuiValue();
    vars = SuiValue::makeObject();
    rootElement.reset();
    errors.clear();
    formatVersion = 0;
    name.clear();
}

}  // namespace

// Element type spellings (exact case).

const char* suiElementTypeName(SuiElementType type) {
    switch (type) {
        case SuiElementType::Window: return "Window";
        case SuiElementType::Dialog: return "Dialog";
        case SuiElementType::Panel: return "Panel";
        case SuiElementType::RibbonTab: return "RibbonTab";
        case SuiElementType::RibbonGroup: return "RibbonGroup";
        case SuiElementType::RibbonButton: return "RibbonButton";
        case SuiElementType::Button: return "Button";
        case SuiElementType::ToolButton: return "ToolButton";
        case SuiElementType::Label: return "Label";
        case SuiElementType::TextBox: return "TextBox";
        case SuiElementType::ComboBox: return "ComboBox";
        case SuiElementType::CheckBox: return "CheckBox";
        case SuiElementType::RadioButton: return "RadioButton";
        case SuiElementType::Slider: return "Slider";
        case SuiElementType::SpinBox: return "SpinBox";
        case SuiElementType::ListBox: return "ListBox";
        case SuiElementType::TreeView: return "TreeView";
        case SuiElementType::TableView: return "TableView";
        case SuiElementType::ImageView: return "ImageView";
        case SuiElementType::Splitter: return "Splitter";
        case SuiElementType::TabWidget: return "TabWidget";
        case SuiElementType::TabPage: return "TabPage";
        case SuiElementType::MenuBar: return "MenuBar";
        case SuiElementType::Menu: return "Menu";
        case SuiElementType::MenuItem: return "MenuItem";
        case SuiElementType::ProgressBar: return "ProgressBar";
        case SuiElementType::ScrollBar: return "ScrollBar";
        case SuiElementType::WebViewPlaceholder: return "WebViewPlaceholder";
        case SuiElementType::Spacer: return "Spacer";
    }
    return "";
}

bool suiElementTypeFromName(const std::string& name, SuiElementType& out) {
    static const SuiElementType kAll[] = {
        SuiElementType::Window, SuiElementType::Dialog, SuiElementType::Panel,
        SuiElementType::RibbonTab, SuiElementType::RibbonGroup, SuiElementType::RibbonButton,
        SuiElementType::Button, SuiElementType::ToolButton, SuiElementType::Label,
        SuiElementType::TextBox, SuiElementType::ComboBox, SuiElementType::CheckBox,
        SuiElementType::RadioButton, SuiElementType::Slider, SuiElementType::SpinBox,
        SuiElementType::ListBox, SuiElementType::TreeView, SuiElementType::TableView,
        SuiElementType::ImageView, SuiElementType::Splitter, SuiElementType::TabWidget,
        SuiElementType::TabPage, SuiElementType::MenuBar, SuiElementType::Menu,
        SuiElementType::MenuItem, SuiElementType::ProgressBar, SuiElementType::ScrollBar,
        SuiElementType::WebViewPlaceholder, SuiElementType::Spacer,
    };
    for (size_t i = 0; i < sizeof(kAll) / sizeof(kAll[0]); ++i) {
        if (name == suiElementTypeName(kAll[i])) {
            out = kAll[i];
            return true;
        }
    }
    return false;
}

// SuiElement.

SuiElement::SuiElement(SuiElementType elementType, const std::string& elementId)
    : type(elementType),
      id(elementId),
      parent(NULL),
      visible(true),
      enabled(true),
      checked(false),
      hover(false),
      pressed(false),
      focused(false),
      hasBoxLayout(false) {}

SuiElement::~SuiElement() {}

void SuiElement::addChild(std::unique_ptr<SuiElement> child) {
    if (!child) return;
    child->parent = this;
    children.push_back(std::move(child));
}

const SuiElement* SuiElement::findById(const std::string& searchId) const {
    if (searchId.empty()) return NULL;  // "" means "anonymous", never a match
    if (id == searchId) return this;
    for (size_t i = 0; i < children.size(); ++i) {
        const SuiElement* found = children[i]->findById(searchId);
        if (found) return found;
    }
    return NULL;
}

SuiElement* SuiElement::findById(const std::string& searchId) {
    return const_cast<SuiElement*>(
        static_cast<const SuiElement*>(this)->findById(searchId));
}

SuiColor SuiElement::colorProperty(const std::string& key,
                                   const SuiColor& defaultValue) const {
    const SuiValue* v = findProperty(key);
    if (v && v->isString()) {
        SuiColor parsed;
        if (SuiColor::parseHex(v->asString(), parsed)) return parsed;
    }
    return defaultValue;
}

SuiFont SuiElement::fontProperty(const SuiFont& defaultValue) const {
    const SuiValue* v = findProperty("font");
    if (!v) return defaultValue;
    return SuiFont::fontFromValue(*v, defaultValue);
}

SuiImageRef SuiElement::imageProperty(const std::string& key) const {
    const SuiValue* v = findProperty(key);
    if (v && v->isString()) return SuiImageRef(v->asString());
    return SuiImageRef();
}

int SuiElement::widthProperty() const {
    const SuiValue* v = findProperty("width");
    return v ? static_cast<int>(v->asInt(-1)) : -1;
}

int SuiElement::heightProperty() const {
    const SuiValue* v = findProperty("height");
    return v ? static_cast<int>(v->asInt(-1)) : -1;
}

void SuiElement::bindProperty(const std::string& propertyName, const std::string& path) {
    bindingPaths[propertyName] = path;
    if (propertyName == "value" || propertyName == "text") {
        bindingPath = path;
    }
}

void SuiElement::clearBinding(const std::string& propertyName) {
    bindingPaths.erase(propertyName);
    bindingPath = primaryBindingPath(*this);
}

const std::string* SuiElement::bindingPathFor(const std::string& propertyName) const {
    std::map<std::string, std::string>::const_iterator it = bindingPaths.find(propertyName);
    return it == bindingPaths.end() ? NULL : &it->second;
}

const std::string* SuiElement::eventSlotFor(const std::string& signalName) const {
    std::map<std::string, std::string>::const_iterator it = eventSlots.find(signalName);
    return it == eventSlots.end() ? NULL : &it->second;
}

// SuiDocument.

SuiDocument::SuiDocument() : formatVersion_(0) {
    vars_ = SuiValue::makeObject();
}

SuiDocument::~SuiDocument() {}

SuiDocument::SuiDocument(SuiDocument&& other)
    : rawRoot_(std::move(other.rawRoot_)),
      resolvedRoot_(std::move(other.resolvedRoot_)),
      vars_(std::move(other.vars_)),
      rootElement_(std::move(other.rootElement_)),
      errors_(std::move(other.errors_)),
      formatVersion_(other.formatVersion_),
      name_(std::move(other.name_)) {
    resetDocumentState(other.rawRoot_, other.resolvedRoot_, other.vars_,
                       other.rootElement_, other.errors_, other.formatVersion_,
                       other.name_);
}

SuiDocument& SuiDocument::operator=(SuiDocument&& other) {
    if (this != &other) {
        rawRoot_ = std::move(other.rawRoot_);
        resolvedRoot_ = std::move(other.resolvedRoot_);
        vars_ = std::move(other.vars_);
        rootElement_ = std::move(other.rootElement_);
        errors_ = std::move(other.errors_);
        formatVersion_ = other.formatVersion_;
        name_ = std::move(other.name_);
        resetDocumentState(other.rawRoot_, other.resolvedRoot_, other.vars_,
                           other.rootElement_, other.errors_, other.formatVersion_,
                           other.name_);
    }
    return *this;
}

void SuiDocument::clear() {
    resetDocumentState(rawRoot_, resolvedRoot_, vars_, rootElement_, errors_,
                       formatVersion_, name_);
}

bool SuiDocument::resolveVariables(const SuiValue& raw, const SuiValue& varsTable,
                                   SuiValue& outResolved,
                                   std::vector<SuiError>& errors) {
    const size_t startCount = errors.size();
    std::vector<std::string> chain;
    outResolved = resolveNode(raw, varsTable, errors, chain, 0);
    return errors.size() == startCount;
}

bool SuiDocument::loadFromString(const std::string& text) {
    clear();

    SuiValue parsed;
    SuiError parseError;
    if (!SuiValue::parse(text, parsed, parseError)) {
        errors_.push_back(parseError);
        return false;
    }
    if (!parsed.isObject()) {
        addError(errors_, "top-level .sui document must be a JSON object", "");
        return false;
    }

    static const char* const kTopKeys[] = {"version", "name", "vars", "root"};
    for (SuiObject::const_iterator it = parsed.asObject().begin();
         it != parsed.asObject().end(); ++it) {
        if (!keyInList(it->first, kTopKeys, sizeof(kTopKeys) / sizeof(kTopKeys[0]))) {
            addError(errors_, "unknown top-level key '" + it->first + "'", it->first);
        }
    }

    const SuiValue* versionValue = parsed.find("version");
    if (!versionValue) {
        addError(errors_, "missing required top-level 'version'", "version");
    } else if (!versionValue->isInt()) {
        addError(errors_, "'version' must be an int", "version");
    } else {
        formatVersion_ = static_cast<int>(versionValue->asInt(0));
        if (formatVersion_ != SUI_FORMAT_VERSION) {
            addError(errors_, "'version' must equal 1 (SUI_FORMAT_VERSION)", "version");
        }
    }

    const SuiValue* nameValue = parsed.find("name");
    if (nameValue) {
        if (!nameValue->isString()) {
            addError(errors_, "'name' must be a string", "name");
        } else {
            name_ = nameValue->asString();
        }
    }

    // Resolve vars against themselves first, then raw root against resolved vars.
    SuiValue rawVars = SuiValue::makeObject();
    const SuiValue* varsValue = parsed.find("vars");
    if (varsValue) {
        if (!varsValue->isObject()) {
            addError(errors_, "'vars' must be an object", "vars");
        } else {
            rawVars = *varsValue;
        }
    }
    SuiValue resolvedVars;
    resolveVariables(rawVars, rawVars, resolvedVars, errors_);
    vars_ = resolvedVars;

    const SuiValue* rootValue = parsed.find("root");
    if (!rootValue) {
        addError(errors_, "missing required top-level 'root'", "root");
        return errors_.empty();
    }
    if (!rootValue->isObject()) {
        addError(errors_, "'root' must be an object", "root");
        return errors_.empty();
    }
    rawRoot_ = *rootValue;

    SuiValue resolvedRoot;
    resolveVariables(rawRoot_, vars_, resolvedRoot, errors_);
    resolvedRoot_ = resolvedRoot;

    std::map<std::string, int> seenIds;
    buildElementTree(resolvedRoot_, NULL, rootElement_, errors_, seenIds);
    return errors_.empty();
}

bool SuiDocument::loadFromFile(const std::string& path) {
    clear();
    std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
    if (!in) {
        addError(errors_, "cannot open .sui file '" + path + "'", path);
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        addError(errors_, "failed reading .sui file '" + path + "'", path);
        return false;
    }
    return loadFromString(text);
}

bool SuiDocument::buildElementTree(const SuiValue& elementObject, SuiElement* parent,
                                   std::unique_ptr<SuiElement>& out,
                                   std::vector<SuiError>& errors,
                                   std::map<std::string, int>& seenIds) {
    out.reset();
    const size_t startErrors = errors.size();

    if (!elementObject.isObject()) {
        addError(errors, "element must be a JSON object", "<element>");
        return false;
    }

    std::string typeText;
    const SuiValue* typeValue = elementObject.find("type");
    if (typeValue && typeValue->isString()) typeText = typeValue->asString();
    std::string idText;
    const SuiValue* idValue = elementObject.find("id");
    if (idValue && idValue->isString()) idText = idValue->asString();
    const std::string context = elementContext(idText, typeText);

    static const char* const kElementKeys[] = {
        "type", "id", "properties", "bindings", "children",
    };
    for (SuiObject::const_iterator it = elementObject.asObject().begin();
         it != elementObject.asObject().end(); ++it) {
        if (!keyInList(it->first, kElementKeys,
                       sizeof(kElementKeys) / sizeof(kElementKeys[0]))) {
            addError(errors, "unknown element key '" + it->first + "'", context);
        }
    }

    if (!typeValue) {
        addError(errors, "element missing required 'type'", context);
        return false;
    }
    if (!typeValue->isString()) {
        addError(errors, "element 'type' must be a string", context);
        return false;
    }
    SuiElementType elementType = SuiElementType::Panel;
    if (!suiElementTypeFromName(typeText, elementType)) {
        addError(errors, "unknown element type '" + typeText + "'", context);
        return false;
    }

    std::string elementId;
    if (idValue) {
        if (!idValue->isString()) {
            addError(errors, "element 'id' must be a string", context);
        } else if (idText.empty()) {
            addError(errors, "element 'id' must be non-empty when present", context);
        } else {
            elementId = idText;
            int& count = seenIds[elementId];
            ++count;
            if (count > 1) {
                addError(errors, "duplicate element id '" + elementId + "'", elementId);
            }
        }
    }

    std::unique_ptr<SuiElement> element(new SuiElement(elementType, elementId));
    element->parent = parent;

    // Properties: copy resolved bag, validate shapes, decode anchor/boxLayout/layoutItem + onX slots.
    const SuiValue* propertiesValue = elementObject.find("properties");
    if (propertiesValue && !propertiesValue->isObject()) {
        addError(errors, "'properties' must be an object", context);
        propertiesValue = NULL;
    }
    if (propertiesValue) {
        for (SuiObject::const_iterator it = propertiesValue->asObject().begin();
             it != propertiesValue->asObject().end(); ++it) {
            element->properties[it->first] = it->second;
        }
        for (SuiObject::const_iterator it = propertiesValue->asObject().begin();
             it != propertiesValue->asObject().end(); ++it) {
            const std::string& key = it->first;
            const SuiValue& value = it->second;
            std::string signal;
            if (eventSignalForProperty(key, signal)) {
                if (!value.isString()) {
                    addError(errors, "event property '" + key + "' must be a string", context);
                } else {
                    element->eventSlots[signal] = value.asString();
                }
            } else if (key == "anchor") {
                SuiAnchor decoded;
                if (!value.isObject() || !SuiAnchor::fromValue(value, decoded)) {
                    addError(errors, "malformed 'anchor' property", context);
                } else {
                    element->anchor = decoded;
                }
            } else if (key == "boxLayout") {
                SuiBoxLayout decoded;
                if (!value.isObject() || !SuiBoxLayout::fromValue(value, decoded)) {
                    addError(errors, "malformed 'boxLayout' property", context);
                } else {
                    element->boxLayout = decoded;
                    element->hasBoxLayout = true;
                }
            } else if (key == "layoutItem") {
                SuiBoxItem decoded;
                if (!value.isObject() || !SuiBoxItem::fromValue(value, decoded)) {
                    addError(errors, "malformed 'layoutItem' property", context);
                } else {
                    element->boxItem = decoded;
                }
            } else if (key == "font") {
                if (!value.isObject()) {
                    addError(errors, "'font' property must be an object", context);
                }
            } else if (isStringPropertyKey(key)) {
                if (!value.isString()) {
                    addError(errors, "property '" + key + "' must be a string", context);
                }
            } else if (isBoolPropertyKey(key)) {
                if (!value.isBool()) {
                    addError(errors, "property '" + key + "' must be a bool", context);
                }
            } else if (isIntPropertyKey(key)) {
                if (!isIntegralNumber(value)) {
                    addError(errors, "property '" + key + "' must be an int", context);
                }
            } else if (isArrayPropertyKey(key)) {
                if (!value.isArray()) {
                    addError(errors, "property '" + key + "' must be an array", context);
                }
            }
            // Unknown property keys are allowed (forward compatible).
        }
    }

    // Mirror visible/enabled/checked bool properties into the fields.
    const SuiValue* boolValue = element->findProperty("visible");
    if (boolValue && boolValue->isBool()) element->visible = boolValue->asBool(true);
    boolValue = element->findProperty("enabled");
    if (boolValue && boolValue->isBool()) element->enabled = boolValue->asBool(true);
    boolValue = element->findProperty("checked");
    if (boolValue && boolValue->isBool()) element->checked = boolValue->asBool(false);

    // Bindings: propertyName -> path string.
    const SuiValue* bindingsValue = elementObject.find("bindings");
    if (bindingsValue) {
        if (!bindingsValue->isObject()) {
            addError(errors, "'bindings' must be an object", context);
        } else {
            for (SuiObject::const_iterator it = bindingsValue->asObject().begin();
                 it != bindingsValue->asObject().end(); ++it) {
                if (!it->second.isString()) {
                    addError(errors, "binding for '" + it->first + "' must be a string",
                             context);
                } else {
                    element->bindingPaths[it->first] = it->second.asString();
                }
            }
        }
    }
    element->bindingPath = primaryBindingPath(*element);

    // Children in order; unbuildable child skipped (error recorded), siblings still build.
    const SuiValue* childrenValue = elementObject.find("children");
    if (childrenValue) {
        if (!childrenValue->isArray()) {
            addError(errors, "'children' must be an array", context);
        } else {
            const SuiArray& children = childrenValue->asArray();
            for (size_t i = 0; i < children.size(); ++i) {
                std::unique_ptr<SuiElement> child;
                buildElementTree(children[i], element.get(), child, errors, seenIds);
                if (child) element->addChild(std::move(child));
            }
        }
    }

    out = std::move(element);
    return errors.size() == startErrors;
}

} // namespace UI
} // namespace RobloxPlatform
