// ================================
// 	ROBLOX ENGINE REWRITE
//
//	CoreGui.cpp - CoreGui HUD load (AssetResolver + SuiDocument), health seam, MemDC double-buffered GDI paint via Wren SuiPainterWin32.
//
//	TODOS: input routing (backpack/hotbar clicks), Humanoid health source.
// ================================
#include "gui/CoreGui.h"

#include "RobloxPlatform/assets/AssetResolver.h"
#include "RobloxPlatform/ui/suiwin/SuiPainterWin32.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

using CoreGuiPainter = RobloxPlatform::UI::SuiPainterWin32;

} // namespace

bool CoreGui::load(const RobloxPlatform::Assets::AssetResolver& resolver, std::string& error) {
    error.clear();
    rootWidget_.reset();
    healthBar_ = nullptr;
    healthLabel_ = nullptr;
    loaded_ = false;
    const auto resolved = resolver.resolve("coregui.sui");
    if (!resolved.has_value()) {
        error = "coregui.sui not resolved via AssetResolver";
        return false;
    }
    document_.clear();
    if (!document_.loadFromFile(resolved->string())) {
        error = "coregui.sui loadFromFile failed";
        if (!document_.errors().empty()) error += ": " + document_.errors().front().message;
        return false;
    }
    rootWidget_ = RobloxPlatform::UI::SuiWidgetFactory::buildTree(document_, "win");
    backendTag_ = "win";
    if (!rootWidget_) {
        rootWidget_ = RobloxPlatform::UI::SuiWidgetFactory::buildTree(document_, SUI_BACKEND_QT);
        backendTag_ = "qt";
    }
    if (!rootWidget_) {
        error = "SuiWidgetFactory::buildTree failed (win and qt tags rejected)";
        document_.clear();
        return false;
    }
    const RobloxPlatform::UI::SuiValue* maxValue = document_.vars().find("healthMax");
    healthMax_ = (maxValue != nullptr && maxValue->isNumber() && maxValue->asInt(0) > 0) ? static_cast<int>(maxValue->asInt(100)) : 100;
    healthBar_ = dynamic_cast<RobloxPlatform::UI::SuiProgressBarWidget*>(rootWidget_->findById("healthBar"));
    healthLabel_ = dynamic_cast<RobloxPlatform::UI::SuiLabelWidget*>(rootWidget_->findById("healthLabel"));
    const RobloxPlatform::UI::SuiValue* healthValue = document_.vars().find("health");
    setHealth(healthValue != nullptr && healthValue->isNumber() ? static_cast<int>(healthValue->asInt(healthMax_)) : healthMax_);
    loaded_ = true;
    return true;
}

void CoreGui::setHealth(int health) {
    health_ = std::clamp(health, 0, healthMax_);
    if (healthBar_ != nullptr) healthBar_->setValue(health_);
    if (healthLabel_ != nullptr) healthLabel_->setText(std::to_string(health_));
}

bool CoreGui::paintTree(HDC memoryDc, int width, int height) {
    if (!loaded_ || rootWidget_ == nullptr || memoryDc == nullptr || width <= 0 || height <= 0) return false;
    RobloxPlatform::UI::SuiElement* rootElement = document_.rootElement();
    if (rootElement == nullptr) return false;
    CoreGuiPainter painter(memoryDc);
    RobloxPlatform::UI::SuiLayoutSolver solver;
    solver.compute(*rootElement, RobloxPlatform::UI::SuiRect(0, 0, width, height), document_.vars(), &painter);
    painter.pushClip(RobloxPlatform::UI::SuiRect(0, 0, width, height));
    rootWidget_->paint(painter, rootWidget_->paintState());
    painter.popClip();
    return true;
}

void CoreGui::paint(HDC targetDc, int width, int height) {
    if (targetDc == nullptr || width <= 0 || height <= 0) return;
    HDC memoryDc = CreateCompatibleDC(targetDc);
    if (memoryDc == nullptr) return;
    HBITMAP bitmap = CreateCompatibleBitmap(targetDc, width, height);
    if (bitmap == nullptr) {
        DeleteDC(memoryDc);
        return;
    }
    HGDIOBJ oldBitmap = SelectObject(memoryDc, bitmap);
    if (paintTree(memoryDc, width, height)) BitBlt(targetDc, 0, 0, width, height, memoryDc, 0, 0, SRCCOPY);
    SelectObject(memoryDc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memoryDc);
}

int CoreGui::countHealthPixels(int width, int height) {
    if (!loaded_ || width <= 0 || height <= 0) return 0;
    HDC screenDc = GetDC(nullptr);
    if (screenDc == nullptr) return 0;
    HDC memoryDc = CreateCompatibleDC(screenDc);
    HBITMAP bitmap = memoryDc != nullptr ? CreateCompatibleBitmap(screenDc, width, height) : nullptr;
    HGDIOBJ oldBitmap = bitmap != nullptr ? SelectObject(memoryDc, bitmap) : nullptr;
    int greenPixels = 0;
    if (bitmap != nullptr && paintTree(memoryDc, width, height)) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        std::vector<std::uint8_t> bits(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
        if (GetDIBits(memoryDc, bitmap, 0, static_cast<UINT>(height), bits.data(), &info, DIB_RGB_COLORS) == height) {
            for (std::size_t i = 0; i + 3 < bits.size(); i += 4) {
                const int blue = bits[i];
                const int green = bits[i + 1];
                const int red = bits[i + 2];
                if (green > 120 && green > red + 40 && green > blue + 40) ++greenPixels;
            }
        }
    }
    if (oldBitmap != nullptr) SelectObject(memoryDc, oldBitmap);
    if (bitmap != nullptr) DeleteObject(bitmap);
    if (memoryDc != nullptr) DeleteDC(memoryDc);
    ReleaseDC(nullptr, screenDc);
    return greenPixels;
}
