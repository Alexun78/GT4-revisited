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
    CHECK(tier_range("Mali-G57 MC2", true).high == QualityTier::Low);
    CHECK(tier_range("Mali-G57", true).guess == QualityTier::Low);
    CHECK(tier_range("Mali-G72 MP3", true).high == QualityTier::Low); // (a G7x under 4 cores)
    const TierRange g615 = tier_range("Mali-G615 MC2", true);
    CHECK(g615.low == QualityTier::Low && g615.guess == QualityTier::Medium && g615.high == QualityTier::Medium);
    CHECK(tier_range("Mali-G715 MC11", true).guess == QualityTier::High);
    CHECK(tier_range("Immortalis-G720 MC12", true).guess == QualityTier::High);
    const TierRange a730 = tier_range("Adreno (TM) 730", true);
    CHECK(a730.low == QualityTier::Medium && a730.guess == QualityTier::High && a730.high == QualityTier::High);
    CHECK(tier_range("Adreno (TM) 840", true).low == QualityTier::High);
    CHECK(tier_range("Adreno (TM) 610", true).high == QualityTier::Low);
    CHECK(tier_range("Adreno (TM) 506", true).high == QualityTier::Low);
    CHECK(tier_range("Adreno (TM) 619", true).high == QualityTier::Medium);
    CHECK(tier_range("PowerVR Rogue GE8320", true).guess == QualityTier::Low);
    CHECK(tier_range("NVIDIA GeForce RTX 4070", false).low == QualityTier::High);
    CHECK(tier_range("NVIDIA GeForce RTX 4070", false).guess == QualityTier::Ultra);
    CHECK(tier_range("Intel(R) UHD Graphics 620", false).high == QualityTier::Medium);
    CHECK(tier_range("Intel(R) Iris(R) Xe Graphics", false).high == QualityTier::Medium);
    CHECK(tier_range("AMD Radeon RX 7800 XT", false).low == QualityTier::High);
    CHECK(tier_range("AMD Radeon(TM) Graphics", false).guess == QualityTier::Medium);
    CHECK(tier_range("llvmpipe (LLVM 15.0.7, 256 bits)", false).high == QualityTier::Low);
    CHECK(tier_range("Some new GPU", false).guess == QualityTier::High);
    CHECK(tier_range("Some new GPU", true).guess == QualityTier::Medium);
}

TEST(auto_quality_bandwidth) {
    CHECK(tier_by_bandwidth(4) == QualityTier::Low);
    CHECK(tier_by_bandwidth(12) == QualityTier::Medium);
    CHECK(tier_by_bandwidth(40) == QualityTier::High);
    CHECK(tier_by_bandwidth(400) == QualityTier::Ultra);
}

TEST(auto_quality_choice) {
    // The devices at hand: a Motorola's Mali-G57 MC2 Low whatever it measures, a Lenovo's Mali-G615 MC2 Medium, a OnePlus 10T's
    // Adreno 730 and a Pad's Adreno 840 High (phones and tablets: never Ultra), an RTX Ultra.
    CHECK(choose_tier(phone("Mali-G57 MC2", 60)).tier == QualityTier::Low);
    CHECK(choose_tier(phone("Mali-G57 MC2")).tier == QualityTier::Low);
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
    CHECK(choose_tier(two).tier == QualityTier::Low);
    two.cpu_cores = 4;
    CHECK(choose_tier(two).tier == QualityTier::Medium);
    // Memory: a 2 GB phone (sxdot's Motorola: Mali-G57 MC2, 8 cores, 1.8 GB reported) and a 3 GB one Low, a 4 GB one Medium.
    DeviceFacts small = phone("Adreno (TM) 730", 40);
    small.ram_mb = 3700;
    CHECK(choose_tier(small).tier == QualityTier::Medium);
    small.ram_mb = 2800;
    CHECK(choose_tier(small).tier == QualityTier::Low);
    small.ram_mb = 1850;
    CHECK(choose_tier(small).tier == QualityTier::Low);
    DeviceFacts moto = phone("Mali-G57 MC2", 6);
    moto.ram_mb = 1850, moto.texture_compression = true;
    CHECK(choose_tier(moto).tier == QualityTier::Low && low_memory(moto));
    CHECK(word(preset_words(QualityTier::Low, moto), "texture_compression") == "on");
    moto.texture_compression = false; // (no block format the GPU draws right)
    CHECK(word(preset_words(QualityTier::Low, moto), "texture_compression").empty());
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
    CHECK(word(high, "lighting_shading") == "full" && word(high, "upscaling") == "performance" && word(high, "temporal_aa") == "on");
    CHECK(word(high, "ray_tracing") == "off");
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
