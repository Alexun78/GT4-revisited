// Picture quality for the device (settings/auto_quality.h): the GPUs' names, the measured bandwidth, the caps, the presets,
// the player's own settings kept, and the choices that bring the settings they need.

#include "test_framework.h"

#include "base/config.h"
#include "gt4r/settings/auto_quality.h"

#include <string>

using namespace gt4r::settings;

namespace {

DeviceFacts phone(const char* gpu, float gbps = 0) {
    DeviceFacts d;
    d.gpu = gpu, d.mobile = true, d.cinema = true, d.max_msaa = 4, d.cpu_cores = 8, d.ram_mb = 8192, d.gbps = gbps;
    return d;
}

DeviceFacts computer(const char* gpu, float gbps = 0, bool rt = false) {
    DeviceFacts d;
    d.gpu = gpu, d.mobile = false, d.cinema = true, d.ray_tracing = rt, d.max_msaa = 8, d.cpu_cores = 16, d.ram_mb = 32768, d.gbps = gbps;
    return d;
}

std::string word(const QualityWords& w, const std::string& key) {
    for (const auto& [k, v] : w)
        if (k == key) return v;
    return "";
}

std::string video(const gt3r::IniDocument& c, const char* key) { return c.get("video", key).value_or("(none)"); }

} // namespace

TEST(auto_quality_names) {
    CHECK(tier_range("Mali-G57 MC2", true).high == QualityTier::Lite);
    CHECK(tier_range("Mali-G52 MC2", true).high == QualityTier::Lite);
    CHECK(tier_range("Mali-G57", true).guess == QualityTier::Lite);
    CHECK(tier_range("Mali-G72 MP3", true).high == QualityTier::Low); // (a G7x under 4 cores)
    const TierRange g615 = tier_range("Mali-G615 MC2", true);
    CHECK(g615.low == QualityTier::Low && g615.guess == QualityTier::Medium && g615.high == QualityTier::Medium);
    CHECK(tier_range("Mali-G715 MC11", true).guess == QualityTier::High);
    CHECK(tier_range("Immortalis-G720 MC12", true).guess == QualityTier::High);
    const TierRange a730 = tier_range("Adreno (TM) 730", true);
    CHECK(a730.low == QualityTier::Medium && a730.guess == QualityTier::High && a730.high == QualityTier::High);
    CHECK(tier_range("Adreno (TM) 840", true).low == QualityTier::High);
    CHECK(tier_range("Adreno (TM) 610", true).guess == QualityTier::Lite);
    CHECK(tier_range("Adreno (TM) 506", true).guess == QualityTier::Lite);
    CHECK(tier_range("Adreno (TM) 619", true).high == QualityTier::Medium);
    CHECK(tier_range("PowerVR Rogue GE8320", true).guess == QualityTier::Lite);
    CHECK(tier_range("Intel(R) HD Graphics 4600", false).guess == QualityTier::Lite);
    CHECK(tier_range("NVIDIA GeForce RTX 4070", false).low == QualityTier::High);
    CHECK(tier_range("NVIDIA GeForce RTX 4070", false).guess == QualityTier::Ultra);
    CHECK(tier_range("Intel(R) UHD Graphics 620", false).high == QualityTier::Medium);
    CHECK(tier_range("Intel(R) Iris(R) Xe Graphics", false).high == QualityTier::Medium);
    CHECK(tier_range("AMD Radeon RX 7800 XT", false).low == QualityTier::High);
    CHECK(tier_range("AMD Radeon(TM) Graphics", false).guess == QualityTier::Medium);
    CHECK(tier_range("llvmpipe (LLVM 15.0.7, 256 bits)", false).high == QualityTier::Lite);
    CHECK(tier_range("Some new GPU", false).guess == QualityTier::High);
    CHECK(tier_range("Some new GPU", true).guess == QualityTier::Medium);
}

TEST(auto_quality_bandwidth) {
    CHECK(tier_by_bandwidth(2) == QualityTier::Lite);
    CHECK(tier_by_bandwidth(6) == QualityTier::Low);
    CHECK(tier_by_bandwidth(12) == QualityTier::Medium);
    CHECK(tier_by_bandwidth(40) == QualityTier::High);
    CHECK(tier_by_bandwidth(400) == QualityTier::Ultra);
}

TEST(auto_quality_choice) {
    // The devices at hand: a Motorola's Mali-G57 MC2 Lite whatever it measures, a Lenovo's Mali-G615 MC2 Medium, a OnePlus 10T's
    // Adreno 730 and a Pad's Adreno 840 High (phones and tablets: never Ultra), an RTX Ultra.
    CHECK(choose_tier(phone("Mali-G57 MC2", 60)).tier == QualityTier::Lite);
    CHECK(choose_tier(phone("Mali-G57 MC2")).tier == QualityTier::Lite);
    CHECK(choose_tier(phone("Mali-G615 MC2", 14)).tier == QualityTier::Medium);
    CHECK(choose_tier(phone("Mali-G615 MC2", 5)).tier == QualityTier::Low);
    CHECK(choose_tier(phone("Adreno (TM) 730", 38)).tier == QualityTier::High);
    CHECK(choose_tier(phone("Adreno (TM) 730", 15)).tier == QualityTier::Medium);
    CHECK(choose_tier(phone("Adreno (TM) 730")).tier == QualityTier::High);
    CHECK(choose_tier(phone("Adreno (TM) 840", 200)).tier == QualityTier::High);
    CHECK(choose_tier(phone("Adreno (TM) 840", 3)).tier == QualityTier::High); // (its name's floor: a bad measure)
    CHECK(choose_tier(computer("NVIDIA GeForce RTX 3060", 300, true)).tier == QualityTier::Ultra);
    CHECK(choose_tier(computer("NVIDIA GeForce RTX 3060")).tier == QualityTier::Ultra);
    CHECK(choose_tier(computer("Intel(R) UHD Graphics 620", 15)).tier == QualityTier::Medium);
    CHECK(choose_tier(computer("Intel(R) UHD Graphics 620", 5)).tier == QualityTier::Low);
    CHECK(choose_tier(computer("Unknown", 80)).tier == QualityTier::High);
    // The caps: few cores or little memory on a phone, no lighting passes (OpenGL ES).
    DeviceFacts two = phone("Some new GPU", 100);
    two.cpu_cores = 2;
    CHECK(choose_tier(two).tier == QualityTier::Lite);
    two.cpu_cores = 4;
    CHECK(choose_tier(two).tier == QualityTier::Medium);
    // Memory: under 4 GB (sxdot's Motorola: Mali-G57 MC2, 8 cores, 2 GB, 1.8 reported; a 4 GB phone reports about 3.6) Lite,
    // up to 5 GB Medium at most.
    DeviceFacts small = phone("Adreno (TM) 730", 40);
    small.ram_mb = 4600;
    CHECK(choose_tier(small).tier == QualityTier::Medium);
    small.ram_mb = 3700;
    CHECK(choose_tier(small).tier == QualityTier::Lite);
    small.ram_mb = 1850;
    CHECK(choose_tier(small).tier == QualityTier::Lite);
    DeviceFacts moto = phone("Mali-G57 MC2", 6);
    moto.ram_mb = 1850, moto.texture_compression = true;
    CHECK(choose_tier(moto).tier == QualityTier::Lite && low_memory(moto));
    const QualityWords lite = preset_words(QualityTier::Lite, moto);
    CHECK(word(lite, "texture_compression") == "on" && word(lite, "lighting_shading") == "original" && word(lite, "msaa") == "1");
    CHECK(word(lite, "dynamic_resolution") == "on" && word(lite, "limit_60fps") == "on" && word(lite, "menu_models") == "console");
    CHECK(word(preset_words(QualityTier::Low, moto), "texture_compression") == "on"); // (under 4 GB, any preset)
    moto.texture_compression = false; // (no block format the GPU draws right)
    CHECK(word(preset_words(QualityTier::Lite, moto), "texture_compression").empty());
    CHECK(word(preset_words(QualityTier::Low, phone("Mali-G57 MC2")), "texture_compression").empty()); // (8 GB)
    DeviceFacts gles = computer("NVIDIA GeForce RTX 3060", 300);
    gles.cinema = false;
    CHECK(choose_tier(gles).tier == QualityTier::Medium);
    CHECK(!choose_tier(phone("Mali-G57 MC2", 60)).why.empty());
}

TEST(auto_quality_presets) {
    const DeviceFacts p = phone("Adreno (TM) 730"), pc = computer("NVIDIA GeForce RTX 4070", 0, true);
    const QualityWords low = preset_words(QualityTier::Low, p);
    CHECK(word(low, "lighting_shading") == "original" && word(low, "msaa") == "1" && word(low, "dynamic_resolution") == "on");
    CHECK(word(low, "limit_60fps") == "on" && word(low, "render_scale") == "auto" && word(low, "upscaling") == "off");
    const QualityWords medium = preset_words(QualityTier::Medium, p);
    CHECK(word(medium, "lighting_shading") == "original" && word(medium, "msaa") == "2" && word(medium, "anisotropy") == "4");
    CHECK(word(preset_words(QualityTier::Medium, pc), "msaa") == "4" && word(preset_words(QualityTier::Medium, pc), "anisotropy") == "16");
    const QualityWords high = preset_words(QualityTier::High, p);
    // (a phone's High: sharp at the screen's own size, the original lighting, no temporal anti-aliasing or upscaling)
    CHECK(word(high, "lighting_shading") == "original" && word(high, "upscaling") == "off" && word(high, "temporal_aa") == "off");
    CHECK(word(high, "ray_tracing") == "off" && word(high, "msaa") == "2" && word(high, "render_scale") == "auto");
    CHECK(word(high, "dynamic_resolution") == "off" && word(medium, "dynamic_resolution") == "off");
    const QualityWords pc_high = preset_words(QualityTier::High, pc);
    CHECK(word(pc_high, "lighting_shading") == "full" && word(pc_high, "upscaling") == "off" && word(pc_high, "temporal_aa") == "off");
    CHECK(word(pc_high, "msaa") == "4");
    const QualityWords ultra = preset_words(QualityTier::Ultra, pc);
    CHECK(word(ultra, "lighting_shading") == "full" && word(ultra, "upscaling") == "off" && word(ultra, "ray_tracing") == "standard");
    CHECK(word(ultra, "dynamic_resolution") == "off" && word(ultra, "draw_distance") == "unlimited");
    CHECK(word(preset_words(QualityTier::Ultra, computer("AMD Radeon RX 580")), "ray_tracing") == "off"); // (no ray tracing hardware)
    // Without the lighting passes, High is the original lighting without upscaling.
    DeviceFacts gles = p;
    gles.cinema = false;
    CHECK(word(preset_words(QualityTier::High, gles), "lighting_shading") == "original");
    CHECK(word(preset_words(QualityTier::High, gles), "upscaling") == "off");
    // MSAA within what the GPU draws.
    DeviceFacts two = pc;
    two.max_msaa = 2;
    CHECK(word(preset_words(QualityTier::Ultra, two), "msaa") == "2");
}

TEST(auto_quality_player_kept) {
    const DeviceFacts p = phone("Mali-G57 MC2");
    gt3r::IniDocument c;
    CHECK(automatic_due(c));
    c.set("video", "msaa", "4"); // (the player's own, from before)
    const std::vector<std::string> kept = apply_preset(c, preset_words(QualityTier::Low, p), false);
    CHECK(kept.size() == 1 && kept[0] == "msaa");
    CHECK(video(c, "msaa") == "4" && video(c, "limit_60fps") == "on" && video(c, "dynamic_resolution") == "on");
    CHECK(!player_set(c, "limit_60fps"));
    CHECK(player_set(c, "msaa"));
    // Changed by the player afterwards: theirs; kept by a second automatic choice.
    c.set("video", "limit_60fps", "off");
    CHECK(player_set(c, "limit_60fps"));
    apply_preset(c, preset_words(QualityTier::Low, p), false);
    CHECK(video(c, "limit_60fps") == "off");
    // A preset chosen on the page: every key.
    apply_preset(c, preset_words(QualityTier::Low, p), true);
    CHECK(video(c, "limit_60fps") == "on" && video(c, "msaa") == "1");
    CHECK(config_matches(c, preset_words(QualityTier::Low, p), true));
    CHECK(!config_matches(c, preset_words(QualityTier::Medium, p), true));
    c.set("video", "picture_quality", "auto");
    CHECK(!automatic_due(c) && picture_quality(c) == "auto");
    c.set("video", "picture_quality", "nonsense");
    CHECK(picture_quality(c) == "auto");
    c.set("video", "picture_quality", "High");
    CHECK(picture_quality(c) == "high");
    // Keys left out read as their defaults: an empty config on a computer is not Low.
    gt3r::IniDocument empty;
    CHECK(!config_matches(empty, preset_words(QualityTier::Low, computer("x")), false));
    CHECK(config_matches(c, preset_words(QualityTier::Low, p), true));
}

TEST(auto_quality_needed_settings) {
    // Upscaling with the temporal anti-aliasing off: turned on (and Full lighting), no "needs temporal anti-aliasing".
    gt3r::IniDocument c;
    c.set("video", "temporal_aa", "off");
    c.set("video", "upscaling", "performance");
    QualityWords set = bring_needed(c, "upscaling", "performance", false);
    CHECK(video(c, "temporal_aa") == "on" && video(c, "lighting_shading") == "full");
    CHECK(set.size() == 2);
    // The temporal anti-aliasing turned off takes the built-in upscaling with it.
    c.set("video", "temporal_aa", "off");
    bring_needed(c, "temporal_aa", "off", false);
    CHECK(video(c, "upscaling") == "off" && video(c, "temporal_aa") == "off");
    // DLSS, FSR, ASR upscale without it: left as they are.
    gt3r::IniDocument d;
    d.set("video", "lighting_shading", "full");
    d.set("video", "upscaler", "fsr");
    d.set("video", "temporal_aa", "off");
    d.set("video", "upscaling", "quality");
    CHECK(bring_needed(d, "upscaling", "quality", false).empty());
    CHECK(video(d, "temporal_aa") == "off");
    // Back to the built-in upscaler with the anti-aliasing off: turned on.
    d.set("video", "upscaler", "temporal");
    bring_needed(d, "upscaler", "temporal", false);
    CHECK(video(d, "temporal_aa") == "on");
    // Ray tracing: Full lighting; Off brings nothing.
    gt3r::IniDocument r;
    CHECK(bring_needed(r, "ray_tracing", "off", false).empty());
    r.set("video", "ray_tracing", "standard");
    bring_needed(r, "ray_tracing", "standard", false);
    CHECK(video(r, "lighting_shading") == "full");
    // Frame generation: NVIDIA DLSS where it runs.
    gt3r::IniDocument f;
    f.set("video", "frame_generation", "on");
    bring_needed(f, "frame_generation", "on", true);
    CHECK(video(f, "upscaler") == "dlss" && video(f, "lighting_shading") == "full");
    gt3r::IniDocument g;
    g.set("video", "frame_generation", "on");
    bring_needed(g, "frame_generation", "on", false);
    CHECK(video(g, "upscaler") == "(none)");
}

TEST(auto_quality_lite_profile) {
    gt3r::IniDocument c;
    CHECK(!lite_profile(c));
    c.set("video", "picture_quality", "lite");
    CHECK(lite_profile(c));
    c.set("video", "lighting_shading", "full"); // (Full turned on since: the lighting's shaders made again)
    CHECK(!lite_profile(c));
    gt3r::IniDocument a;
    a.set("video", "picture_quality", "auto");
    a.set("picture_auto", "tier", "lite");
    CHECK(lite_profile(a));
    a.set("picture_auto", "tier", "low");
    CHECK(!lite_profile(a));
    CHECK(parse_tier("Lite") == QualityTier::Lite && std::string(tier_name(QualityTier::Lite)) == "Lite");
}
