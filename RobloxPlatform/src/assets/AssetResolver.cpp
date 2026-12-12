// ================================
// 	ROBLOX ENGINE REWRITE
//
//	AssetResolver.cpp - std::filesystem impl; fs failures return false/nullopt.
//
//	TODOS: pack provider behind resolve/readBytes (Wave 2).
// ================================

#include "RobloxPlatform/assets/AssetResolver.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace RobloxPlatform {
namespace Assets {
namespace {

namespace fs = std::filesystem;

// Normalize rel path; reject absolute/empty and ".." underflow.
bool normalizeRelativePath(const fs::path& input, fs::path& out) {
    out.clear();
    if (input.empty()) {
        return false;
    }
    // Reject absolute, UNC, drive-relative, and rooted paths.
    if (input.is_absolute() || input.has_root_name() ||
        input.has_root_directory()) {
        return false;
    }

    const fs::path dotPath(".");
    const fs::path dotDotPath("..");
    std::vector<fs::path> parts;
    for (const fs::path& part : input) {
        if (part.empty() || part == dotPath) {
            continue;
        }
        if (part == dotDotPath) {
            if (parts.empty()) {
                return false; // ".." escape above the virtual root
            }
            parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    if (parts.empty()) {
        return false; // ".", "a/.." -- names a directory, not an asset
    }

    out = parts.front();
    for (std::size_t i = 1; i < parts.size(); ++i) {
        out /= parts[i];
    }
    return true;
}

// Component-wise prefix test (root2 must not pass inside root).
bool isPathInside(const fs::path& candidate, const fs::path& root) {
    auto rootIt = root.begin();
    auto candIt = candidate.begin();
    for (; rootIt != root.end(); ++rootIt, ++candIt) {
        if (candIt == candidate.end() || *rootIt != *candIt) {
            return false;
        }
    }
    return true;
}

} // namespace

void AssetResolver::configure(std::vector<fs::path> contentRoots) {
    roots_.clear();
    for (fs::path& root : contentRoots) {
        if (root.empty()) {
            continue;
        }
        std::error_code ec;
        fs::path stored = fs::absolute(root, ec);
        if (ec) {
            stored = root;
        }
        // Canonicalise root if it exists; resolve() re-checks later.
        const fs::path canonicalRoot = fs::canonical(stored, ec);
        if (!ec) {
            stored = canonicalRoot;
        } else {
            ec.clear();
            const fs::path weak = fs::weakly_canonical(stored, ec);
            stored = ec ? stored.lexically_normal() : weak;
        }

        bool duplicate = false;
        for (const fs::path& existing : roots_) {
            if (existing == stored) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            roots_.push_back(stored);
        }
    }
}

bool AssetResolver::isSafeRelativePath(const fs::path& relativePath) {
    fs::path normalized;
    return normalizeRelativePath(relativePath, normalized);
}

std::optional<fs::path> AssetResolver::resolve(
    const fs::path& relativePath) const {
    fs::path normalized;
    if (!normalizeRelativePath(relativePath, normalized)) {
        return std::nullopt;
    }

    for (const fs::path& root : roots_) {
        std::error_code ec;
        // Fail closed: root must canonicalise now to contain the file.
        const fs::path canonicalRoot = fs::canonical(root, ec);
        if (ec) {
            continue;
        }
        const fs::path candidate = canonicalRoot / normalized;
        if (!fs::is_regular_file(candidate, ec)) {
            continue;
        }
        const fs::path canonicalCandidate = fs::canonical(candidate, ec);
        if (ec) {
            continue;
        }
        // Symlink/junction escape check: real file must stay in root.
        if (!isPathInside(canonicalCandidate, canonicalRoot)) {
            continue;
        }
        return canonicalCandidate;
    }
    return std::nullopt;
}

bool AssetResolver::exists(const fs::path& relativePath) const {
    return resolve(relativePath).has_value();
}

bool AssetResolver::readBytes(const fs::path& relativePath,
                              std::vector<std::uint8_t>& outBytes) const {
    outBytes.clear();
    const std::optional<fs::path> resolved = resolve(relativePath);
    if (!resolved) {
        return false;
    }
    // Open by path (wide on Windows), never a narrow string.
    std::ifstream in(*resolved, std::ios::binary);
    if (!in) {
        return false;
    }
    outBytes.assign(std::istreambuf_iterator<char>(in),
                    std::istreambuf_iterator<char>());
    if (in.bad()) {
        outBytes.clear();
        return false;
    }
    return true;
}

} // namespace Assets
} // namespace RobloxPlatform
