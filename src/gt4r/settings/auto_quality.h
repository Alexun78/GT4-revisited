#pragma once

// Picture quality chosen for the device ([video] picture_quality, the Display page's Picture quality row): five presets, Lite,
// Low, Medium, High and Ultra, and Automatic, the one this device is given at the first start (and again when the row is set to
// it). Pure (no window, no GPU): the app measures the GPU and gathers the facts (app/app_quality.cpp), this chooses.
//
//   [video]
//   picture_quality = auto   ; auto | lite | low | medium | high | ultra | custom. At a first start (no [video] setting yet) the
//                            ; automatic preset is chosen and written, then auto.
//   [picture_auto]           ; what the automatic choice wrote into [video], key by key, and what it chose from: a [video]
//   tier = high              ; key that differs from what is written here is the player's own and is never written over by
//   gbps = 41.2              ; the automatic choice at the start (choosing a preset on the page writes every key).
//   gpu = Adreno (TM) 730
//
// The presets (preset_words):
//   Lite:   for modest devices (an entry-level GPU, under 4 GB of memory): Low, and no anisotropic filtering, the menus'
//           cars at the console's 640x448, the textures block-compressed where the GPU can (a quarter of their memory),
//           and nothing of the engine's lighting made at the start (GpuOptions::gbuffer_shaders: the app reads it as
//           it starts).
//   Low:    the original lighting, the 3D resolution automatic and dynamic, no MSAA, about 60 frames a second, the
//           tire smoke and menu car reflections reduced.
//   Medium: the original lighting, MSAA and anisotropic filtering for the device (2x and 4x on phones, 4x and 16x on
//           computers), dynamic resolution.
//   High:   Full lighting, temporal anti-aliasing and the built-in upscaling at Performance (50%), volumetric spray,
//           more car detail while the frame rate holds, dynamic resolution.
//   Ultra:  Full lighting at the native size, ray tracing (Standard) where the GPU has ray tracing hardware, every car's
//           nearest model, the course drawn without a distance limit.
//
// The choice (choose_tier): a short measure of the GPU's memory bandwidth (GB/s, the app's blit test), held within the range
// its name gives (tier_range: a Mali-G57 MC2 is Lite whatever it measures, an RTX at least High), lowered for few processor
// cores or little memory (under 4 GB: Lite); without the measure, the name's own guess. Phones and tablets go no higher
// than High (their heat); without the lighting passes (OpenGL ES) no higher than Medium.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gt3r {
class IniDocument;
}

namespace gt4r::settings {

enum class QualityTier { Lite, Low, Medium, High, Ultra };
const char* tier_word(QualityTier t); // "lite" ... "ultra" (config.ini)
const char* tier_name(QualityTier t); // "Lite" ... "Ultra" (the page)
std::optional<QualityTier> parse_tier(std::string_view word);

// What the choice and the presets depend on.
struct DeviceFacts {
    std::string gpu;        // the GPU's name as its driver gives it ("Adreno (TM) 730", "NVIDIA GeForce RTX 4070")
    bool mobile = false;    // a phone or a tablet
    bool cinema = true;     // the lighting passes can run (Vulkan or Metal, not OpenGL ES)
    bool ray_tracing = false; // ray tracing hardware the passes use (render/rt_hw.h)
    int max_msaa = 8;       // the most MSAA samples the GPU draws with
    int cpu_cores = 0;      // logical processor cores (0: not known)
    int ram_mb = 0;         // system memory (0: not known)
    bool texture_compression = false; // the GPU block-compresses textures (ASTC, BC7, BC3: [video] texture_compression)
    float gbps = 0;         // the measured bandwidth, GB/s (0: not measured)
};

// The tiers a GPU's name allows, and the one it is guessed at without a measure.
struct TierRange {
    QualityTier low = QualityTier::Low, guess = QualityTier::Medium, high = QualityTier::Ultra;
};
TierRange tier_range(std::string_view gpu, bool mobile);

// The tier a measured bandwidth points to: under 4 GB/s Lite, under 8 Low, under 25 Medium, under 100 High, above that Ultra.
QualityTier tier_by_bandwidth(float gbps);

struct TierChoice {
    QualityTier tier = QualityTier::Medium;
    std::string why; // for the log: "measured 41.2 GB/s: High; Adreno 7xx: Medium to High"
};
TierChoice choose_tier(const DeviceFacts& d);

// Under 4 GB of system memory (a 2, 3 or 4 GB phone, which reports a little less): Lite, the textures compressed.
bool low_memory(const DeviceFacts& d);

// A preset as [video] words, key by key.
using QualityWords = std::vector<std::pair<std::string, std::string>>;
QualityWords preset_words(QualityTier t, const DeviceFacts& d);

// Whether the config's [video] holds the preset (keys left out read as their defaults).
bool config_matches(const gt3r::IniDocument& c, const QualityWords& w, bool mobile);
// A [video] key the player set: there, and not what the automatic choice wrote ([picture_auto]).
bool player_set(const gt3r::IniDocument& c, const std::string& key);
// Writes the preset into [video] and records it in [picture_auto]. Without `all`, the keys the player set are left as they
// are. Returns the keys left.
std::vector<std::string> apply_preset(gt3r::IniDocument& c, const QualityWords& w, bool all);

// What a Display row's choice brings with it, so that no choice is left without effect (no "needs ..." to find out about):
// ray tracing, an upscaler, upscaling or frame generation turn Full lighting on (the motion blur and the temporal
// anti-aliasing, the lighting's own finishing, stay greyed without it);
// the built-in upscaling turns the temporal anti-aliasing on (it rebuilds the picture from it), and the temporal anti-aliasing
// turned off turns that upscaling off; frame generation takes NVIDIA DLSS (`dlss`: it can run). Written into [video] with
// the choice (`key` = `value`, already set); returns what else was set, as key = value.
QualityWords bring_needed(gt3r::IniDocument& c, const std::string& key, const std::string& value, bool dlss);

// The automatic choice is due at the start: a first start, no display setting in the config yet. (A config from an earlier
// version keeps the look it had: its player chooses Automatic on the page.)
bool automatic_due(const gt3r::IniDocument& c);
// The configured choice: "auto", a tier's word, or "custom".
// Lite in use (chosen, or Automatic chosen as Lite): the start makes nothing of the engine's lighting passes.
bool lite_profile(const gt3r::IniDocument& c);
std::string picture_quality(const gt3r::IniDocument& c);
// [video] spatial_upscaler = auto | on | off: a 3D picture drawn smaller than the screen (the 3D resolution under 100%, the
// dynamic resolution) enlarged with sharper edges than the bilinear filter (the engine's GpuContext::spatial_upscale, in the
// composite: no pass of its own, no history). Automatic: on with Lite and Low (chosen, or Automatic chosen as either; Custom
// as the automatic choice was), where the picture is often small and nothing else rebuilds it; off with the others.
bool spatial_upscaling(const gt3r::IniDocument& c);

} // namespace gt4r::settings
