// Picture quality for the device (settings/auto_quality.h): the GPU's facts and a short measure of its memory bandwidth, the
// automatic preset written at a first start, and the presets the Display page's Picture quality row chooses.

#include "gt4r/app/app.h"

#include "base/log.h"
#include "platform/render_scale.h"
#include "render/gpu_context.h"
#include "render/rt_hw.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace gt4r {

namespace {

std::string gpu_name(gt3r::render::GpuContext* gpu) {
    if (!gpu) return {};
#if GT3R_GLES
    if (gpu->gles()) return gt3r::render::gles::description();
#endif
    const SDL_PropertiesID p = SDL_GetGPUDeviceProperties(gpu->device());
    return p ? SDL_GetStringProperty(p, SDL_PROP_GPU_DEVICE_NAME_STRING, "") : "";
}

std::string one_decimal(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", double(v));
    return b;
}

} // namespace

// Two 2048 x 2048 pictures of noise (16 MB each, past the GPU's caches; noise, as a tile GPU's frame-buffer compression
// would shrink a plain one) copied one onto the other: a few to start, then rounds of 12 (more on a fast GPU, a round of
// about 20 ms) for a quarter of a second (at least 3 rounds; an idle GPU clocks up meanwhile), the fastest round taken.
// Each copy reads and writes 32 MB: the bandwidth the passes at the picture's size live on, measured in 0.2 to 0.5
// second.
float App::measure_gpu_bandwidth() {
    if (!gpu_) return 0;
    SDL_GPUDevice* dev = gpu_->device();
    constexpr Uint32 kSize = 2048, kBytes = kSize * kSize * 4;
    constexpr int kCopies = 12, kMinRounds = 3, kMaxRounds = 60;
    constexpr double kMinSeconds = 0.25; // (an idle GPU clocks up within a tenth of a second or so: rounds until then)
    SDL_GPUTextureCreateInfo ti{};
    ti.type = SDL_GPU_TEXTURETYPE_2D;
    ti.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ti.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    ti.width = ti.height = kSize;
    ti.layer_count_or_depth = 1;
    ti.num_levels = 1;
    SDL_GPUTexture* tex[2] = {SDL_CreateGPUTexture(dev, &ti), SDL_CreateGPUTexture(dev, &ti)};
    SDL_GPUTransferBufferCreateInfo bi{};
    bi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    bi.size = kBytes;
    SDL_GPUTransferBuffer* up = tex[0] && tex[1] ? SDL_CreateGPUTransferBuffer(dev, &bi) : nullptr;
    float gbps = 0;
    const auto run = [&](int copies, bool upload) -> double { // the seconds the GPU took, < 0 on failure
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(dev);
        if (!cmd) return -1;
        if (upload) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = up;
            SDL_GPUTextureRegion dst{};
            dst.w = dst.h = kSize, dst.d = 1;
            for (SDL_GPUTexture* t : tex) dst.texture = t, SDL_UploadToGPUTexture(copy, &src, &dst, false);
            SDL_EndGPUCopyPass(copy);
        }
        for (int i = 0; i < copies; ++i) {
            SDL_GPUBlitInfo b{};
            b.source.texture = tex[i & 1], b.source.w = b.source.h = kSize;
            b.destination.texture = tex[(i + 1) & 1], b.destination.w = b.destination.h = kSize;
            b.load_op = SDL_GPU_LOADOP_DONT_CARE;
            b.filter = SDL_GPU_FILTER_NEAREST;
            SDL_BlitGPUTexture(cmd, &b);
        }
        const Uint64 t0 = SDL_GetTicksNS();
        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (!fence) return -1;
        const bool ok = SDL_WaitForGPUFences(dev, true, &fence, 1);
        const Uint64 t1 = SDL_GetTicksNS();
        SDL_ReleaseGPUFence(dev, fence);
        return ok ? double(t1 - t0) / 1e9 : -1;
    };
    if (up) {
        if (Uint32* p = static_cast<Uint32*>(SDL_MapGPUTransferBuffer(dev, up, false))) {
            Uint32 x = 0x9E3779B9u;
            for (Uint32 i = 0; i < kSize * kSize; ++i) x ^= x << 13, x ^= x >> 17, x ^= x << 5, p[i] = x;
            SDL_UnmapGPUTransferBuffer(dev, up);
            double best = 1e9;
            const Uint64 t_start = SDL_GetTicksNS();
            // (a fast GPU's round lengthened to about 20 ms, so that a busy processor's delays in submitting and waiting
            // weigh little against it)
            int copies = kCopies;
            if (run(2, true) >= 0)
                if (const double first = run(kCopies, false); first > 0)
                    copies = std::clamp(int(kCopies * 0.020 / first), kCopies, 16 * kCopies);
            for (int r = 0; r < kMaxRounds; ++r) {
                const double s = run(copies, false);
                if (s <= 0) break;
                best = std::min(best, s);
                if (r + 1 >= kMinRounds && (SDL_GetTicksNS() - t_start) / 1e9 >= kMinSeconds) break;
            }
            if (best < 1e8) gbps = float(double(copies) * 2.0 * kBytes / best / 1e9);
        }
        SDL_ReleaseGPUTransferBuffer(dev, up);
    }
    for (SDL_GPUTexture* t : tex)
        if (t) SDL_ReleaseGPUTexture(dev, t);
    return gbps;
}

settings::DeviceFacts App::device_facts(bool measure) {
    settings::DeviceFacts d;
    d.mobile = gt3r::platform::is_mobile();
    d.gpu = gpu_name(gpu_.get());
    d.cinema = gpu_ && gpu_->cinema_supported();
    d.ray_tracing = gpu_ && gt3r::render::rt_hw::available();
    if (gpu_ && !gpu_->msaa_levels().empty()) d.max_msaa = gpu_->msaa_levels().back();
    d.cpu_cores = SDL_GetNumLogicalCPUCores();
    d.ram_mb = SDL_GetSystemRAM(); // (Android: the kernel's MemTotal, as ActivityManager's totalMem)
    d.texture_compression = gpu_ && gpu_->texture_compression_supported();
    // (GT4R_AUTO_QUALITY_GPU=<name>: a GPU's name to choose for, for checks; "phone:<name>" a phone's; GT4R_AUTO_QUALITY_RAM=<MB>)
    if (const char* name = SDL_getenv("GT4R_AUTO_QUALITY_GPU"); name && *name) {
        d.gpu = name;
        if (d.gpu.rfind("phone:", 0) == 0) d.gpu.erase(0, 6), d.mobile = true;
    }
    if (const char* ram = SDL_getenv("GT4R_AUTO_QUALITY_RAM"); ram && std::atoi(ram) > 0) d.ram_mb = std::atoi(ram);
    if (measure) {
        const Uint64 t0 = SDL_GetTicksNS();
        d.gbps = measure_gpu_bandwidth();
        LOG_INFO("Picture quality: the GPU's bandwidth %s GB/s, measured in %.0f ms", one_decimal(d.gbps).c_str(), double(SDL_GetTicksNS() - t0) / 1e6);
    }
    return d;
}

settings::QualityTier App::automatic_tier() {
    if (const auto t = config_.get("picture_auto", "tier"))
        if (const auto tier = settings::parse_tier(*t)) return *tier;
    return settings::choose_tier(device_facts(false)).tier;
}

void App::auto_quality_start() {
    if (!gpu_ || !settings::automatic_due(config_)) return;
    // (scripted runs keep the config they are given: GT4R_AUTO_QUALITY=1 has them choose too)
    const char* asked = SDL_getenv("GT4R_AUTO_QUALITY");
    if (scripted_ && !(asked && *asked == '1')) return;
    const settings::DeviceFacts d = device_facts(true);
    const settings::TierChoice c = settings::choose_tier(d);
    const std::vector<std::string> kept = settings::apply_preset(config_, settings::preset_words(c.tier, d), false);
    config_.set("picture_auto", "tier", settings::tier_word(c.tier));
    config_.set("picture_auto", "gbps", one_decimal(d.gbps));
    config_.set("picture_auto", "gpu", d.gpu);
    config_.set("video", "picture_quality", "auto");
    std::string left;
    for (const std::string& k : kept) left += (left.empty() ? "" : ", ") + k;
    LOG_INFO("Picture quality: %s for %s, %d MB, %d cores (%s)%s%s", settings::tier_name(c.tier), d.gpu.c_str(), d.ram_mb, d.cpu_cores, c.why.c_str(),
             left.empty() ? "" : "; the player's own kept: ", left.c_str());
    save_config();
    // (before the pipelines are made: the MSAA level and the anisotropy straight into the device)
    const bool fullscreen = video_.fullscreen;
    video_ = settings::Video::load(config_);
    video_.fullscreen = fullscreen;
    gpu_->set_msaa(video_.msaa);
    gpu_->set_anisotropy(video_.anisotropy);
    if (video_.texture_compression) gpu_->set_texture_compression(true);
    if (settings::lite_profile(config_)) gpu_->release_gbuffer_shaders(); // (Lite: as the next starts make it)
}

void App::choose_picture_quality(std::optional<settings::QualityTier> tier) {
    settings::DeviceFacts d = device_facts(!tier);
    settings::QualityTier t = tier.value_or(settings::QualityTier::Medium);
    if (!tier) {
        const settings::TierChoice c = settings::choose_tier(d);
        t = c.tier;
        config_.set("picture_auto", "tier", settings::tier_word(t));
        config_.set("picture_auto", "gbps", one_decimal(d.gbps));
        config_.set("picture_auto", "gpu", d.gpu);
        LOG_INFO("Picture quality: Automatic, %s for %s (%s)", settings::tier_name(t), d.gpu.c_str(), c.why.c_str());
    }
    settings::apply_preset(config_, settings::preset_words(t, d), true);
    config_.set("video", "picture_quality", tier ? settings::tier_word(t) : "auto");
    settings::Video n = settings::Video::load(config_);
    n.fullscreen = video_.fullscreen;
    set_video(n); // (the MSAA, the anisotropy, the 3D resolution and the frame limit applied; saves the config)
    prepare_rendering_passes();
    graphics_changed(); // (the lighting too, which Video does not hold)
    log_display();
}

} // namespace gt4r
