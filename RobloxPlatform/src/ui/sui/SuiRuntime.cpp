// ================================
// 	ROBLOX ENGINE REWRITE
//
//	SuiRuntime.cpp - widget base/routing/bindings + factory, suiSignalName owner.
//
//	TODOS: Sui.h F12-owner comment (Rowan/Sana).
// ================================

// CLAIM #6 port ex-SuiWidget/SuiFactory; children-first pointer routing, then onEvent+emit; disabled inert except cleanup.
#include "RobloxPlatform/ui/Sui.h"

#include <algorithm>

namespace RobloxPlatform {
namespace UI {

// suiSignalName sole owner here (canonical 15-entry table; F12).
const char* suiSignalName(SuiEventType type) {
    switch (type) {
    case SuiEventType::Click: return "click";
    case SuiEventType::DoubleClick: return "doubleClick";
    case SuiEventType::TextChanged: return "textChanged";
    case SuiEventType::SelectionChanged: return "selectionChanged";
    case SuiEventType::ValueChanged: return "valueChanged";
    case SuiEventType::Toggled: return "toggled";
    case SuiEventType::ItemActivated: return "itemActivated";
    case SuiEventType::FocusIn: return "focusIn";
    case SuiEventType::FocusOut: return "focusOut";
    case SuiEventType::HoverEnter: return "hoverEnter";
    case SuiEventType::HoverLeave: return "hoverLeave";
    case SuiEventType::Pressed: return "pressed";
    case SuiEventType::Released: return "released";
    case SuiEventType::Resized: return "resized";
    case SuiEventType::Custom: return "custom";
    }
    return "custom";
}

namespace {

// Pointer events that must hit-test against rects to be routed.
bool isHitPointerType(SuiEventType type) {
    return type == SuiEventType::Click || type == SuiEventType::DoubleClick ||
           type == SuiEventType::Pressed || type == SuiEventType::Released ||
           type == SuiEventType::HoverEnter;
}

int cornerRadiusOf(const SuiElement* element) {
    if (!element) return 0;
    int radius = element->intProperty("cornerRadius", element->intProperty("radius", 0));
    return radius < 0 ? 0 : radius;
}

void setBoolProp(SuiElement* element, const char* key, bool value) {
    element->properties[key] = SuiValue(value);
}

// Element invariant: visible/enabled/checked fields mirror like-named bool props.
void setCheckedField(SuiElement* element, bool value) {
    element->checked = value;
    setBoolProp(element, "checked", value);
}

SuiPoint centerOf(const SuiRect& rect) {
    if (rect.isEmpty()) return SuiPoint(0, 0);
    return SuiPoint(rect.x + rect.width / 2, rect.y + rect.height / 2);
}

int itemsCountOf(const SuiElement* element) {
    if (!element) return 0;
    const SuiValue* items = element->findProperty("items");
    return (items && items->isArray()) ? items->size() : 0;
}

// Shared row-height: font.pixelSize+6 (18 default); paint uses same formula.
int rowHeightOf(const SuiElement* element) {
    int pixelSize = element ? element->fontProperty(SuiFont()).pixelSize : 0;
    return pixelSize > 0 ? pixelSize + 6 : 18;
}

int storedSelectedIndex(const SuiElement* element, int count) {
    int fallback = count > 0 ? 0 : -1;
    int value = element ? element->intProperty("value", fallback) : fallback;
    if (value < -1) value = -1;
    if (count <= 0) return -1;
    if (value >= count) value = count - 1;
    return value;
}

int rangeMinimumOf(const SuiElement* element) {
    return element ? element->intProperty("minimum", 0) : 0;
}

int rangeMaximumOf(const SuiElement* element) {
    int minimum = rangeMinimumOf(element);
    int maximum = element ? element->intProperty("maximum", 100) : 100;
    return maximum < minimum ? minimum : maximum;
}

bool isVerticalOf(const SuiElement* element) {
    return element && element->stringProperty("orientation") == "vertical";
}

int clampInt(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

// Row index under point, -1 off-row; TableView rows sit below 1-row header.
int rowIndexAtPoint(const SuiElement* element, const SuiPoint& point, int count) {
    if (!element || count <= 0 || element->rect.isEmpty()) return -1;
    int rh = rowHeightOf(element);
    if (rh <= 0) return -1;
    int header = (element->type == SuiElementType::TableView) ? rh : 0;
    int relY = point.y - element->rect.y - header;
    if (relY < 0) return -1;
    int index = relY / rh;
    return index < count ? index : -1;
}

// Value of a Slider/ScrollBar at `point` along its orientation.
int valueAtPoint(const SuiElement* element, const SuiPoint& point) {
    int minimum = rangeMinimumOf(element);
    int maximum = rangeMaximumOf(element);
    const SuiRect& rect = element->rect;
    double fraction = 0.0;
    if (isVerticalOf(element)) {
        int span = rect.height - 1;
        if (span > 0) fraction = static_cast<double>(rect.bottom() - 1 - point.y) / span;
    } else {
        int span = rect.width - 1;
        if (span > 0) fraction = static_cast<double>(point.x - rect.x) / span;
    }
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    return clampInt(minimum + static_cast<int>(fraction * (maximum - minimum) + 0.5),
                    minimum, maximum);
}

}  // namespace

SuiWidget::SuiWidget(SuiElement* element) : element_(element) {}

SuiWidget::~SuiWidget() {}

void SuiWidget::paint(SuiPainter& painter, const SuiPaintState& state) {
    if (!element_ || !state.visible) return;
    const SuiRect rect = element_->rect;
    if (rect.isEmpty()) {
        paintChildren(painter, state);
        return;
    }
    painter.pushClip(rect);
    if (element_->hasProperty("background")) {
        SuiColor background =
            element_->colorProperty("background", SuiColor::transparent());
        if (background.a > 0) {
            int radius = cornerRadiusOf(element_);
            if (radius > 0) {
                painter.fillRoundedRect(rect, background, radius);
            } else {
                painter.fillRect(rect, background);
            }
        }
    }
    if (element_->hasProperty("borderColor")) {
        SuiColor border = element_->colorProperty("borderColor", SuiColor::black());
        int width = element_->intProperty("borderWidth", 1);
        if (width > 0) {
            int radius = cornerRadiusOf(element_);
            if (radius > 0) {
                painter.drawRoundedBorder(rect, border, width, radius);
            } else {
                painter.drawBorder(rect, border, width);
            }
        }
    }
    paintChildren(painter, state);
    painter.popClip();
}

bool SuiWidget::hitTest(const SuiPoint& point) const {
    return element_ && element_->visible && !element_->rect.isEmpty() &&
           element_->rect.contains(point);
}

bool SuiWidget::handleEvent(const SuiEvent& event) {
    if (!element_ || !element_->visible) return false;
    // Disabled inert except cleanup signals that shed pressed/focused/hover.
    if (!element_->enabled && event.type != SuiEventType::HoverLeave &&
        event.type != SuiEventType::FocusOut && event.type != SuiEventType::Released) {
        return false;
    }

    // Cleanup routes to state-holding child wherever pointer/focus moved.
    if (event.type == SuiEventType::HoverLeave || event.type == SuiEventType::FocusOut ||
        event.type == SuiEventType::Released) {
        bool anyStateChild = false;
        for (int i = childCount() - 1; i >= 0; --i) {
            SuiWidget* child = childAt(i);
            SuiElement* childElement = child ? child->element() : NULL;
            if (!childElement) continue;
            bool holds = (event.type == SuiEventType::HoverLeave && childElement->hover) ||
                         (event.type == SuiEventType::FocusOut && childElement->focused) ||
                         (event.type == SuiEventType::Released && childElement->pressed);
            if (holds) {
                anyStateChild = true;
                if (child->handleEvent(event)) return true;
            }
        }
        (void)anyStateChild;
    }

    if (isHitPointerType(event.type)) {
        if (!rect().isEmpty() && !rect().contains(event.point)) return false;
        if (handleEventInChildren(event)) return true;
    }

    bool consumed = onEvent(event);
    bool emitted = emitEvent(event);
    return consumed || emitted;
}

bool SuiWidget::onEvent(const SuiEvent& event) {
    if (!element_) return false;

    switch (event.type) {
    case SuiEventType::HoverEnter:
        element_->hover = true;
        return true;
    case SuiEventType::HoverLeave:
        element_->hover = false;
        return true;
    case SuiEventType::Pressed:
        if (!element_->enabled) return false;
        element_->pressed = true;
        return true;
    case SuiEventType::Released: {
        bool wasPressed = element_->pressed;
        element_->pressed = false;
        return wasPressed;
    }
    case SuiEventType::FocusIn: {
        bool wasFocused = element_->focused;
        element_->focused = true;
        return !wasFocused;
    }
    case SuiEventType::FocusOut: {
        bool wasFocused = element_->focused;
        element_->focused = false;
        if (wasFocused) commitBindings();
        return wasFocused;
    }
    case SuiEventType::Click:
    case SuiEventType::DoubleClick: {
        if (!element_->enabled) return false;
        const bool isDouble = event.type == SuiEventType::DoubleClick;
        switch (element_->type) {
        case SuiElementType::CheckBox:
        case SuiElementType::MenuItem:
        case SuiElementType::ToolButton: {
            if (isDouble) return false;  // toggles happen on the first click
            bool nowChecked = !element_->checked;
            setCheckedField(element_, nowChecked);
            dispatchSignal(SuiEventType::Toggled, SuiValue(nowChecked));
            commitBindings();
            return true;
        }
        case SuiElementType::RadioButton: {
            if (isDouble) return false;
            if (element_->checked) return true;  // already selected: consumed, no change
            if (element_->parent) {
                for (size_t i = 0; i < element_->parent->children.size(); ++i) {
                    SuiElement* sibling = element_->parent->children[i].get();
                    if (sibling && sibling != element_ &&
                        sibling->type == SuiElementType::RadioButton && sibling->checked) {
                        setCheckedField(sibling, false);
                    }
                }
            }
            setCheckedField(element_, true);
            dispatchSignal(SuiEventType::Toggled, SuiValue(true));
            commitBindings();
            return true;
        }
        case SuiElementType::TextBox: {
            if (isDouble) return false;
            if (!element_->focused) {
                element_->focused = true;
                dispatchSignal(SuiEventType::FocusIn, SuiValue());
            }
            return true;
        }
        case SuiElementType::ListBox:
        case SuiElementType::TreeView:
        case SuiElementType::TableView: {
            int count = 0;
            if (element_->type == SuiElementType::TreeView) {
                // Tree counts flattened rows itself; top-level count is only a bound here.
                count = itemsCountOf(element_);
                // Accept point row only via Tree override; List/Table land here directly.
                if (element_->type == SuiElementType::TreeView) {
                    // Count flattened nodes (label/children shape).
                    const SuiValue* items = element_->findProperty("items");
                    int flat = 0;
                    if (items && items->isArray()) {
                        // Iterative flatten bounded by item count walk.
                        std::vector<const SuiValue*> stack;
                        for (int i = items->size() - 1; i >= 0; --i) stack.push_back(items->at(i));
                        while (!stack.empty()) {
                            const SuiValue* node = stack.back();
                            stack.pop_back();
                            if (!node) continue;
                            ++flat;
                            const SuiValue* kids = node->find("children");
                            if (kids && kids->isArray()) {
                                for (int i = kids->size() - 1; i >= 0; --i)
                                    stack.push_back(kids->at(i));
                            }
                        }
                    }
                    count = flat;
                }
            } else {
                count = itemsCountOf(element_);
            }
            int index = rowIndexAtPoint(element_, event.point, count);
            if (index < 0) return false;
            int previous = storedSelectedIndex(element_, count);
            if (index != previous) {
                element_->properties["value"] = SuiValue(index);
                dispatchSignal(SuiEventType::SelectionChanged, SuiValue(index), index);
                commitBindings();
            }
            if (isDouble && element_->type != SuiElementType::TreeView) {
                const SuiValue* items = element_->findProperty("items");
                SuiValue payload;
                if (items && items->at(index)) payload = *items->at(index);
                dispatchSignal(SuiEventType::ItemActivated, payload, index);
            }
            return true;
        }
        case SuiElementType::Slider:
        case SuiElementType::ScrollBar: {
            if (isDouble) return false;
            int value = valueAtPoint(element_, event.point);
            if (value != element_->intProperty("value", rangeMinimumOf(element_))) {
                element_->properties["value"] = SuiValue(value);
                dispatchSignal(SuiEventType::ValueChanged, SuiValue(value));
                commitBindings();
            }
            return true;
        }
        case SuiElementType::SpinBox: {
            if (isDouble) return false;
            const SuiRect& rect = element_->rect;
            const int stripWidth = 16;
            if (rect.width < stripWidth || event.point.x < rect.right() - stripWidth)
                return false;
            int delta = event.point.y < rect.y + rect.height / 2 ? 1 : -1;
            int minimum = rangeMinimumOf(element_);
            int maximum = rangeMaximumOf(element_);
            int value = clampInt(element_->intProperty("value", minimum) + delta,
                                 minimum, maximum);
            if (value != element_->intProperty("value", minimum)) {
                element_->properties["value"] = SuiValue(value);
                dispatchSignal(SuiEventType::ValueChanged, SuiValue(value));
                commitBindings();
            }
            return true;
        }
        case SuiElementType::TabWidget: {
            if (isDouble) return false;
            int pages = static_cast<int>(element_->children.size());
            if (pages <= 0 || element_->rect.isEmpty()) return false;
            const int stripHeight = 24;
            if (event.point.y - element_->rect.y >= stripHeight) return false;
            int tabWidth = element_->rect.width / pages;
            if (tabWidth <= 0) return false;
            int index = (event.point.x - element_->rect.x) / tabWidth;
            if (index < 0 || index >= pages) return false;
            if (index != storedSelectedIndex(element_, pages)) {
                element_->properties["value"] = SuiValue(index);
                element_->properties["currentIndex"] = SuiValue(index);
                dispatchSignal(SuiEventType::SelectionChanged, SuiValue(index), index);
                commitBindings();
            }
            return true;
        }
        case SuiElementType::Button:
        case SuiElementType::RibbonButton:
            element_->pressed = false;
            return !isDouble;
        default:
            return false;
        }
    }
    default:
        return false;
    }
}

void SuiWidget::on(const std::string& signalName, SuiEventHandler handler) {
    handlers_[signalName].push_back(handler);
}

void SuiWidget::onClick(SuiEventHandler handler) { on("click", handler); }
void SuiWidget::onTextChanged(SuiEventHandler handler) { on("textChanged", handler); }
void SuiWidget::onSelectionChanged(SuiEventHandler handler) {
    on("selectionChanged", handler);
}
void SuiWidget::onValueChanged(SuiEventHandler handler) { on("valueChanged", handler); }
void SuiWidget::onToggled(SuiEventHandler handler) { on("toggled", handler); }
void SuiWidget::onItemActivated(SuiEventHandler handler) { on("itemActivated", handler); }

void SuiWidget::clearHandlers(const std::string& signalName) {
    handlers_.erase(signalName);
}

void SuiWidget::clearAllHandlers() { handlers_.clear(); }

bool SuiWidget::emitEvent(const SuiEvent& event) {
    SuiEvent filled = event;
    if (filled.signalName.empty()) filled.signalName = suiSignalName(filled.type);
    if (filled.sourceId.empty() && element_) filled.sourceId = element_->id;
    if (element_) {
        if (const std::string* slot = element_->eventSlotFor(filled.signalName)) {
            filled.slotName = *slot;
        }
    }
    std::map<std::string, std::vector<SuiEventHandler> >::const_iterator it =
        handlers_.find(filled.signalName);
    if (it == handlers_.end() || it->second.empty()) return false;
    // Copy the handler list: a handler may (un)register handlers reentrantly.
    const std::vector<SuiEventHandler> handlers = it->second;
    for (size_t i = 0; i < handlers.size(); ++i) {
        if (handlers[i]) handlers[i](filled);
    }
    return true;
}

bool SuiWidget::dispatchSignal(SuiEventType type, const SuiValue& payload) {
    SuiEvent event(type);
    event.payload = payload;
    event.point = centerOf(rect());
    return emitEvent(event);
}

bool SuiWidget::dispatchSignal(SuiEventType type, const SuiValue& payload, int itemIndex) {
    SuiEvent event(type);
    event.payload = payload;
    event.itemIndex = itemIndex;
    event.point = centerOf(rect());
    return emitEvent(event);
}

void SuiWidget::addChild(std::unique_ptr<SuiWidget> child) {
    if (child) children_.push_back(std::move(child));
}

SuiWidget* SuiWidget::findById(const std::string& searchId) {
    if (element_ && element_->id == searchId) return this;
    for (size_t i = 0; i < children_.size(); ++i) {
        if (SuiWidget* found = children_[i]->findById(searchId)) return found;
    }
    return NULL;
}

const SuiWidget* SuiWidget::findById(const std::string& searchId) const {
    if (element_ && element_->id == searchId) return this;
    for (size_t i = 0; i < children_.size(); ++i) {
        if (const SuiWidget* found = children_[i]->findById(searchId)) return found;
    }
    return NULL;
}

void SuiWidget::setBinding(const std::string& propertyName, SuiBinding binding) {
    bindings_[propertyName] = binding;
}

SuiBinding* SuiWidget::bindingFor(const std::string& propertyName) {
    std::map<std::string, SuiBinding>::iterator it = bindings_.find(propertyName);
    return it == bindings_.end() ? NULL : &it->second;
}

const SuiBinding* SuiWidget::bindingFor(const std::string& propertyName) const {
    std::map<std::string, SuiBinding>::const_iterator it = bindings_.find(propertyName);
    return it == bindings_.end() ? NULL : &it->second;
}

void SuiWidget::applyBindings() {
    if (element_) {
        for (std::map<std::string, SuiBinding>::iterator it = bindings_.begin();
             it != bindings_.end(); ++it) {
            if (!it->second.isValid()) continue;
            SuiValue value = it->second.get();
            if (value.isNull()) continue;  // keep the element's static value
            element_->properties[it->first] = value;
            if (value.isBool()) {
                if (it->first == "visible") element_->visible = value.asBool();
                else if (it->first == "enabled") element_->enabled = value.asBool();
                else if (it->first == "checked") element_->checked = value.asBool();
            }
        }
    }
    for (size_t i = 0; i < children_.size(); ++i) children_[i]->applyBindings();
}

void SuiWidget::commitBindings() {
    if (element_) {
        for (std::map<std::string, SuiBinding>::iterator it = bindings_.begin();
             it != bindings_.end(); ++it) {
            if (!it->second.isValid() || !it->second.setter) continue;
            SuiValue value;
            if (it->first == "checked") {
                value = SuiValue(element_->checked);
            } else if (it->first == "visible") {
                value = SuiValue(element_->visible);
            } else if (it->first == "enabled") {
                value = SuiValue(element_->enabled);
            } else {
                const SuiValue* property = element_->findProperty(it->first);
                if (!property) continue;  // never set: do not clobber the model
                value = *property;
            }
            it->second.set(value);
        }
    }
    for (size_t i = 0; i < children_.size(); ++i) children_[i]->commitBindings();
}

void SuiWidget::paintChildren(SuiPainter& painter, const SuiPaintState& state) {
    (void)state;
    for (size_t i = 0; i < children_.size(); ++i) {
        SuiWidget* child = children_[i].get();
        if (!child) continue;
        if (child->element() && !child->element()->visible) continue;
        child->paint(painter, child->paintState());
    }
}

bool SuiWidget::handleEventInChildren(const SuiEvent& event) {
    // Topmost-first: reverse paint order (later siblings paint on top).
    for (int i = childCount() - 1; i >= 0; --i) {
        SuiWidget* child = childAt(i);
        if (!child) continue;
        if (child->element() && !child->element()->visible) continue;
        if (isHitPointerType(event.type) && !child->hitTest(event.point)) continue;
        if (child->handleEvent(event)) return true;
    }
    return false;
}

// Factory: backend-tag check, mirror tree + wire bindings, no layout (host computes).

namespace {

std::unique_ptr<SuiWidget> buildFromElement(SuiElement* element,
                                            const SuiBindingResolver& resolver) {
    std::unique_ptr<SuiWidget> widget = SuiWidgetFactory::createWidget(element);
    if (!widget || !element) return widget;

    if (resolver) {
        for (std::map<std::string, std::string>::const_iterator it =
                 element->bindingPaths.begin();
             it != element->bindingPaths.end(); ++it) {
            if (it->second.empty()) continue;
            SuiBinding binding = resolver(it->second);
            if (binding.isValid()) widget->setBinding(it->first, binding);
        }
        // Primary "bind" path not already wired: attach under primary property.
        if (!element->bindingPath.empty()) {
            bool alreadyWired = false;
            for (std::map<std::string, std::string>::const_iterator it =
                     element->bindingPaths.begin();
                 it != element->bindingPaths.end(); ++it) {
                if (it->second == element->bindingPath) alreadyWired = true;
            }
            if (!alreadyWired) {
                const char* primaryProperty = "value";
                switch (element->type) {
                case SuiElementType::TextBox:
                case SuiElementType::Label:
                case SuiElementType::Button:
                case SuiElementType::RibbonButton:
                case SuiElementType::MenuItem:
                    primaryProperty = "text";
                    break;
                default:
                    break;
                }
                SuiBinding binding = resolver(element->bindingPath);
                if (binding.isValid()) widget->setBinding(primaryProperty, binding);
            }
        }
    }

    for (size_t i = 0; i < element->children.size(); ++i) {
        std::unique_ptr<SuiWidget> child =
            buildFromElement(element->children[i].get(), resolver);
        if (child) widget->addChild(std::move(child));
    }
    return widget;
}

}  // namespace

bool SuiWidgetFactory::isSupportedBackendTag(const std::string& painterBackendTag) {
    // "win" aliases "qt": painter is caller-chosen, tag is only a defaults key (same widget set).
    return painterBackendTag == SUI_BACKEND_QT || painterBackendTag == "win";
}

std::unique_ptr<SuiWidget> SuiWidgetFactory::createWidget(SuiElement* element) {
    if (!element) return std::unique_ptr<SuiWidget>();
    switch (element->type) {
    case SuiElementType::Window: return std::unique_ptr<SuiWidget>(new SuiWindowWidget(element));
    case SuiElementType::Dialog: return std::unique_ptr<SuiWidget>(new SuiDialogWidget(element));
    case SuiElementType::Panel: return std::unique_ptr<SuiWidget>(new SuiPanelWidget(element));
    case SuiElementType::RibbonTab: return std::unique_ptr<SuiWidget>(new SuiRibbonTabWidget(element));
    case SuiElementType::RibbonGroup: return std::unique_ptr<SuiWidget>(new SuiRibbonGroupWidget(element));
    case SuiElementType::RibbonButton: return std::unique_ptr<SuiWidget>(new SuiRibbonButtonWidget(element));
    case SuiElementType::Button: return std::unique_ptr<SuiWidget>(new SuiButtonWidget(element));
    case SuiElementType::ToolButton: return std::unique_ptr<SuiWidget>(new SuiToolButtonWidget(element));
    case SuiElementType::Label: return std::unique_ptr<SuiWidget>(new SuiLabelWidget(element));
    case SuiElementType::TextBox: return std::unique_ptr<SuiWidget>(new SuiTextBoxWidget(element));
    case SuiElementType::ComboBox: return std::unique_ptr<SuiWidget>(new SuiComboBoxWidget(element));
    case SuiElementType::CheckBox: return std::unique_ptr<SuiWidget>(new SuiCheckBoxWidget(element));
    case SuiElementType::RadioButton: return std::unique_ptr<SuiWidget>(new SuiRadioButtonWidget(element));
    case SuiElementType::Slider: return std::unique_ptr<SuiWidget>(new SuiSliderWidget(element));
    case SuiElementType::SpinBox: return std::unique_ptr<SuiWidget>(new SuiSpinBoxWidget(element));
    case SuiElementType::ListBox: return std::unique_ptr<SuiWidget>(new SuiListBoxWidget(element));
    case SuiElementType::TreeView: return std::unique_ptr<SuiWidget>(new SuiTreeWidget(element));
    case SuiElementType::TableView: return std::unique_ptr<SuiWidget>(new SuiTableWidget(element));
    case SuiElementType::ImageView: return std::unique_ptr<SuiWidget>(new SuiImageWidget(element));
    case SuiElementType::Splitter: return std::unique_ptr<SuiWidget>(new SuiSplitterWidget(element));
    case SuiElementType::TabWidget: return std::unique_ptr<SuiWidget>(new SuiTabWidget(element));
    case SuiElementType::TabPage: return std::unique_ptr<SuiWidget>(new SuiTabPageWidget(element));
    case SuiElementType::MenuBar: return std::unique_ptr<SuiWidget>(new SuiMenuBarWidget(element));
    case SuiElementType::Menu: return std::unique_ptr<SuiWidget>(new SuiMenuWidget(element));
    case SuiElementType::MenuItem: return std::unique_ptr<SuiWidget>(new SuiMenuItemWidget(element));
    case SuiElementType::ProgressBar: return std::unique_ptr<SuiWidget>(new SuiProgressBarWidget(element));
    case SuiElementType::ScrollBar: return std::unique_ptr<SuiWidget>(new SuiScrollBarWidget(element));
    case SuiElementType::WebViewPlaceholder: return std::unique_ptr<SuiWidget>(new SuiWebViewPlaceholderWidget(element));
    case SuiElementType::Spacer: return std::unique_ptr<SuiWidget>(new SuiSpacerWidget(element));
    }
    // Unknown enumerator: plain base widget instead of failing the tree.
    return std::unique_ptr<SuiWidget>(new SuiWidget(element));
}

std::unique_ptr<SuiWidget> SuiWidgetFactory::buildTree(SuiDocument& document,
                                                       const std::string& painterBackendTag) {
    return buildTree(document, painterBackendTag, SuiBindingResolver());
}

std::unique_ptr<SuiWidget> SuiWidgetFactory::buildTree(
    SuiDocument& document, const std::string& painterBackendTag,
    const SuiBindingResolver& resolver) {
    if (!isSupportedBackendTag(painterBackendTag)) return std::unique_ptr<SuiWidget>();
    SuiElement* root = document.rootElement();
    if (!root) return std::unique_ptr<SuiWidget>();
    std::unique_ptr<SuiWidget> widget = buildFromElement(root, resolver);
    if (widget) widget->applyBindings();
    return widget;
}

std::unique_ptr<SuiWidget> suiBuildTree(SuiDocument& document,
                                        const std::string& painterBackendTag,
                                        const SuiBindingResolver& resolver) {
    return SuiWidgetFactory::buildTree(document, painterBackendTag, resolver);
}

std::unique_ptr<SuiWidget> suiBuildTree(SuiDocument& document,
                                        const std::string& painterBackendTag) {
    return SuiWidgetFactory::buildTree(document, painterBackendTag);
}

} // namespace UI
} // namespace RobloxPlatform
