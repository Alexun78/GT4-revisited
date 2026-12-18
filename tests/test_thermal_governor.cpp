// The thermal governor (the engine's render/thermal_governor.h): its ladder of steps, and its moves on simulated thermal
// readings and frame times; the dynamic resolution's limit (render/dynamic_scale.h); [video] thermal (settings/video.h).

#include "test_framework.h"

#include "base/config.h"
#include "gt4r/settings/video.h"
#include "render/dynamic_scale.h"
#include "render/thermal_governor.h"

#include <algorithm>
#include <cmath>
#include <string>

using gt3r::render::DynamicScale;
using gt3r::render::ThermalGovernor;
using gt3r::render::ThermalStep;
using gt3r::render::thermal_ladder;
using gt3r::render::thermal_scales;

namespace {

bool close_to(float a, float b) { return std::abs(a - b) < 0.01f; }

// The ladder of a OnePlus 10T (60, 90 and 120 Hz) with dynamic resolution at 100%.
std::vector<ThermalStep> phone_ladder() { return thermal_ladder({60, 90, 120}, 120, false, thermal_scales(1.0f, DynamicScale::kMin, true)); }

// A race's frames for `seconds` from `t`, from a game that could draw `capable` a second, held to the step's rate; the
// thermal reading every 2 s. Returns the time after.
double run(ThermalGovernor& g, double t, double seconds, double capable, float headroom, int status) {
    const double end = t + seconds;
    double next_poll = t;
    while (t < end) {
        const double fps = std::min(capable, double(g.current().fps));
        t += 1.0 / fps;
        g.frame(t, 1000.0 / fps, true);
        if (t >= next_poll) g.thermal(t, headroom, status), next_poll = t + 2;
    }
    return t;
}

const float kNone = std::nanf("");

} // namespace

TEST(thermal_ladder_steps) {
    const std::vector<ThermalStep> l = phone_ladder();
    CHECK(l.size() == 9);
    CHECK(close_to(l[0].fps, 120) && close_to(l[0].display_hz, 120) && l[0].scale == 0);
    CHECK(close_to(l[1].fps, 90) && close_to(l[1].display_hz, 90) && l[1].scale == 0);
    CHECK(close_to(l[2].fps, 60) && close_to(l[2].display_hz, 120) && l[2].scale == 0); // (every second 120 Hz refresh: a late frame waits 8 ms more, not 17)
    CHECK(close_to(l[3].scale, 0.85f) && close_to(l[4].scale, 0.72f) && close_to(l[5].scale, 0.60f));
    CHECK(close_to(l[5].fps, 60) && close_to(l[5].display_hz, 120));
    // Under the floor, the steady rates: every second 90 Hz refresh, every third and fourth 120 Hz one, the resolution's
    // full limit.
    CHECK(close_to(l[6].fps, 45) && close_to(l[6].display_hz, 90) && l[6].scale == 0);
    CHECK(close_to(l[7].fps, 40) && close_to(l[7].display_hz, 120) && l[7].scale == 0);
    CHECK(close_to(l[8].fps, 30) && close_to(l[8].display_hz, 120) && l[8].scale == 0);
    // Without the display's modes: every refresh and every second one.
    const std::vector<ThermalStep> one = thermal_ladder({}, 120, false, {});
    CHECK(one.size() == 4 && close_to(one[0].fps, 120) && close_to(one[1].fps, 60) && close_to(one[1].display_hz, 120) && close_to(one[2].fps, 40));
    // limit_60fps: nothing above 60 on a 120 Hz display, 72 on a 144 Hz one.
    const std::vector<ThermalStep> limited = thermal_ladder({60, 90, 120}, 120, true, {});
    CHECK(limited.size() == 4 && close_to(limited[0].fps, 60) && close_to(limited[0].display_hz, 120) && close_to(limited[1].fps, 45));
    const std::vector<ThermalStep> pc = thermal_ladder({}, 144, false, {});
    CHECK(pc.size() == 4 && close_to(pc[0].fps, 144) && close_to(pc[1].fps, 72) && close_to(pc[2].fps, 48) && close_to(pc[3].fps, 36));
    const std::vector<ThermalStep> pc60 = thermal_ladder({}, 144, true, {});
    CHECK(pc60.size() == 3 && close_to(pc60[0].fps, 72));
    // A 60 Hz tablet: one rate, the resolution's limits under it.
    const std::vector<ThermalStep> tablet = thermal_ladder({60}, 60, false, thermal_scales(0.8f, DynamicScale::kMin, true));
    CHECK(tablet.size() == 5 && close_to(tablet[0].fps, 60) && tablet[0].scale == 0 && close_to(tablet[1].scale, 0.68f) && close_to(tablet[3].scale, 0.5f));
    CHECK(close_to(tablet[4].fps, 30) && close_to(tablet[4].display_hz, 60));
    CHECK(gt3r::render::describe(l[4]) == "60 fps on 120 Hz, resolution up to 72%");
}

TEST(thermal_scales_steps) {
    const std::vector<float> s = thermal_scales(1.0f, 0.5f, true);
    CHECK(s.size() == 4 && s[0] == 0 && close_to(s[1], 0.85f) && close_to(s[2], 0.72f) && close_to(s[3], 0.6f));
    const std::vector<float> low = thermal_scales(0.6f, 0.5f, true); // (51%; the rest under 50%)
    CHECK(low.size() == 2 && close_to(low[1], 0.51f));
    CHECK(thermal_scales(1.0f, 0.5f, false).empty());
}

TEST(thermal_governor_slow_rate_gives_way) {
    // 74 fps under the 120 limit (the 10T cold): 60, the highest rate kept, within a few seconds.
    ThermalGovernor g;
    g.reset(phone_ladder());
    double t = run(g, 0, 5, 74, 0.3f, 0);
    CHECK(g.step() == 2);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.from == 0 && c.to == 2 && c.why == "slow" && c.fps > 70 && c.fps < 78);
    CHECK(!g.take_change(c));
    // Cool for minutes: no step up into the rates it did not keep while they are blocked (2 minutes).
    t = run(g, t, 100, 74, 0.3f, 0);
    CHECK(g.step() == 2);
    // After the block a try (90); 74 fps again: back, and blocked twice as long.
    t = run(g, t, 40, 74, 0.3f, 0);
    CHECK(g.step() == 2);
    CHECK(g.take_change(c) && c.from == 1 && c.to == 2 && c.why == "slow");
    t = run(g, t, 200, 74, 0.3f, 0);
    CHECK(g.step() == 2 && !g.take_change(c)); // (blocked 240 s)
    // 88 fps under 90 (over 92% of it): kept.
    ThermalGovernor h;
    h.reset(phone_ladder(), 1);
    run(h, 0, 10, 88, 0.3f, 0);
    CHECK(h.step() == 1);
}

TEST(thermal_governor_loads_not_judged) {
    ThermalGovernor g;
    g.reset(phone_ladder());
    // Slow frames that are not a race's (menus, loads): the rate stays.
    double t = 0;
    for (int i = 0; i < 300; ++i) t += 0.02, g.frame(t, 20, false);
    CHECK(g.step() == 0);
    // A race's frames broken by loads (over 250 ms) never fill a window.
    for (int k = 0; k < 10; ++k) {
        for (int i = 0; i < 100; ++i) t += 0.02, g.frame(t, 20, true);
        t += 0.5, g.frame(t, 500, true);
    }
    CHECK(g.step() == 0);
}

TEST(thermal_governor_warm_steps_down_with_holds) {
    ThermalGovernor g;
    g.reset(phone_ladder(), 2); // 60 fps, full resolution
    g.thermal(0, 0.84f, 1);
    CHECK(g.step() == 3 && g.heat() == ThermalGovernor::Heat::Warm);
    // Still warm 10 s later: the step is given time to work.
    g.thermal(10, 0.85f, 1);
    CHECK(g.step() == 3);
    // 20 s after the step, the forecast not falling: one more.
    g.thermal(21, 0.85f, 1);
    CHECK(g.step() == 4);
    // Falling since that step: held, even past 20 s.
    g.thermal(45, 0.81f, 1);
    CHECK(g.step() == 4);
    // Mild (between cool and warm): held.
    g.thermal(80, 0.70f, 1);
    CHECK(g.step() == 4 && g.heat() == ThermalGovernor::Heat::Mild);
    // The thermal status alone (no forecast): moderate is warm.
    ThermalGovernor s;
    s.reset(phone_ladder(), 2);
    s.thermal(0, kNone, 2);
    CHECK(s.step() == 3);
}

TEST(thermal_governor_hot_steps_down_two) {
    ThermalGovernor g;
    g.reset(phone_ladder(), 0);
    g.thermal(0, 0.5f, 3); // severe
    CHECK(g.step() == 2 && g.heat() == ThermalGovernor::Heat::Hot);
    g.thermal(2, 0.97f, 1); // (within 4 s of the last)
    CHECK(g.step() == 2);
    g.thermal(4, 0.97f, 1);
    CHECK(g.step() == 4);
    g.thermal(8, 0.97f, 3);
    CHECK(g.step() == 6); // (45 fps: the steady rates under the floor)
    g.thermal(12, 0.99f, 4);
    CHECK(g.step() == 8);
    g.thermal(16, 0.99f, 4); // (the bottom: stays)
    CHECK(g.step() == 8);
}

TEST(thermal_governor_cool_steps_up_with_hysteresis) {
    ThermalGovernor g;
    g.reset(phone_ladder(), 4);
    // Cool for a minute: one step up; not two.
    for (double t = 0; t <= 58; t += 2) g.thermal(t, 0.5f, 0);
    CHECK(g.step() == 4);
    g.thermal(60, 0.5f, 0);
    CHECK(g.step() == 3);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "cool" && c.from == 4 && c.to == 3);
    // Warm within 90 s of the step up: down again, and the next step up waits twice as long.
    g.thermal(100, 0.82f, 1);
    CHECK(g.step() == 4);
    for (double t = 102; t <= 220; t += 2) g.thermal(t, 0.5f, 0);
    CHECK(g.step() == 4); // (120 s from 102 and from the step down)
    g.thermal(222, 0.5f, 0);
    g.thermal(224, 0.5f, 0);
    CHECK(g.step() == 3);
    // Neither cool nor warm (0.65 to 0.80): no step up.
    ThermalGovernor m;
    m.reset(phone_ladder(), 4);
    for (double t = 0; t <= 300; t += 2) m.thermal(t, 0.70f, 0);
    CHECK(m.step() == 4);
    // Cool by the forecast but light throttling already: still cool; moderate: warm.
    ThermalGovernor l;
    l.reset(phone_ladder(), 4);
    for (double t = 0; t <= 62; t += 2) l.thermal(t, 0.5f, 1);
    CHECK(l.step() == 3);
}

TEST(thermal_governor_without_readings_tries_up) {
    // A computer (no thermal readings): the frame rate alone moves it, with a try up now and then.
    ThermalGovernor g;
    g.reset(thermal_ladder({}, 144, false, {}), 1);
    double t = run(g, 0, 62, 100, kNone, -1); // (72 at the 72 step)
    CHECK(g.heat() == ThermalGovernor::Heat::Unknown);
    CHECK(g.step() == 0);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "try");
    run(g, t, 4, 100, kNone, -1); // (100 fps under 144: back to 72)
    CHECK(g.step() == 1);
}

TEST(thermal_governor_relabel_keeps_the_step) {
    ThermalGovernor g;
    g.reset(phone_ladder(), 4); // 60 fps at 72%
    // limit_60fps turned on: the same step on the shorter ladder.
    g.relabel(thermal_ladder({60, 90, 120}, 120, true, thermal_scales(1.0f, DynamicScale::kMin, true)));
    CHECK(g.ladder().size() == 7 && g.step() == 2 && close_to(g.current().scale, 0.72f));
    // The dynamic resolution turned off: the 60 fps step.
    g.relabel(thermal_ladder({60, 90, 120}, 120, false, {}));
    CHECK(g.ladder().size() == 6 && g.step() == 2);
}

TEST(thermal_governor_statistics) {
    ThermalGovernor g;
    g.reset(phone_ladder());
    g.begin_stats(0);
    double t = run(g, 0, 10, 74, 0.6f, 0);
    t = run(g, t, 20, 60, 0.9f, 2);
    const std::string s = g.stats(t);
    CHECK(g.stats_frames() > 1500);
    CHECK(s.find("fps on average") != std::string::npos);
    CHECK(s.find("120 fps on 120 Hz: ") != std::string::npos);
    CHECK(s.find("60 fps on 120 Hz: ") != std::string::npos);
    CHECK(s.find("headroom 0.60 to 0.90") != std::string::npos);
    CHECK(s.find("status up to 2") != std::string::npos);
}

TEST(dynamic_scale_thermal_limit) {
    DynamicScale d;
    d.reset(1.0f, 60);
    CHECK(close_to(d.scale(), 1.0f));
    d.set_limit(0.7f);
    CHECK(close_to(d.scale(), 0.7f));
    // Fast frames for a while: never above the limit.
    for (int i = 0; i < 60 * 30; ++i) d.frame(10, 5);
    CHECK(d.scale() <= 0.7f + 1e-4f);
    // The limit lifted: back up by steps.
    d.set_limit(0);
    for (int i = 0; i < 60 * 60; ++i) d.frame(10, 5);
    CHECK(close_to(d.scale(), 1.0f));
    // A limit under the least: the least.
    d.set_limit(0.2f);
    CHECK(close_to(d.scale(), DynamicScale::kMin));
    // reset() lifts it.
    d.reset(1.0f, 60);
    CHECK(d.limit() == 0 && close_to(d.scale(), 1.0f));
}

TEST(thermal_settings_words) {
    using gt4r::settings::ThermalSettings;
    CHECK(ThermalSettings::load(gt3r::IniDocument::parse(""), true).on);
    CHECK(!ThermalSettings::load(gt3r::IniDocument::parse(""), false).on);
    CHECK(!ThermalSettings::load(gt3r::IniDocument::parse("[video]\nthermal = off\n"), true).on);
    CHECK(ThermalSettings::load(gt3r::IniDocument::parse("[video]\nthermal = On\n"), false).on);
    CHECK(ThermalSettings::load(gt3r::IniDocument::parse("[video]\nthermal = auto\n"), true).on);
    const ThermalSettings t = ThermalSettings::load(gt3r::IniDocument::parse("[video]\nthermal_display = off\nthermal_warm = 0.75\nthermal_cool = x\n"), true);
    CHECK(!t.display && t.warm && close_to(*t.warm, 0.75f) && !t.cool && !t.hot);
}

TEST(thermal_governor_lowest_rate_not_kept_lowers_the_resolution) {
    // 55 fps under the 60 limit (the 10T warm, the dynamic resolution holding frames 10% over its target): after two
    // windows a resolution step down, that step blocked for 2 minutes; 58 fps (over 95%) is kept.
    ThermalGovernor g;
    g.reset(phone_ladder(), 3); // 60 fps at 85%
    double t = run(g, 0, 4, 55, 0.7f, 1);
    CHECK(g.step() == 3);
    t = run(g, t, 4, 55, 0.7f, 1);
    CHECK(g.step() == 4);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "slow" && c.from == 3 && c.to == 4);
    t = run(g, t, 30, 58, 0.7f, 1);
    CHECK(g.step() == 4);
    // Cool and fast again: back up only after the block.
    t = run(g, t, 70, 60, 0.4f, 0);
    CHECK(g.step() == 4);
    t = run(g, t, 60, 60, 0.4f, 0);
    CHECK(g.step() == 3);
    // The last resolution step not kept either: the highest steady rate kept (45 on 90 Hz), where it stays.
    ThermalGovernor b;
    b.reset(phone_ladder(), 5);
    run(b, 0, 30, 50, 0.7f, 1);
    CHECK(b.step() == 6);
}

// A race's frames as `run` makes them, each with `busy_ms` of work.
double run_busy(ThermalGovernor& g, double t, double seconds, double capable, double busy_ms) {
    const double end = t + seconds;
    double next_poll = t;
    while (t < end) {
        const double fps = std::min(capable, double(g.current().fps));
        t += 1.0 / fps;
        g.frame(t, 1000.0 / fps, true, busy_ms);
        if (t >= next_poll) g.thermal(t, 0.5f, 0), next_poll = t + 2;
    }
    return t;
}

TEST(thermal_governor_steady_rate_under_the_floor) {
    // A weak phone's CPU, 45 fps under 60 on 120 Hz (frames of 2 and 3 refreshes in turn): straight to 45, every second
    // 90 Hz refresh, without the resolution steps (it is not the pixels).
    ThermalGovernor g;
    g.reset(phone_ladder(), 2);
    double t = run_busy(g, 0, 8, 45, 22);
    CHECK(g.step() == 6);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "uneven" && c.from == 2 && c.to == 6);
    // Its frames' work still too long for 60: it stays, also after the floor's 30 s and a minute cool (the temperature does
    // not take it up: only its frames' work does).
    t = run_busy(g, t, 60, 45, 22);
    CHECK(g.step() == 6 && !g.take_change(c));
    // Lighter (a straight, fewer cars): back to 60 at once (the block over).
    t = run_busy(g, t, 7, 70, 9);
    CHECK(g.step() == 2);
    CHECK(g.take_change(c) && c.why == "light" && c.from == 6 && c.to == 2);
    // Too heavy again: down, and the floor blocked twice as long (60 s): light frames within it do not take it up.
    t = run_busy(g, t, 8, 45, 22);
    CHECK(g.step() == 6);
    t = run_busy(g, t, 40, 70, 9);
    CHECK(g.step() == 6);
    t = run_busy(g, t, 30, 70, 9);
    CHECK(g.step() == 2);
    // 41 fps: 40 on 120 Hz; not even that (35 fps): 30.
    ThermalGovernor f;
    f.reset(phone_ladder(), 2);
    run_busy(f, 0, 8, 41, 24);
    CHECK(f.step() == 7);
    ThermalGovernor s;
    s.reset(phone_ladder(), 2);
    run_busy(s, 0, 8, 35, 28);
    CHECK(s.step() == 8);
    // At 30 with light frames: up a steady rate at a time while each is light enough (40, then 45; not 60).
    ThermalGovernor u;
    u.reset(phone_ladder(), 8);
    double tu = run_busy(u, 0, 4, 100, 10);
    CHECK(u.step() == 7);
    tu = run_busy(u, tu, 4, 100, 10);
    CHECK(u.step() == 6);
    run_busy(u, tu, 10, 100, 10);
    CHECK(u.step() == 6);
    // A steady rate not kept for two windows: the next one down.
    ThermalGovernor d;
    d.reset(phone_ladder(), 6);
    run_busy(d, 0, 4, 41, 24);
    CHECK(d.step() == 6);
    run_busy(d, 4, 4, 41, 24);
    CHECK(d.step() == 7);
    // 57 fps under 60 (95% of it): kept, no steady rate; 53 (88%): a resolution step first, as before.
    ThermalGovernor k;
    k.reset(phone_ladder(), 2);
    run_busy(k, 0, 10, 57.5, 15);
    CHECK(k.step() == 2);
    run_busy(k, 10.5, 10, 53, 17);
    CHECK(k.step() == 3);
}

TEST(thermal_governor_resolution_absorbs_first) {
    // A OnePlus 10T in High (Full lighting), 60 fps on 120 Hz with dynamic resolution: a heavy passage, 41.6 fps for a few
    // seconds with the 3D still at 75%. No steady rate under 60 while the dynamic resolution can still go down: the
    // governor's resolution steps first.
    ThermalGovernor g;
    g.reset(phone_ladder(), 2);
    double t = 0, next_poll = 0;
    const auto run_res = [&](double seconds, double fps, float scale) {
        const double end = t + seconds;
        while (t < end) {
            const double f = std::min(fps, double(g.current().fps));
            t += 1.0 / f;
            g.resolution(t, scale, DynamicScale::kMin);
            g.frame(t, 1000.0 / f, true, 20);
            if (t >= next_poll) g.thermal(t, 0.5f, 0), next_poll = t + 2;
        }
    };
    run_res(8, 41.6, 0.75f);
    CHECK(g.current().fps > 59 && g.step() == 3); // (60 fps, the resolution's next limit: "slow", not "uneven")
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "slow");
    run_res(4, 41.6, 0.60f);
    CHECK(g.current().fps > 59);
    // At its least (50%) and still far under 60 (under 85% of it) for a while: then a steady rate, 40 on 120 Hz.
    run_res(4, 41.6, 0.5f);
    CHECK(g.current().fps > 59); // (under resolution_floor_s at the least)
    run_res(8, 41.6, 0.5f);
    CHECK(close_to(g.current().fps, 40) && close_to(g.current().display_hz, 120));
    CHECK(g.take_change(c) && c.why == "uneven");
    // At 40 the dynamic resolution climbs back (its target 25 ms): the frames' work then counts as at its least for
    // the way back up (22 ms at 100%: 13.75 at 50%, over 55% of 45's frame, 12.2 ms: stays; 12 ms at 100%: 7.5, light:
    // up to 45).
    ThermalGovernor u;
    u.reset(phone_ladder(), 7);
    double tu = 0;
    for (; tu < 4; tu += 0.025) u.resolution(tu, 1.0f, DynamicScale::kMin), u.frame(tu, 25, true, 22);
    CHECK(u.step() == 7);
    for (; tu < 8; tu += 0.025) u.resolution(tu, 1.0f, DynamicScale::kMin), u.frame(tu, 25, true, 12);
    CHECK(u.step() < 7);
}

TEST(thermal_governor_settings_change_forgets_slowness) {
    // A OnePlus 10T in Full: 120 fps not kept, then 60 not either, down to a steady 45 on 90 Hz (the frame rate's doing,
    // not the temperature's: headroom 0.5).
    ThermalGovernor g;
    g.reset(phone_ladder(), 0);
    double t = run_busy(g, 0, 20, 45, 22);
    CHECK(close_to(g.current().fps, 45));
    CHECK(g.heat_step() == 0); // (the temperature took no step: a later run starts at the top)
    // The player turns Lite on, where it holds 120: the rates ruled out are free again, back to the top at once.
    g.forget_slowness(t);
    CHECK(g.step() == 0);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "settings" && c.to == 0);
    t = run_busy(g, t, 30, 125, 5);
    CHECK(g.step() == 0);
    // The temperature's own steps stay: warm twice (20 s apart), then a setting's slowness, then a settings change: back
    // to the warm step, not the slow one, and never above it.
    ThermalGovernor w;
    w.reset(phone_ladder(), 0);
    double tw = 0;
    w.thermal(tw, 0.85f, 1);
    tw = 21, w.thermal(tw, 0.85f, 1);
    CHECK(w.step() == 2 && w.heat_step() == 2);
    tw = run_busy(w, tw, 12, 41, 24); // (the thermal readings mild meanwhile: 0.5)
    CHECK(w.current().fps < 59 && w.heat_step() == 2);
    w.forget_slowness(tw);
    CHECK(w.step() == 2);
    // A run started from what was kept (the heat step, not the steady 40): the floor's 60 on 120 Hz.
    CHECK(close_to(w.ladder()[w.heat_step()].fps, 60));
}

TEST(thermal_governor_settings_change_spike_not_judged) {
    // A OnePlus 10T in High, 60 fps held; MSAA turned off: the targets made again, pipelines built for one sample, a few
    // frames of 100 to 200 ms and two seconds at 40, then 60 again. Not slowness: it stays at 60.
    ThermalGovernor g;
    g.reset(phone_ladder(), 2);
    double t = run_busy(g, 0, 10, 60, 8);
    CHECK(g.step() == 2);
    g.forget_slowness(t);
    for (int i = 0; i < 8; ++i) t += 0.15, g.frame(t, 150, true, 150);
    for (int i = 0; i < 80; ++i) t += 0.025, g.frame(t, 25, true, 20);
    t = run_busy(g, t, 20, 60, 8);
    CHECK(g.step() == 2);
    ThermalGovernor::Change c;
    CHECK(!g.take_change(c));
    // Pipelines still being built (hold() every frame meanwhile), 6 s at 40: not judged either.
    for (int i = 0; i < 240; ++i) t += 0.025, g.hold(t, g.tuning().grace_s), g.frame(t, 25, true, 20);
    t = run_busy(g, t, 10, 60, 8);
    CHECK(g.step() == 2 && !g.take_change(c));
    // The same 40 fps for 6 s without a change or a build: slowness, as before (a steady rate).
    run_busy(g, t, 8, 41, 24);
    CHECK(g.step() > 5);
    // The dynamic resolution settles too: slow seconds after settle() leave the scale.
    DynamicScale d;
    d.reset(1.0f, 120);
    d.settle();
    for (int i = 0; i < 40 * 4; ++i) d.frame(25, 15);
    CHECK(close_to(d.scale(), 1.0f));
}

TEST(dynamic_scale_steady_rate_target) {
    // 60 fps on 120 Hz: 16.7 ms. A steady 40 on 120 Hz: 25 ms; 45 on 90 Hz: 22.2.
    DynamicScale d;
    d.reset(1.0f, 120);
    CHECK(std::abs(d.target_ms() - 1000.0 / 60) < 0.01);
    // GPU-bound frames of 22 ms (45 fps) against 60's target: down to its least.
    for (int i = 0; i < 45 * 20; ++i) d.frame(22, 12);
    CHECK(close_to(d.scale(), DynamicScale::kMin));
    // The governor's steady 40 on 120 Hz: the target 25 ms, and the 22 ms frames take the resolution back up at once.
    d.set_target(40, 120);
    CHECK(std::abs(d.target_ms() - 25.0) < 0.01);
    for (int i = 0; i < 40 * 6; ++i) d.frame(22, 12);
    CHECK(d.scale() >= 0.75f - 1e-4f);
    for (int i = 0; i < 40 * 20; ++i) d.frame(22, 12);
    CHECK(close_to(d.scale(), 1.0f));
    d.set_target(45, 90);
    CHECK(std::abs(d.target_ms() - 2000.0 / 90) < 0.01);
    d.set_target(0, 120); // (back to 60)
    CHECK(std::abs(d.target_ms() - 1000.0 / 60) < 0.01);
    // The same target again changes nothing.
    const float before = d.scale();
    d.set_target(0, 120);
    CHECK(d.scale() == before);
}

TEST(thermal_governor_nearest_step) {
    const std::vector<ThermalStep> l = phone_ladder();
    CHECK(ThermalGovernor::nearest(l, {60, 0, 0.72f}) == 4);
    CHECK(ThermalGovernor::nearest(l, {60, 0, 0}) == 2);
    CHECK(ThermalGovernor::nearest(l, {90, 0, 0}) == 1);
    CHECK(ThermalGovernor::nearest(l, {60, 0, 0.5f}) == 5);
}

TEST(thermal_governor_sudden_fall_is_the_vendors_heat) {
    // A OnePlus Pad 4 (144, 120, 90, 60 Hz): 90 fps held for minutes, then 38 (its own throttling, Android's readings
    // calm): the lowest rate with a resolution step at once, and no step up for 3 minutes however cool the readings.
    const std::vector<ThermalStep> l = thermal_ladder({144, 120, 90, 60, 50, 48, 30}, 120, false, thermal_scales(1.0f, DynamicScale::kMin, true));
    CHECK(l.size() == 13 && close_to(l[2].fps, 90) && close_to(l[3].fps, 72) && close_to(l[3].display_hz, 144) && close_to(l[4].fps, 60) && close_to(l[4].display_hz, 120));
    ThermalGovernor g;
    g.reset(l, 2);
    double t = run(g, 0, 100, 95, 0.7f, 0);
    CHECK(g.step() == 2);
    t = run(g, t, 4, 38, 0.7f, 0);
    CHECK(g.step() == 5);
    ThermalGovernor::Change c;
    CHECK(g.take_change(c) && c.why == "sudden" && c.from == 2 && c.to == 5);
    t = run(g, t, 170, 60, 0.3f, 0);
    CHECK(g.step() == 5);
    t = run(g, t, 20, 60, 0.3f, 0);
    CHECK(g.step() == 4);
    // A slow start (no window kept yet) is not sudden.
    ThermalGovernor s;
    s.reset(l, 0);
    run(s, 0, 4, 60, 0.3f, 0);
    CHECK(s.take_change(c) && c.why == "slow" && s.step() == 4);
}

TEST(thermal_governor_warm_alone_stays_at_60) {
    // A strong phone, the resolution fixed (no resolution steps), warm for minutes while drawing 120 with ease: down to 60
    // and no further (seen at 45, then 40, on an Adreno 730); hot does go under.
    ThermalGovernor g;
    g.reset(thermal_ladder({60, 90, 120}, 120, false, thermal_scales(1.0f, DynamicScale::kMin, false)), 0);
    double t = run(g, 0, 600, 200, 0.70f, 2);
    CHECK(g.current().fps > 59.5f && g.current().fps < 60.5f);
    run(g, t, 120, 200, 1.05f, 3);
    CHECK(g.current().fps < 59.5f);
}
