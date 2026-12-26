#include "Config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <variant>

namespace luminawall {

namespace {

// Minimal self-contained JSON AST (~170 lines) to avoid external header bloat.
struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject> data{nullptr};

    bool IsObject() const { return std::holds_alternative<JsonObject>(data); }
    bool IsArray() const { return std::holds_alternative<JsonArray>(data); }
    bool IsString() const { return std::holds_alternative<std::string>(data); }
    bool IsBool() const { return std::holds_alternative<bool>(data); }
    bool IsNumber() const { return std::holds_alternative<double>(data); }

    const JsonObject* AsObject() const { return std::get_if<JsonObject>(&data); }
    const JsonArray* AsArray() const { return std::get_if<JsonArray>(&data); }
    std::string AsString(const std::string& def = "") const {
        if (auto p = std::get_if<std::string>(&data)) return *p;
        return def;
    }
    bool AsBool(bool def = false) const {
        if (auto p = std::get_if<bool>(&data)) return *p;
        return def;
    }
    double AsDouble(double def = 0.0) const {
        if (auto p = std::get_if<double>(&data)) return *p;
        return def;
    }
    int AsInt(int def = 0) const {
        if (auto p = std::get_if<double>(&data)) return static_cast<int>(*p);
        return def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& s) : src_(s) {}

    bool Parse(JsonValue& out) {
        SkipWs();
        if (!ParseValue(out)) return false;
        SkipWs();
        return pos_ == src_.size();
    }

private:
    const std::string& src_;
    size_t pos_ = 0;

    void SkipWs() {
        while (pos_ < src_.size()) {
            unsigned char c = static_cast<unsigned char>(src_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool Match(char c) {
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool ParseValue(JsonValue& out) {
        SkipWs();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '{') return ParseObject(out);
        if (c == '[') return ParseArray(out);
        if (c == '"') {
            std::string str;
            if (!ParseString(str)) return false;
            out.data = std::move(str);
            return true;
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return ParseNumber(out);
        }
        return false;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool ParseHex4(uint32_t& val) {
        if (pos_ + 4 > src_.size()) return false;
        val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool ParseString(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() &&
                            src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low)) return false;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(JsonValue& out) {
        const char* start = src_.c_str() + pos_;
        char* endPtr = nullptr;
        double val = std::strtod(start, &endPtr);
        if (endPtr == start) return false;
        pos_ = static_cast<size_t>(endPtr - src_.c_str());
        out.data = val;
        return true;
    }

    bool ParseArray(JsonValue& out) {
        if (!Match('[')) return false;
        JsonArray arr;
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out.data = std::move(arr);
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!ParseValue(elem)) return false;
            arr.push_back(std::move(elem));
            if (Match(']')) break;
            if (!Match(',')) return false;
        }
        out.data = std::move(arr);
        return true;
    }

    bool ParseObject(JsonValue& out) {
        if (!Match('{')) return false;
        JsonObject obj;
        SkipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out.data = std::move(obj);
            return true;
        }
        while (true) {
            SkipWs();
            std::string key;
            if (!ParseString(key)) return false;
            if (!Match(':')) return false;
            JsonValue val;
            if (!ParseValue(val)) return false;
            obj[std::move(key)] = std::move(val);
            if (Match('}')) break;
            if (!Match(',')) return false;
        }
        out.data = std::move(obj);
        return true;
    }
};

std::string EscapeJsonString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

const JsonValue* GetField(const JsonObject* obj, const char* key) {
    if (!obj) return nullptr;
    auto it = obj->find(key);
    return it == obj->end() ? nullptr : &it->second;
}

} // namespace

WallpaperEntry* AppConfig::FindWallpaper(const std::string& id) {
    for (auto& w : library) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

const WallpaperEntry* AppConfig::FindWallpaper(const std::string& id) const {
    for (const auto& w : library) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

WallpaperEntry* AppConfig::FindWallpaperByPath(const std::string& path) {
    for (auto& w : library) {
        if (w.path == path) return &w;
    }
    return nullptr;
}

void AppConfig::ClampAll() {
    if (fpsLimit != 0 && fpsLimit != 15 && fpsLimit != 24 && fpsLimit != 30 && fpsLimit != 60) {
        fpsLimit = 30;
    }
    resolutionScalePct = std::clamp(resolutionScalePct, 40, 100);
    playlistIntervalSec = std::clamp(playlistIntervalSec, 0, 86400);
    accentR = std::clamp(accentR, 0.0f, 1.0f);
    accentG = std::clamp(accentG, 0.0f, 1.0f);
    accentB = std::clamp(accentB, 0.0f, 1.0f);
    uiScale = std::clamp(uiScale, 0.85f, 1.60f);
    for (auto& w : library) {
        w.volume = std::clamp(w.volume, 0.0f, 1.0f);
        w.playbackSpeed = std::clamp(w.playbackSpeed, 0.25f, 2.0f);
        w.adjustments.Clamp();
    }
}

std::string MakeStableIdFromPath(const std::string& pathUtf8) {
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : pathUtf8) {
        unsigned char lc = static_cast<unsigned char>(std::tolower(c));
        if (lc == '/') lc = '\\';
        hash ^= lc;
        hash *= 1099511628211ULL;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "wp_%016llx", static_cast<unsigned long long>(hash));
    return std::string(buf);
}

std::string ExtractFilenameStem(const std::string& pathUtf8) {
    size_t slash = pathUtf8.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? pathUtf8 : pathUtf8.substr(slash + 1);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) {
        base.resize(dot);
    }
    return base.empty() ? std::string("Untitled Wallpaper") : base;
}

std::string SerializeConfigToJson(const AppConfig& cfg) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4);
    auto bstr = [](bool b) { return b ? "true" : "false"; };

    oss << "{\n";
    oss << "  \"version\": " << cfg.version << ",\n";
    oss << "  \"activeWallpaperId\": " << EscapeJsonString(cfg.activeWallpaperId) << ",\n";
    oss << "  \"multiMonitorMode\": " << static_cast<int>(cfg.multiMonitorMode) << ",\n";
    oss << "  \"fpsLimit\": " << cfg.fpsLimit << ",\n";
    oss << "  \"resolutionPreset\": " << static_cast<int>(cfg.resolutionPreset) << ",\n";
    oss << "  \"resolutionScalePct\": " << cfg.resolutionScalePct << ",\n";
    oss << "  \"decodePreference\": " << static_cast<int>(cfg.decodePreference) << ",\n";
    oss << "  \"ecoTrimMemory\": " << bstr(cfg.ecoTrimMemory) << ",\n";
    oss << "  \"unloadAudioWhenMuted\": " << bstr(cfg.unloadAudioWhenMuted) << ",\n";
    oss << "  \"pauseOnFullscreen\": " << bstr(cfg.pauseOnFullscreen) << ",\n";
    oss << "  \"pauseOnMaximized\": " << bstr(cfg.pauseOnMaximized) << ",\n";
    oss << "  \"pauseOnDesktopCovered\": " << bstr(cfg.pauseOnDesktopCovered) << ",\n";
    oss << "  \"pauseOnBattery\": " << bstr(cfg.pauseOnBattery) << ",\n";
    oss << "  \"pauseOnBatterySaver\": " << bstr(cfg.pauseOnBatterySaver) << ",\n";
    oss << "  \"pauseOnRemoteOrLock\": " << bstr(cfg.pauseOnRemoteOrLock) << ",\n";
    oss << "  \"playlistEnabled\": " << bstr(cfg.playlistEnabled) << ",\n";
    oss << "  \"playlistShuffle\": " << bstr(cfg.playlistShuffle) << ",\n";
    oss << "  \"playlistIntervalSec\": " << cfg.playlistIntervalSec << ",\n";
    oss << "  \"darkMode\": " << bstr(cfg.darkMode) << ",\n";
    oss << "  \"runAtStartup\": " << bstr(cfg.runAtStartup) << ",\n";
    oss << "  \"startMinimized\": " << bstr(cfg.startMinimized) << ",\n";
    oss << "  \"minimizeToTrayOnClose\": " << bstr(cfg.minimizeToTrayOnClose) << ",\n";
    oss << "  \"restoreStaticWallpaperOnExit\": " << bstr(cfg.restoreStaticWallpaperOnExit) << ",\n";
    oss << "  \"showTrayNotifications\": " << bstr(cfg.showTrayNotifications) << ",\n";
    oss << "  \"hotkeysEnabled\": " << bstr(cfg.hotkeysEnabled) << ",\n";
    oss << "  \"accentR\": " << cfg.accentR << ",\n";
    oss << "  \"accentG\": " << cfg.accentG << ",\n";
    oss << "  \"accentB\": " << cfg.accentB << ",\n";
    oss << "  \"uiScale\": " << cfg.uiScale << ",\n";

    oss << "  \"monitorBindings\": [\n";
    for (size_t i = 0; i < cfg.monitorBindings.size(); ++i) {
        const auto& mb = cfg.monitorBindings[i];
        oss << "    { \"deviceName\": " << EscapeJsonString(mb.deviceName)
            << ", \"wallpaperId\": " << EscapeJsonString(mb.wallpaperId) << " }";
        if (i + 1 < cfg.monitorBindings.size()) oss << ",";
        oss << "\n";
    }
    oss << "  ],\n";

    oss << "  \"library\": [\n";
    for (size_t i = 0; i < cfg.library.size(); ++i) {
        const auto& w = cfg.library[i];
        oss << "    {\n";
        oss << "      \"id\": " << EscapeJsonString(w.id) << ",\n";
        oss << "      \"name\": " << EscapeJsonString(w.name) << ",\n";
        oss << "      \"path\": " << EscapeJsonString(w.path) << ",\n";
        oss << "      \"thumbPath\": " << EscapeJsonString(w.thumbPath) << ",\n";
        oss << "      \"kind\": " << static_cast<int>(w.kind) << ",\n";
        oss << "      \"width\": " << w.width << ",\n";
        oss << "      \"height\": " << w.height << ",\n";
        oss << "      \"fps\": " << w.fps << ",\n";
        oss << "      \"durationSec\": " << w.durationSec << ",\n";
        oss << "      \"favorite\": " << bstr(w.favorite) << ",\n";
        oss << "      \"fitMode\": " << static_cast<int>(w.fitMode) << ",\n";
        oss << "      \"muted\": " << bstr(w.muted) << ",\n";
        oss << "      \"volume\": " << w.volume << ",\n";
        oss << "      \"playbackSpeed\": " << w.playbackSpeed << ",\n";
        oss << "      \"loop\": " << bstr(w.loop) << ",\n";
        oss << "      \"adjustments\": {\n";
        oss << "        \"brightness\": " << w.adjustments.brightness << ",\n";
        oss << "        \"contrast\": " << w.adjustments.contrast << ",\n";
        oss << "        \"saturation\": " << w.adjustments.saturation << ",\n";
        oss << "        \"gamma\": " << w.adjustments.gamma << ",\n";
        oss << "        \"hueShiftDeg\": " << w.adjustments.hueShiftDeg << ",\n";
        oss << "        \"vignette\": " << w.adjustments.vignette << ",\n";
        oss << "        \"blur\": " << w.adjustments.blur << ",\n";
        oss << "        \"tintStrength\": " << w.adjustments.tintStrength << ",\n";
        oss << "        \"tintR\": " << w.adjustments.tintR << ",\n";
        oss << "        \"tintG\": " << w.adjustments.tintG << ",\n";
        oss << "        \"tintB\": " << w.adjustments.tintB << ",\n";
        oss << "        \"flipH\": " << bstr(w.adjustments.flipH) << ",\n";
        oss << "        \"flipV\": " << bstr(w.adjustments.flipV) << "\n";
        oss << "      }\n";
        oss << "    }";
        if (i + 1 < cfg.library.size()) oss << ",";
        oss << "\n";
    }
    oss << "  ]\n";
    oss << "}\n";
    return oss.str();
}

bool DeserializeConfigFromJson(const std::string& jsonText, AppConfig& outCfg) {
    JsonValue rootVal;
    JsonParser parser(jsonText);
    if (!parser.Parse(rootVal) || !rootVal.IsObject()) {
        return false;
    }
    const JsonObject* root = rootVal.AsObject();

    AppConfig cfg;
    if (auto* v = GetField(root, "version")) cfg.version = v->AsInt(2);
    if (auto* v = GetField(root, "activeWallpaperId")) cfg.activeWallpaperId = v->AsString();
    if (auto* v = GetField(root, "multiMonitorMode")) {
        int mm = std::clamp(v->AsInt(1), 0, 3);
        cfg.multiMonitorMode = static_cast<MultiMonitorMode>(mm);
    }
    if (auto* v = GetField(root, "fpsLimit")) cfg.fpsLimit = v->AsInt(30);
    if (auto* v = GetField(root, "resolutionPreset")) {
        int rp = std::clamp(v->AsInt(0), 0, 5);
        cfg.resolutionPreset = static_cast<ResolutionPreset>(rp);
    }
    if (auto* v = GetField(root, "resolutionScalePct")) cfg.resolutionScalePct = v->AsInt(100);
    if (auto* v = GetField(root, "decodePreference")) {
        int dp = std::clamp(v->AsInt(0), 0, 2);
        cfg.decodePreference = static_cast<DecodePreference>(dp);
    }
    if (auto* v = GetField(root, "ecoTrimMemory")) cfg.ecoTrimMemory = v->AsBool(true);
    if (auto* v = GetField(root, "unloadAudioWhenMuted")) cfg.unloadAudioWhenMuted = v->AsBool(true);
    if (auto* v = GetField(root, "pauseOnFullscreen")) cfg.pauseOnFullscreen = v->AsBool(true);
    if (auto* v = GetField(root, "pauseOnMaximized")) cfg.pauseOnMaximized = v->AsBool(false);
    if (auto* v = GetField(root, "pauseOnDesktopCovered")) cfg.pauseOnDesktopCovered = v->AsBool(false);
    if (auto* v = GetField(root, "pauseOnBattery")) cfg.pauseOnBattery = v->AsBool(false);
    if (auto* v = GetField(root, "pauseOnBatterySaver")) cfg.pauseOnBatterySaver = v->AsBool(true);
    if (auto* v = GetField(root, "pauseOnRemoteOrLock")) cfg.pauseOnRemoteOrLock = v->AsBool(true);
    if (auto* v = GetField(root, "playlistEnabled")) cfg.playlistEnabled = v->AsBool(false);
    if (auto* v = GetField(root, "playlistShuffle")) cfg.playlistShuffle = v->AsBool(false);
    if (auto* v = GetField(root, "playlistIntervalSec")) cfg.playlistIntervalSec = v->AsInt(0);
    if (auto* v = GetField(root, "darkMode")) cfg.darkMode = v->AsBool(true);
    if (auto* v = GetField(root, "runAtStartup")) cfg.runAtStartup = v->AsBool(false);
    if (auto* v = GetField(root, "startMinimized")) cfg.startMinimized = v->AsBool(false);
    if (auto* v = GetField(root, "minimizeToTrayOnClose")) cfg.minimizeToTrayOnClose = v->AsBool(true);
    if (auto* v = GetField(root, "restoreStaticWallpaperOnExit")) cfg.restoreStaticWallpaperOnExit = v->AsBool(true);
    if (auto* v = GetField(root, "showTrayNotifications")) cfg.showTrayNotifications = v->AsBool(true);
    if (auto* v = GetField(root, "hotkeysEnabled")) cfg.hotkeysEnabled = v->AsBool(true);
    if (auto* v = GetField(root, "accentR")) cfg.accentR = static_cast<float>(v->AsDouble(0.22));
    if (auto* v = GetField(root, "accentG")) cfg.accentG = static_cast<float>(v->AsDouble(0.58));
    if (auto* v = GetField(root, "accentB")) cfg.accentB = static_cast<float>(v->AsDouble(0.98));
    if (auto* v = GetField(root, "uiScale")) cfg.uiScale = static_cast<float>(v->AsDouble(1.0));

    if (auto* bindings = GetField(root, "monitorBindings")) {
        if (const JsonArray* arr = bindings->AsArray()) {
            for (const auto& item : *arr) {
                if (const JsonObject* obj = item.AsObject()) {
                    MonitorBinding mb;
                    if (auto* d = GetField(obj, "deviceName")) mb.deviceName = d->AsString();
                    if (auto* w = GetField(obj, "wallpaperId")) mb.wallpaperId = w->AsString();
                    if (!mb.deviceName.empty()) {
                        cfg.monitorBindings.push_back(std::move(mb));
                    }
                }
            }
        }
    }

    if (auto* lib = GetField(root, "library")) {
        if (const JsonArray* arr = lib->AsArray()) {
            for (const auto& item : *arr) {
                const JsonObject* obj = item.AsObject();
                if (!obj) continue;
                WallpaperEntry w;
                if (auto* f = GetField(obj, "id")) w.id = f->AsString();
                if (auto* f = GetField(obj, "name")) w.name = f->AsString();
                if (auto* f = GetField(obj, "path")) w.path = f->AsString();
                if (auto* f = GetField(obj, "thumbPath")) w.thumbPath = f->AsString();
                if (auto* f = GetField(obj, "kind")) w.kind = static_cast<MediaKind>(std::clamp(f->AsInt(1), 0, 3));
                if (auto* f = GetField(obj, "width")) w.width = f->AsInt(0);
                if (auto* f = GetField(obj, "height")) w.height = f->AsInt(0);
                if (auto* f = GetField(obj, "fps")) w.fps = f->AsDouble(0.0);
                if (auto* f = GetField(obj, "durationSec")) w.durationSec = f->AsDouble(0.0);
                if (auto* f = GetField(obj, "favorite")) w.favorite = f->AsBool(false);
                if (auto* f = GetField(obj, "fitMode")) w.fitMode = static_cast<FitMode>(std::clamp(f->AsInt(0), 0, 4));
                if (auto* f = GetField(obj, "muted")) w.muted = f->AsBool(true);
                if (auto* f = GetField(obj, "volume")) w.volume = static_cast<float>(f->AsDouble(0.5));
                if (auto* f = GetField(obj, "playbackSpeed")) w.playbackSpeed = static_cast<float>(f->AsDouble(1.0));
                if (auto* f = GetField(obj, "loop")) w.loop = f->AsBool(true);

                if (auto* adjVal = GetField(obj, "adjustments")) {
                    if (const JsonObject* adj = adjVal->AsObject()) {
                        if (auto* f = GetField(adj, "brightness")) w.adjustments.brightness = static_cast<float>(f->AsDouble(0.0));
                        if (auto* f = GetField(adj, "contrast")) w.adjustments.contrast = static_cast<float>(f->AsDouble(1.0));
                        if (auto* f = GetField(adj, "saturation")) w.adjustments.saturation = static_cast<float>(f->AsDouble(1.0));
                        if (auto* f = GetField(adj, "gamma")) w.adjustments.gamma = static_cast<float>(f->AsDouble(1.0));
                        if (auto* f = GetField(adj, "hueShiftDeg")) w.adjustments.hueShiftDeg = static_cast<float>(f->AsDouble(0.0));
                        if (auto* f = GetField(adj, "vignette")) w.adjustments.vignette = static_cast<float>(f->AsDouble(0.0));
                        if (auto* f = GetField(adj, "blur")) w.adjustments.blur = static_cast<float>(f->AsDouble(0.0));
                        if (auto* f = GetField(adj, "tintStrength")) w.adjustments.tintStrength = static_cast<float>(f->AsDouble(0.0));
                        if (auto* f = GetField(adj, "tintR")) w.adjustments.tintR = static_cast<float>(f->AsDouble(0.12));
                        if (auto* f = GetField(adj, "tintG")) w.adjustments.tintG = static_cast<float>(f->AsDouble(0.45));
                        if (auto* f = GetField(adj, "tintB")) w.adjustments.tintB = static_cast<float>(f->AsDouble(0.85));
                        if (auto* f = GetField(adj, "flipH")) w.adjustments.flipH = f->AsBool(false);
                        if (auto* f = GetField(adj, "flipV")) w.adjustments.flipV = f->AsBool(false);
                    }
                }

                if (w.path.empty()) continue;
                if (w.id.empty()) w.id = MakeStableIdFromPath(w.path);
                if (w.name.empty()) w.name = ExtractFilenameStem(w.path);
                if (w.kind == MediaKind::Unknown) w.kind = DetectMediaKindFromExtension(w.path);
                cfg.library.push_back(std::move(w));
            }
        }
    }

    cfg.ClampAll();
    outCfg = std::move(cfg);
    return true;
}

static std::filesystem::path PathFromUtf8(const std::string& s) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

bool LoadConfigFile(const std::string& filePathUtf8, AppConfig& outCfg) {
    std::filesystem::path p = PathFromUtf8(filePathUtf8);
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return DeserializeConfigFromJson(ss.str(), outCfg);
}

bool SaveConfigFile(const std::string& filePathUtf8, const AppConfig& cfg) {
    std::error_code ec;
    std::filesystem::path p = PathFromUtf8(filePathUtf8);
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path(), ec);
    }
    std::filesystem::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        std::string json = SerializeConfigToJson(cfg);
        ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
        if (!ofs.good()) return false;
    }
    std::filesystem::rename(tmp, p, ec);
    if (ec) {
        std::filesystem::remove(p, ec);
        ec.clear();
        std::filesystem::rename(tmp, p, ec);
    }
    return !ec;
}

CliOptions ParseCommandLineArgs(const std::vector<std::string>& args) {
    CliOptions opts;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--minimized" || a == "-m") {
            opts.startMinimized = true;
        } else if (a == "--settings" || a == "-s") {
            opts.openSettings = true;
        } else if (a == "--exit" || a == "--quit") {
            opts.exitExisting = true;
        } else if (a == "--diag") {
            opts.runDiagnostics = true;
        } else if (a == "--pick-file") {
            opts.pickFiles = true;
        } else if (a == "--pick-folder") {
            opts.pickFolder = true;
        } else if (a == "--install" || a == "--setup") {
            opts.installWizard = true;
        } else if (a == "--uninstall") {
            opts.uninstallApp = true;
        } else if (a == "--portable") {
            opts.portableMode = true;
        } else if (a == "--installed") {
            opts.installedLaunch = true;
        } else if (a == "--make-thumb" && i + 2 < args.size()) {
            opts.makeThumb = true;
            opts.thumbInput = args[++i];
            opts.thumbOutput = args[++i];
        } else if (a == "--apply" && i + 1 < args.size()) {
            opts.applyPath = args[++i];
        }
    }
    return opts;
}

} // namespace luminawall
