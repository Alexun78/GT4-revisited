// The thermal governor in the app ([video] thermal; the engine's render/thermal_governor.h, docs/dev/MODERN_RENDERING.md
// "Thermal governor"): the system's thermal state read every 2 s, the step applied (the frame limit, the display's
// refresh, the dynamic resolution's top), a log line at each change and every 30 s, a race's statistics at its end.

#include "gt4r/app/app.h"

#include "base/file.h"
#include "base/log.h"
#include "platform/render_scale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>

namespace gt4r {

namespace {

constexpr double kPollS = 2;    // the thermal reading's period (Android gives no new headroom within a second)
constexpr int kForecastS = 10;  // the headroom forecast's horizon
constexpr double kTraceS = 30;  // a line of the state in the log

double now_s() { return double(SDL_GetTicksNS()) / 1e9; }

// The step the temperature reached (ThermalGovernor::heat_step: not the rates a setting was too slow for, which the next
// run may not share), kept from one run to the next (each race of a scripted series is a run of its own; a player may close
// the game and open it again warm): <user data>/thermal_state.txt, "<fps> <resolution limit> <seconds since 1970>". Taken
// back when under 15 minutes old: the device has not had time to cool, and the cool rule steps up if it has.
constexpr double kStateMaxAgeS = 15 * 60;

std::string state_path() { return gt4r::user_data_dir() + "thermal_state.txt"; }

void save_state(const gt3r::render::ThermalStep& s) {
    char b[96];
    const int n = std::snprintf(b, sizeof b, "%.3f %.3f %lld\n", double(s.fps), double(s.scale), (long long)std::time(nullptr));
    if (n > 0) gt3r::write_host_file(state_path(), gt3r::ByteSpan(reinterpret_cast<const gt3r::u8*>(b), size_t(n)));
}

std::optional<gt3r::render::ThermalStep> load_state(double& age_s) {
    const std::optional<gt3r::Bytes> f = gt3r::read_host_file(state_path());
    if (!f) return std::nullopt;
    const std::string text(reinterpret_cast<const char*>(f->data()), f->size());
    double fps = 0, scale = 0;
    long long at = 0;
    if (std::sscanf(text.c_str(), "%lf %lf %lld", &fps, &scale, &at) != 3 || !(fps > 0)) return std::nullopt;
    age_s = double((long long)std::time(nullptr) - at);
    if (age_s < 0 || age_s > kStateMaxAgeS) return std::nullopt;
    return gt3r::render::ThermalStep{float(fps), 0, float(scale)};
}

std::string steps_text(const std::vector<gt3r::render::ThermalStep>& ladder) {
    std::string out;
    for (const gt3r::render::ThermalStep& s : ladder) out += (out.empty() ? "" : " | ") + gt3r::render::describe(s);
    return out;
}

const char* game_mode_word(int m) {
    switch (m) {
    case 0: return "unsupported";
    case 1: return "standard";
    case 2: return "performance";
    case 3: return "battery";
    case 4: return "custom";
    default: return "unknown";
    }
}

} // namespace

void App::thermal_start() {
    thermal_on_ = false;
    thermal_settings_ = settings::ThermalSettings::load(config_, gt3r::platform::is_mobile());
    bool on = thermal_settings_.on && gpu_ && !run_.windowless;
#if GT3R_XR
    on = on && !xr_; // (a headset paces the frames itself)
#endif
    // (A scripted run keeps its pace and size for its pictures; GT4R_THERMAL=1 lets one use the governor, to measure it.)
    if (scripted_ && !SDL_getenv("GT4R_THERMAL")) on = false;
    if (!on) {
        LOG_INFO("Thermal governor: off");
        return;
    }
    thermal_on_ = true;
    thermal_monitor_.open();
    thermal_game_mode_ = gt3r::platform::game_mode();
    gt3r::render::ThermalGovernor::Tuning t;
    // The headroom at which the system says moderate (Android 15+): warm a little before it, where it comes early.
    if (const float moderate = thermal_monitor_.threshold(2); moderate > 0.3f && moderate < t.warm + 0.03f) {
        t.warm = moderate - 0.03f;
        t.cool = std::min(t.cool, t.warm - 0.15f);
    }
    if (thermal_settings_.warm) t.warm = *thermal_settings_.warm;
    if (thermal_settings_.hot) t.hot = *thermal_settings_.hot;
    if (thermal_settings_.cool) t.cool = *thermal_settings_.cool;
    const std::vector<float> rates = thermal_settings_.display ? gt3r::platform::display_refresh_rates() : std::vector<float>{};
    const bool battery = thermal_game_mode_ == 3; // (the player's choice in the system's game settings: 60 at the most)
    const std::vector<float> scales = gt3r::render::thermal_scales(thermal_top_scale(), gt3r::render::DynamicScale::kMin, gpu_ != nullptr && video_.dynamic_resolution);
    std::vector<gt3r::render::ThermalStep> ladder = gt3r::render::thermal_ladder(rates, float(refresh_rate()), video_.limit_60fps || battery, scales);
    double age = 0;
    const std::optional<gt3r::render::ThermalStep> kept = load_state(age);
    const size_t start = kept ? gt3r::render::ThermalGovernor::nearest(ladder, *kept) : 0;
    thermal_.reset(std::move(ladder), start, t);
    if (kept) LOG_INFO("Thermal governor: starts at %s, the step reached %.0f s ago", gt3r::render::describe(thermal_.current()).c_str(), age);
    std::string rate_list;
    for (float r : rates) rate_list += (rate_list.empty() ? "" : ", ") + std::to_string(int(std::lround(r)));
    LOG_INFO("Thermal governor: on; warm at %.2f, hot at %.2f, cool under %.2f (headroom %d s ahead); display rates %s%s; game mode %s; steps: %s",
             double(t.warm), double(t.hot), double(t.cool), kForecastS, rate_list.empty() ? "not asked" : rate_list.c_str(),
             thermal_settings_.display ? "" : " (thermal_display off)", game_mode_word(thermal_game_mode_), steps_text(thermal_.ladder()).c_str());
    const double now = now_s();
    thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
    thermal_poll_s_ = now + kPollS, thermal_trace_s_ = now + kTraceS;
    thermal_hz_asked_ = -1;
    thermal_apply();
}

// The 3D resolution the steps start from: the dynamic resolution's top, else the setting's (render_scale, or automatic).
float App::thermal_top_scale() const {
    if (!gpu_) return 0;
    if (dynamic_on_) return dynamic_.max_scale();
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    return video_.render_scale ? *video_.render_scale : gt3r::platform::auto_render_scale(pw, ph, gt3r::platform::is_mobile());
}

void App::thermal_relabel() {
    if (!thermal_on_) return;
    const std::vector<float> rates = thermal_settings_.display ? gt3r::platform::display_refresh_rates() : std::vector<float>{};
    const std::vector<float> scales = gt3r::render::thermal_scales(thermal_top_scale(), gt3r::render::DynamicScale::kMin, gpu_ != nullptr && video_.dynamic_resolution);
    std::vector<gt3r::render::ThermalStep> ladder =
        gt3r::render::thermal_ladder(rates, float(refresh_rate()), video_.limit_60fps || thermal_game_mode_ == 3, scales);
    if (ladder == thermal_.ladder()) {
        thermal_apply(); // (the dynamic resolution started over: its limit again)
        return;
    }
    thermal_.relabel(std::move(ladder));
    LOG_INFO("Thermal governor: steps %s; now %s", steps_text(thermal_.ladder()).c_str(), gt3r::render::describe(thermal_.current()).c_str());
    thermal_apply();
}

void App::thermal_apply() {
    if (!thermal_on_) return;
    const gt3r::render::ThermalStep& s = thermal_.current();
    // The display's refresh (Android: the window's display mode): its fastest for the first step, the step's own after.
    if (thermal_settings_.display && s.display_hz != thermal_hz_asked_) {
        thermal_hz_asked_ = s.display_hz;
        gt3r::platform::prefer_display_refresh(s.display_hz);
    }
    thermal_vote_surface();
    // The frame limit (without apply_frame_limit's start over of the car detail: the same display).
    if (!unpaced_) {
        const double rate = frame_rate_limit();
        if (rate != frame_limit_) {
            frame_limit_ = rate;
            if (rate > 0) SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, std::to_string(rate).c_str());
            else SDL_ResetHint(SDL_HINT_MAIN_CALLBACK_RATE);
        }
    }
    // The dynamic resolution's top; without dynamic resolution, the 3D resolution itself (the setting's at the first steps),
    // its targets sized once for the setting's.
    if (dynamic_on_ && gpu_) {
        dynamic_.set_limit(s.scale);
        // Its target: a steady rate's own frame time (25 ms at 40 fps on 120 Hz), not 60's, so that the pixels come back
        // there; 60 fps on the step's refresh at and above the floor, as before.
        dynamic_.set_target(s.fps < 59.5f ? s.fps : 0.0f, s.display_hz > 0 ? s.display_hz : float(refresh_rate()));
        if (dynamic_.scale() != gpu_->render_scale()) {
            LOG_INFO("Dynamic resolution: %d %% (thermal)", int(std::lround(dynamic_.scale() * 100)));
            gpu_->set_render_scale(dynamic_.scale());
        }
    } else if (gpu_) {
        const float top = thermal_top_scale();
        const float to = s.scale > 0 ? std::min(s.scale, top) : top;
        gpu_->set_render_ceiling(top);
        if (to != gpu_->render_scale()) {
            LOG_INFO("3D resolution: %d %% (thermal)", int(std::lround(to * 100)));
            gpu_->set_render_scale(to);
        }
    }
}

// The step's rate voted on the window's surface too (SurfaceFlinger's choice of refresh; a OnePlus 10T on Android 15 kept
// 120 Hz with the window's preferred display mode at 60), again whenever the surface is a new one (after a pause).
void App::thermal_vote_surface() {
    if (!thermal_on_ || !thermal_settings_.display || !window_) return;
    void* surface = SDL_GetPointerProperty(SDL_GetWindowProperties(window_), "SDL.window.android.window", nullptr);
    const float hz = thermal_.current().display_hz;
    const float vote = thermal_.step() == 0 ? 0.0f : hz; // (the fastest: no vote, as before)
    if (!surface || (surface == thermal_surface_ && vote == thermal_surface_hz_)) return;
    const bool ok = gt3r::platform::vote_surface_frame_rate(surface, vote);
    if (surface != thermal_surface_ || ok != thermal_surface_ok_) LOG_INFO("Thermal: the surface's frame rate vote %.0f: %s", double(vote), ok ? "taken" : "refused or not offered");
    thermal_surface_ = surface, thermal_surface_hz_ = vote, thermal_surface_ok_ = ok;
}

// A graphics setting changed: the rates the frame rate ruled out were the old settings', and the next seconds' frames
// (targets made again, pipelines built for another sample count) are not the new settings' pace: neither the governor nor
// the dynamic resolution judges them (a OnePlus 10T in High at 60 fps fell to 40 and stayed when MSAA was turned off).
void App::graphics_changed() {
    if (dynamic_on_) dynamic_.settle();
    thermal_forget_slowness();
}

// The graphics settings changed (App::graphics_changed): the rates the frame rate ruled out were another setting's.
void App::thermal_forget_slowness() {
    if (!thermal_on_) return;
    const size_t was = thermal_.step();
    thermal_.forget_slowness(now_s());
    gt3r::render::ThermalGovernor::Change c;
    thermal_.take_change(c);
    if (thermal_.step() != was) LOG_INFO("Thermal: the graphics settings changed: %s (the temperature's step)", gt3r::render::describe(thermal_.current()).c_str());
    thermal_apply();
    save_state(thermal_.ladder()[thermal_.heat_step()]);
}

void App::thermal_end_race(double now) {
    LOG_INFO("Thermal: the race's statistics: %s", thermal_.stats(now).c_str());
    thermal_race_ = false;
}

void App::thermal_frame(double wall_ms, bool judged, double busy_ms) {
    if (!thermal_on_) return;
    const double now = now_s();
    // A race's frames (its view on screen, not Drive's lists): judged for the frame rate, and counted in its statistics.
    const bool race = !unpaced_ && !screens_.empty() && (screens_.back()->touch_top_row() || screens_.back()->view_fills_narrow());
    if (race && !thermal_race_) {
        thermal_.begin_stats(now);
        thermal_race_ = true;
        LOG_INFO("Thermal: a race starts at %s (headroom %.2f, status %d)", gt3r::render::describe(thermal_.current()).c_str(),
                 double(thermal_.headroom()), thermal_.status());
    } else if (!race && thermal_race_) {
        thermal_end_race(now);
    }
    // (GT4's pipelines or the lighting passes' being built: frames that wait for them are not judged, nor 3 s after)
    // (the lighting passes' wait at most a minute: one that never comes does not stop the governor for good)
    if (gt4_pipelines_.busy() || (gpu_ && cinema_wanted_ && !gpu_->cinema_ready() && now - cinema_asked_s_ < 60)) {
        thermal_.hold(now, thermal_.tuning().grace_s);
        if (dynamic_on_) dynamic_.settle();
    }
    thermal_.frame(now, wall_ms, race && judged, busy_ms);
    if (now >= thermal_poll_s_) {
        thermal_poll_s_ = now + kPollS;
        thermal_.thermal(now, thermal_monitor_.headroom(kForecastS), thermal_monitor_.status());
        thermal_vote_surface(); // (a new surface after a pause has no vote)
    }
    gt3r::render::ThermalGovernor::Change c;
    if (thermal_.take_change(c)) {
        char fps[48] = "";
        if (c.fps > 0) std::snprintf(fps, sizeof fps, ", %.1f fps over the last seconds", c.fps);
        LOG_INFO("Thermal: %s -> %s (%s%s; headroom %.2f, status %d %s, %.1f fps shown, 3D at %d%%)", gt3r::render::describe(thermal_.ladder()[c.from]).c_str(),
                 gt3r::render::describe(thermal_.ladder()[c.to]).c_str(), c.why.c_str(), fps, double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), fps_shown_, gpu_ ? int(std::lround(gpu_->render_scale() * 100)) : 0);
        thermal_apply();
        save_state(thermal_.ladder()[thermal_.heat_step()]); // (the temperature's step alone: not a setting's slowness)
    }
    if (now >= thermal_trace_s_) {
        thermal_trace_s_ = now + kTraceS;
        const float hz = gt3r::platform::display_refresh_now();
        LOG_INFO("Thermal: headroom %.2f, status %d (%s), %s; %s, %.1f fps shown, 3D at %d%%, display at %.0f Hz", double(thermal_.headroom()), thermal_.status(),
                 gt3r::platform::thermal_status_word(thermal_.status()), gt3r::render::heat_word(thermal_.heat()),
                 gt3r::render::describe(thermal_.current()).c_str(), fps_shown_, gpu_ ? int(std::lround(gpu_->render_scale() * 100)) : 0,
                 double(hz > 0 ? hz : float(refresh_rate())));
    }
}

} // namespace gt4r
