// ================================
// 	ROBLOX ENGINE REWRITE
//
//	AssetResolver.h - loose-file asset lookup, bytes only.
//
//	TODOS: packed lookup + typed loaders (Wave 2).
// ================================

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace RobloxPlatform {
namespace Assets {

class AssetResolver {
public:
    AssetResolver() = default;

    // Roots in priority order (index 0 wins); replaces previous roots.
    void configure(std::vector<std::filesystem::path> contentRoots);

    const std::vector<std::filesystem::path>& contentRoots() const noexcept {
        return roots_;
    }

    // True iff rel path is non-absolute and ".." never escapes its root.
    static bool isSafeRelativePath(const std::filesystem::path& relativePath);

    // First existing regular file across roots, canonical absolute; nullopt if none/unsafe.
    std::optional<std::filesystem::path> resolve(
        const std::filesystem::path& relativePath) const;

    // True iff resolve() would succeed.
    bool exists(const std::filesystem::path& relativePath) const;

    // Raw bytes to out (cleared on entry/failure); empty file = success, 0 bytes.
    bool readBytes(const std::filesystem::path& relativePath,
                   std::vector<std::uint8_t>& outBytes) const;

private:
    // Absolute roots as stored by configure(); order = priority.
    std::vector<std::filesystem::path> roots_;
};

} // namespace Assets
} // namespace RobloxPlatform
