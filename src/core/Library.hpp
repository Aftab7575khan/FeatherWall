#pragma once

#include "Config.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_map>

namespace luminawall {

enum class LibFilter { All, Videos, Images, Favorites };

inline bool MatchesWallpaper(const WallpaperEntry& w, LibFilter filter, std::string_view query) {
    if (filter == LibFilter::Videos && w.kind != MediaKind::Video) return false;
    if (filter == LibFilter::Images && w.kind != MediaKind::Image && w.kind != MediaKind::AnimatedGif) return false;
    if (filter == LibFilter::Favorites && !w.favorite) return false;
    return query.empty() || std::search(w.name.begin(), w.name.end(), query.begin(), query.end(),
        [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }) != w.name.end();
}

// Index paths once per batch. Older configurations can have custom IDs, so
// retain the stored ID when the same Windows path is imported again.
inline std::string ImportMedia(AppConfig& cfg, const std::vector<std::string>& paths, const std::string& cacheDir) {
    std::unordered_map<std::string, size_t> byPath;
    byPath.reserve(cfg.library.size() + paths.size());
    for (size_t i = 0; i < cfg.library.size(); ++i) {
        byPath.emplace(MakeStableIdFromPath(cfg.library[i].path), i);
    }

    std::string firstId;
    for (const auto& path : paths) {
        const auto kind = DetectMediaKindFromExtension(path);
        if (kind == MediaKind::Unknown) continue;
        const auto key = MakeStableIdFromPath(path);
        auto [it, added] = byPath.emplace(key, cfg.library.size());
        if (added) {
            WallpaperEntry entry;
            entry.id = key;
            entry.name = ExtractFilenameStem(path);
            entry.path = path;
            entry.thumbPath = cacheDir + "\\" + key + ".bmp";
            entry.kind = kind;
            cfg.library.push_back(std::move(entry));
        }
        if (firstId.empty()) firstId = cfg.library[it->second].id;
    }
    return firstId;
}

} // namespace luminawall
