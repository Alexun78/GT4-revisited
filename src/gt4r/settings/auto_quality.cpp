#include "gt4r/settings/auto_quality.h"

#include "base/config.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace gt4r::settings {

namespace {

constexpr const char* kVideo = "video";
constexpr const char* kAuto = "picture_auto";

using T = QualityTier;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::string norm(std::string_view s) {
    std::string t = lower(s);
    const auto sp = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!t.empty() && sp(t.back())) t.pop_back();
    size_t i = 0;
    while (i < t.size() && sp(t[i])) ++i;
    t.erase(0, i);
    if (t == "1" || t == "true" || t == "yes") return "on";
    if (t == "0" || t == "false" || t == "no") return "off";
    return t;
}

// The number right after `token` in `s` (spaces and dashes skipped), -1 when none.
int number_after(const std::string& s, std::string_view token) {
    const size_t at = s.find(token);
    if (at == std::string::npos) return -1;
    size_t i = at + token.size();
    while (i < s.size()) { // ("Adreno (TM) 730": the trademark skipped)
        if (s[i] == ' ' || s[i] == '-' || s[i] == '(' || s[i] == ')') ++i;
        else if (s.compare(i, 2, "tm") == 0) i += 2;
        else break;
    }
    if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i]))) return -1;
    return std::atoi(s.c_str() + i);
}

// A Mali's cores: "MC2", "MP4" (0: not said).
int mali_cores(const std::string& s) {
    for (const char* t : {"mc", "mp"}) {
        size_t at = 0;
        while ((at = s.find(t, at)) != std::string::npos) {
            at += 2;
            if (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) return std::atoi(s.c_str() + at);
        }
    }
    return 0;
}

bool has(const std::string& s, std::string_view t) { return s.find(t) != std::string::npos; }

TierRange range(T low, T guess, T high) { return {low, guess, high}; }

TierRange mobile_range(const std::string& g) {
    if (has(g, "adreno")) {
        const int n = number_after(g, "adreno");
        if (n < 0) return has(g, "adreno x") ? range(T::Medium, T::High, T::High) : range(T::Lite, T::Medium, T::High);
        if (n >= 740) return range(T::High, T::High, T::High); // (Snapdragon 8 Gen 2 and later, the 8xx: 8 Elite)
        if (n >= 730) return range(T::Medium, T::High, T::High); // (Snapdragon 8 Gen 1)
        if (n >= 650) return range(T::Medium, T::Medium, T::High); // (650 to 725: Snapdragon 865 to 7+ Gen 2)
        if (n >= 615) return range(T::Low, T::Medium, T::Medium);  // (618 to 644: the Snapdragon 7xx and 6 Gen 1)
        if (n >= 600) return range(T::Lite, T::Lite, T::Low);      // (610 to 613)
        if (n >= 540) return range(T::Lite, T::Low, T::Medium);
        return range(T::Lite, T::Lite, T::Low);                    // (the 5xx below 540, older)
    }
    if (has(g, "mali") || has(g, "immortalis")) {
        const int cores = mali_cores(g);
        if (has(g, "immortalis")) return range(T::Medium, T::High, T::High);
        int m = number_after(g, "mali-g");
        if (m < 0) m = number_after(g, "mali g");
        if (m < 0) return range(T::Lite, T::Lite, T::Low); // (Mali-T, Mali-400: old)
        if (m >= 100) { // (the fifth generation: G310, G510 ... G615, G620, G710 ... G925)
            if (m < 500) return range(T::Lite, T::Lite, T::Low);
            if (m < 700) return cores > 0 && cores <= 2 ? range(T::Low, T::Medium, T::Medium) : range(T::Medium, T::Medium, T::High);
            return cores > 0 && cores < 7 ? range(T::Medium, T::Medium, T::High) : range(T::Medium, T::High, T::High);
        }
        if (m < 60) return cores > 0 && cores <= 3 ? range(T::Lite, T::Lite, T::Lite) : range(T::Lite, T::Lite, T::Medium); // (G31 ... G57)
        // G68, G71 ... G78
        if (cores > 0 && cores < 4) return range(T::Lite, T::Lite, T::Low);
        if (cores > 0 && cores < 10) return range(T::Low, T::Medium, T::Medium);
        return range(T::Medium, T::Medium, T::High);
    }
    if (has(g, "powervr") || has(g, "img ") || has(g, "bxm") || has(g, "ge8")) return range(T::Lite, T::Lite, T::Medium);
    if (has(g, "xclipse")) return range(T::Medium, T::High, T::High);
    if (has(g, "apple")) return range(T::Medium, T::High, T::High);
    return range(T::Lite, T::Medium, T::High);
}

TierRange desktop_range(const std::string& g) {
    if (has(g, "llvmpipe") || has(g, "swiftshader") || has(g, "basic render") || has(g, "software")) return range(T::Lite, T::Lite, T::Lite);
    if (has(g, "rtx")) return range(T::High, T::Ultra, T::Ultra);
    if (has(g, "geforce")) {
        if (has(g, " mx")) return range(T::Low, T::Medium, T::Medium);
        const int n = number_after(g, "gtx");
        if (n >= 1000) return range(T::Medium, T::High, T::Ultra); // (GTX 10xx and 16xx)
        if (n > 0) return range(T::Low, T::Medium, T::High);
        return range(T::Low, T::High, T::Ultra);
    }
    if (has(g, "radeon")) {
        const int rx = number_after(g, "rx");
        if (rx >= 6000) return range(T::High, T::Ultra, T::Ultra);
        if (rx >= 5000) return range(T::Medium, T::High, T::Ultra);
        if (rx > 0) return range(T::Low, T::Medium, T::High);
        if (has(g, "780m") || has(g, "880m") || has(g, "890m") || has(g, "8060s") || has(g, "8050s")) return range(T::Medium, T::High, T::High);
        return range(T::Low, T::Medium, T::High); // (an APU's Radeon Graphics, Vega)
    }
    if (has(g, "intel")) {
        if (has(g, "arc")) return range(T::Medium, T::High, T::Ultra);
        if (has(g, "uhd") || has(g, "iris")) return range(T::Low, T::Medium, T::Medium); // (UHD, Iris Xe: the console's picture at its best)
        return range(T::Lite, T::Lite, T::Medium); // (the HD Graphics before them)
    }
    if (has(g, "apple")) return range(T::Medium, T::High, T::Ultra);
    if (has(g, "adreno")) return range(T::Medium, T::High, T::High); // (Snapdragon X laptops)
    return range(T::Lite, T::High, T::Ultra);
}

T clamp(T t, T low, T high) { return std::clamp(t, low, high); }

// What a [video] key reads as while the config has none (settings/video.h's defaults, the Display page's).
std::string default_word(const std::string& key, bool mobile) {
    if (key == "upscaler") return "temporal";
    if (key == "menu_models") return "screen";
    if (key == "frame_generation") return "off";
    if (key == "motion_blur") return "light";
    if (key == "lighting_shading" || key == "tire_spray" || key == "car_detail" || key == "draw_distance") return "original";
    if (key == "ray_tracing" || key == "upscaling" || key == "limit_60fps" || key == "texture_compression") return "off";
    if (key == "temporal_aa") return "on";
    if (key == "msaa") return mobile ? "2" : "4";
    if (key == "anisotropy") return "4";
    if (key == "showroom_wheels") return mobile ? "off" : "on";
    if (key == "dynamic_resolution") return mobile ? "on" : "off";
    if (key == "render_scale" || key == "smoke_picture" || key == "menu_car_stage") return "auto";
    return "";
}

} // namespace

const char* tier_word(QualityTier t) {
    switch (t) {
    case T::Lite: return "lite";
    case T::Low: return "low";
    case T::Medium: return "medium";
    case T::High: return "high";
    default: return "ultra";
    }
}

const char* tier_name(QualityTier t) {
    switch (t) {
    case T::Lite: return "Lite";
    case T::Low: return "Low";
    case T::Medium: return "Medium";
    case T::High: return "High";
    default: return "Ultra";
    }
}

std::optional<QualityTier> parse_tier(std::string_view word) {
    const std::string w = norm(word);
    for (T t : {T::Lite, T::Low, T::Medium, T::High, T::Ultra})
        if (w == tier_word(t)) return t;
    return std::nullopt;
}

TierRange tier_range(std::string_view gpu, bool mobile) {
    const std::string g = lower(gpu);
    return mobile ? mobile_range(g) : desktop_range(g);
}

QualityTier tier_by_bandwidth(float gbps) {
    if (gbps < 4) return T::Lite;
    if (gbps < 8) return T::Low;
    if (gbps < 25) return T::Medium;
    if (gbps < 100) return T::High; // (an RTX 2000 Ada measures 120 to 190 from run to run)
    return T::Ultra;
}

bool low_memory(const DeviceFacts& d) { return d.ram_mb > 0 && d.ram_mb < 4096; }

TierChoice choose_tier(const DeviceFacts& d) {
    TierRange r = tier_range(d.gpu, d.mobile);
    std::string why;
    char b[96];
    T t = r.guess;
    if (d.gbps > 0) {
        t = tier_by_bandwidth(d.gbps);
        std::snprintf(b, sizeof b, "measured %.1f GB/s: %s", double(d.gbps), tier_name(t));
        why = b;
    } else {
        why = std::string("not measured, ") + (d.gpu.empty() ? "an unknown GPU" : d.gpu) + ": " + tier_name(t);
    }
    // The caps: a phone's heat, the lighting passes, few cores or little memory on a phone.
    T cap = r.high;
    const auto lower_cap = [&](T c, const char* reason) {
        if (c < cap) cap = c, why += std::string("; ") + reason + ": at most " + tier_name(c);
    };
    if (d.mobile) lower_cap(T::High, "a phone or tablet");
    if (!d.cinema) lower_cap(T::Medium, "no lighting passes");
    if (d.mobile && d.cpu_cores > 0 && d.cpu_cores <= 2) lower_cap(T::Lite, "2 processor cores");
    else if (d.mobile && d.cpu_cores > 0 && d.cpu_cores <= 4) lower_cap(T::Medium, "4 processor cores");
    // (a 2 GB phone reports about 1.8 GB, a 4 GB one about 3.6, a 6 GB one about 5.5)
    if (low_memory(d)) lower_cap(T::Lite, "under 4 GB of memory");
    else if (d.mobile && d.ram_mb > 0 && d.ram_mb < 5120) lower_cap(T::Medium, "4 GB of memory or less");
    const T low = std::min(r.low, cap);
    const T chosen = clamp(t, low, cap);
    if (chosen != t) why += std::string("; the GPU's name allows ") + tier_name(low) + " to " + tier_name(cap) + ": " + tier_name(chosen);
    return {chosen, why};
}

QualityWords preset_words(QualityTier t, const DeviceFacts& d) {
    const bool m = d.mobile;
    const auto msaa = [&](int n) { return std::to_string(std::max(1, std::min(n, d.max_msaa))); };
    QualityWords w;
    const auto add = [&](const char* k, std::string v) { w.emplace_back(k, std::move(v)); };
    // (a phone or tablet: the picture sharp at the screen's own size first; the lighting passes and the temporal
    // upscaling there drew the 3D at a third of the screen's pixels and smeared it in motion: chosen by hand only)
    const bool full = t >= T::High && d.cinema && !m;
    add("lighting_shading", full ? "full" : "original");
    add("ray_tracing", t == T::Ultra && full && d.ray_tracing ? "standard" : "off");
    add("tire_spray", full ? "volumetric" : "original");
    // (no temporal anti-aliasing chosen for anyone: it smeared the picture in motion; the edges get MSAA, the 3D the
    // screen's size; the anti-aliasing and the upscaling stay a choice by hand)
    add("temporal_aa", "off");
    add("upscaling", "off");
    switch (t) {
    case T::Lite: add("msaa", "1"), add("anisotropy", "1"); break;
    case T::Low: add("msaa", "1"), add("anisotropy", "2"); break;
    case T::Medium: add("msaa", msaa(m ? 2 : 4)), add("anisotropy", m ? "4" : "16"); break;
    case T::High: add("msaa", msaa(m ? 2 : 4)), add("anisotropy", m ? "8" : "16"); break;
    default: add("msaa", msaa(4)), add("anisotropy", "16"); break;
    }
    add("car_detail", t == T::Ultra ? "full" : t == T::High ? "high" : "original");
    add("draw_distance", t == T::Ultra ? "unlimited" : "original");
    add("showroom_wheels", t <= T::Low || (t == T::Medium && m) ? "off" : "on");
    add("render_scale", "auto");
    // (a phone that can draw the screen's size keeps it: the governor lowers the pace when it warms, never the sharpness;
    // Lite and Low phones need the dynamic resolution to reach their pace)
    add("dynamic_resolution", (t == T::Ultra && !m) || (m && t >= T::Medium) ? "off" : "on");
    add("limit_60fps", t <= T::Low ? "on" : "off");
    add("smoke_picture", t <= T::Low ? "smaller" : "auto");
    add("menu_car_stage", t <= T::Low ? "smaller" : "auto");
    if ((t == T::Lite || low_memory(d)) && d.texture_compression) add("texture_compression", "on");
    if (t == T::Lite) add("menu_models", "console");
    return w;
}

bool config_matches(const gt3r::IniDocument& c, const QualityWords& w, bool mobile) {
    for (const auto& [key, value] : w) {
        const std::string now = norm(c.get(kVideo, key).value_or(default_word(key, mobile)));
        if (now != norm(value)) return false; // (both as norm reads them: msaa = 1 reads "on" on either side)
    }
    return true;
}

bool player_set(const gt3r::IniDocument& c, const std::string& key) {
    const std::optional<std::string> now = c.get(kVideo, key);
    if (!now) return false;
    const std::optional<std::string> wrote = c.get(kAuto, key);
    return !wrote || norm(*wrote) != norm(*now);
}

std::vector<std::string> apply_preset(gt3r::IniDocument& c, const QualityWords& w, bool all) {
    std::vector<std::string> kept;
    for (const auto& [key, value] : w) {
        if (!all && player_set(c, key)) {
            kept.push_back(key);
            continue;
        }
        c.set(kVideo, key, value);
        c.set(kAuto, key, value);
    }
    return kept;
}

QualityWords bring_needed(gt3r::IniDocument& c, const std::string& key, const std::string& value, bool dlss) {
    QualityWords set;
    const auto word = [&](const char* k, const char* otherwise) { return norm(c.get(kVideo, k).value_or(otherwise)); };
    const auto put = [&](const char* k, const char* v) {
        if (word(k, default_word(k, false).c_str()) == v) return;
        c.set(kVideo, k, v);
        set.emplace_back(k, v);
    };
    const std::string v = norm(value);
    const bool on = !(v == "off" || (key == "upscaler" && v == "temporal"));
    if (on && (key == "ray_tracing" || key == "upscaler" || key == "upscaling" || key == "frame_generation"))
        put("lighting_shading", "full");
    if (key == "frame_generation" && on && dlss && !(word("upscaler", "temporal") == "dlss" || word("upscaler", "temporal") == "dlaa"))
        put("upscaler", "dlss");
    // The built-in upscaling with the temporal anti-aliasing: the anti-aliasing turned off takes the upscaling with it, any other
    // choice that leaves them apart turns the anti-aliasing on.
    const bool built_in = [&] {
        const std::string u = word("upscaler", "temporal");
        return u != "dlss" && u != "dlaa" && u != "fsr" && u != "asr";
    }();
    if (built_in && word("upscaling", "off") != "off" && word("temporal_aa", "on") == "off") {
        if (key == "temporal_aa") put("upscaling", "off");
        else put("temporal_aa", "on");
    }
    return set;
}

bool automatic_due(const gt3r::IniDocument& c) {
    if (c.get(kVideo, "picture_quality")) return false;
    const gt3r::IniDocument::Section* v = c.find(kVideo);
    return !v || v->entries.empty();
}

bool lite_profile(const gt3r::IniDocument& c) {
    const std::string q = picture_quality(c);
    const bool lite = q == "lite" || (q == "auto" && norm(c.get(kAuto, "tier").value_or("")) == "lite");
    return lite && norm(c.get(kVideo, "lighting_shading").value_or("original")) == "original"; // (Full turned on since: made)
}

bool spatial_upscaling(const gt3r::IniDocument& c) {
    const std::string w = norm(c.get(kVideo, "spatial_upscaler").value_or("auto"));
    if (w == "on" || w == "off") return w == "on";
    const std::string q = picture_quality(c);
    const std::optional<QualityTier> t = parse_tier(q == "auto" || q == "custom" ? norm(c.get(kAuto, "tier").value_or("")) : q);
    return t && *t <= QualityTier::Low;
}

std::string picture_quality(const gt3r::IniDocument& c) {
    const std::string w = norm(c.get(kVideo, "picture_quality").value_or("auto"));
    if (w == "auto" || w == "custom" || parse_tier(w)) return w;
    return "auto";
}

} // namespace gt4r::settings
