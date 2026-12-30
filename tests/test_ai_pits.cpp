// The pit stops (sim/ai/pit_flow.h, pit_stops.h): the program's pit pass and stop timing against ours at every call in
// the program's own race (gt4r_diff, a car sent in by its pit request), and a stop on our session.

#include "test_framework.h"

#include "diff.h"
#include "gt4r/sim/ai/pit_stops.h"
#include "gt4r/disc/disc.h"
#include "gt4r/formats/course/course_file.h"
#include "gt4r/formats/course/runway_gtrw.h"
#include "gt4r/formats/db/specdb.h"
#include "gt4r/race/race_start.h"
#include "gt4r/sim/ai/run.h"
#include "gt4r/sim/car_spec.h"
#include "gt4r/sim/program.h"
#include "gt4r/sim/session.h"
#include "gt4r/sim/start_grid.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

using namespace gt4r;

TEST(ai_pits_pure) {
    // The service of a computer's car: tires (and fuel when counted); a stop's last steps.
    sim::ai::PitCar c;
    sim::ai::ServiceInputs s;
    s.pits_on = true, s.control = 2;
    CHECK(sim::ai::service_of(c, s) == 0xC0);
    s.fuel_on = true;
    CHECK(sim::ai::service_of(c, s) == 0x1C0);
    c.hold = 61, c.service = 0xC0;
    std::vector<gt3r::s8> axle{1, 1, -1, -1};
    sim::ai::HoldEvents e = sim::ai::pit_hold_step(c, axle);
    CHECK(c.hold == 60 && e.new_tires.size() == 4 && c.service == 0);
    e = sim::ai::pit_hold_step(c, axle);
    CHECK(c.hold == 59 && c.service == 0x200);
    // Refuelling holds the count at 90 until the tank is full.
    c.hold = 90, c.service = 0x100;
    sim::ai::pit_hold_step(c, axle);
    CHECK(c.hold == 90);
    gt3r::ee::F fuel(59.99f); // (2 a second: a step puts 0.033 in)
    sim::ai::pit_refuel(c, fuel, gt3r::ee::F(60.0f), gt3r::ee::F(1.0f / 60.0f), 20);
    CHECK(fuel.host() == 60.0f && c.service == 0 && c.hold == 90);
    // 0x343C20: laps done past half the lap: over (1); before half: the line just crossed (2); a backward crossing still to
    // take back (F +0x4B0): racing (0), the time limit passed or not.
    sim::ai::LapStateInputs ls;
    ls.laps = 3, ls.lap = 3, ls.lap_length = gt3r::ee::F(1000.0f), ls.d = gt3r::ee::F(800.0f);
    CHECK(sim::ai::lap_state(ls) == 1);
    ls.d = gt3r::ee::F(200.0f);
    CHECK(sim::ai::lap_state(ls) == 2);
    ls.back = 1;
    CHECK(sim::ai::lap_state(ls) == 0);
    ls.limit_minutes = 1, ls.clock_ms = 70000;
    CHECK(sim::ai::lap_state(ls) == 0);
    ls.back = 0;
    CHECK(sim::ai::lap_state(ls) == 1);
    // A timed pit message (9: the pit lane passed without service) holds for its time, a step at a time (0x35ACB0), then the
    // pass's message 0 takes it off the display; 0xFF holds.
    sim::ai::PitFlow flow;
    flow.message_time[9] = 120;
    sim::ai::PitCar m;
    flow.message(m, 9);
    sim::ai::PitInputs in; // (off the line, no driver lines: the pass's message 0 alone)
    sim::ai::PitLine line;
    std::vector<sim::ai::PitAction> out;
    const auto none = [] { return u16(0); };
    int shown = 0;
    for (int k = 0; k < 200; ++k) {
        sim::ai::PitFlow::count_down(m);
        flow.step(m, in, line, out, none);
        shown += m.status == 9;
    }
    CHECK(shown == 119 && m.status == 0 && m.status_time == 0);
    m.status_time = 0xFF, m.status = 13;
    sim::ai::PitFlow::count_down(m);
    flow.step(m, in, line, out, none);
    CHECK(m.status == 13 && m.status_time == 0xFF);
}

// The race display gets v1.01's message codes on every disc, whatever the disc's program stores.
TEST(ai_disc_pit_messages_for_the_display) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const sim::ai::PitFlow flow(sim::Program::load(*disc));
    for (int code = 0; code <= 12; ++code) {
        sim::ai::PitCar car;
        flow.message(car, code);
        CHECK(flow.shown(car) == code);
        CHECK(int(car.status) == code + (test::online_test(*disc) && code ? 1 : 0));
        CHECK((car.status_time == 120) == ((code >= 6 && code <= 9) || code == 12));
    }
}

TEST(ai_pits_equal_to_the_program) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    // Car 0 asks for the pits at 20 s (as B-spec's command does): the program's whole stop and ours, call by call.
    setenv("GT4R_AI_PITCHECK", "1", 1);
    setenv("GT4R_AI_PIT", "0,20", 1);
    diff::AiRunOptions opt;
    opt.seconds = 190;
    const diff::AiRunResult r = diff::run_ai(*disc, false, "tsukuba", {"s500_63", "ka_01"}, 3, opt);
    unsetenv("GT4R_AI_PITCHECK");
    unsetenv("GT4R_AI_PIT");
    CHECK(r.ran);
    CHECK(r.pit_calls > 20000);
    CHECK(r.pit_equal == r.pit_calls);
    CHECK(r.pit_stops == 1);
    CHECK(r.hold_calls >= 721 && r.hold_equal == r.hold_calls);
}

TEST(ai_pits_asked_by_the_wear) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    // The race's tire wear on with a limit above a new tire's tread: the wear phase asks the cars in, call by call as ours.
    setenv("GT4R_AI_PITCHECK", "1", 1);
    setenv("GT4R_AI_WEAR", "1.5", 1);
    diff::AiRunOptions opt;
    opt.seconds = 200;
    const diff::AiRunResult r = diff::run_ai(*disc, false, "tsukuba", {"s500_63", "ka_01"}, 3, opt);
    unsetenv("GT4R_AI_PITCHECK");
    unsetenv("GT4R_AI_WEAR");
    CHECK(r.ran);
    CHECK(r.request_calls > 20000 && r.request_equal == r.request_calls);
    CHECK(r.requests >= 2);
    CHECK(r.pit_equal == r.pit_calls && r.pit_stops >= 2);
    CHECK(r.hold_equal == r.hold_calls);
}

TEST(ai_pits_on_our_session) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    // Two cars at Tsukuba, car 0 sent in at 20 s: down the pit lane, the stop line, 12 s standing, back to racing.
    const std::vector<std::string> labels{"s500_63", "ka_01"};
    auto session = sim::Session::open(*disc, "tsukuba", labels);
    std::vector<size_t> computer{0, 1};
    auto field = sim::ai::Field::open(*disc, "tsukuba", *session, computer);
    const sim::Program program = sim::Program::load(*disc);
    sim::ai::PitStops pits(*field, program, 2, sim::ai::session_pit_hooks(*session));
    std::vector<race::CarInput> in(2);
    for (int k = 0; k < sim::Session::kHoldSteps; ++k) field->hold(in), session->hold_once(in);
    bool lane = false, stop_line = false, out = false;
    int held = 0, stood = 0;
    for (int step = 0; step < 60 * 200; ++step) {
        if (step == 20 * 60) pits.request(0);
        field->drive(in);
        pits.before(*field, in);
        session->step_once(in);
        pits.after(*session, *field);
        const int kind = field->kind(0);
        lane = lane || kind == 2, stop_line = stop_line || kind == 3;
        if (pits.car(0).hold > 0) ++held;
        if (pits.car(0).hold > 0 && std::fabs(session->cars()[0].speed) < 0.1f) ++stood;
        if (stop_line && kind == 0 && held > 0) out = true;
    }
    std::printf("  pit lane %d, stop line %d, held %d steps (%d standing), back out %d, stops %d\n", int(lane), int(stop_line), held, stood, int(out), pits.stops(0));
    CHECK(lane && stop_line && out);
    CHECK(pits.stops(0) == 1);
    CHECK(held >= 700 && held <= 730);
    CHECK(stood > 600);
}

TEST(ai_pits_bspec_stop_as_the_reference) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    // The reference's Family Car Cup stop (26-endurance, fc_pitwindow): the B-spec car asked in, the pit menu's choice waited
    // for 300 steps at the hold's 721, then made for it (both tires, fuel), 721 steps more; out on the pit lane.
    const std::vector<std::string> labels{"ka_01", "s500_63"};
    auto session = sim::Session::open(*disc, "tsukuba", labels);
    std::vector<size_t> computer{0, 1};
    auto field = sim::ai::Field::open(*disc, "tsukuba", *session, computer);
    field->set_bspec(0);
    const sim::Program program = sim::Program::load(*disc);
    sim::ai::PitStops pits(*field, program, 2, sim::ai::session_pit_hooks(*session));
    std::vector<race::CarInput> in(2);
    for (int k = 0; k < sim::Session::kHoldSteps; ++k) field->hold(in), session->hold_once(in);
    int held = 0, at_721 = 0;
    u16 served = 0;
    bool asked_menu = false, out = false;
    for (int step = 0; step < 60 * 200; ++step) {
        if (step == 20 * 60) pits.request(0);
        field->drive(in);
        pits.before(*field, in);
        session->step_once(in);
        pits.after(*session, *field);
        const sim::ai::PitCar& c = pits.car(0);
        asked_menu = asked_menu || (c.service & 0x10);
        if (c.hold > 0) ++held;
        if (c.hold == 721) ++at_721;
        served |= c.service;
        if (held > 0 && field->kind(0) == 4) out = true;
    }
    std::printf("  asked %d, held %d steps (%d at 721), service bits %04X, out %d\n", int(asked_menu), held, at_721, served, int(out));
    CHECK(asked_menu);
    CHECK(at_721 >= 300 && at_721 <= 302);
    CHECK(held >= 1020 && held <= 1023);
    CHECK((served & 0xC0) == 0xC0);
    CHECK(out);
}

// The pit notice (event 1) is for every car. START (event 6) follows the driver leaving the pits, including
// a switch from B-spec to A-spec in the pit menu.
TEST(ai_pits_exit_start) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const sim::Program program = sim::Program::load(*disc);
    const std::vector<std::string> labels{"ka_01"};
    const std::vector<size_t> computer{0};
    for (int control : {0, 1, 2}) {
        auto session = sim::Session::open(*disc, "tsukuba", labels);
        auto field = sim::ai::Field::open(*disc, "tsukuba", *session, computer);
        if (control != 2) field->set_bspec(0);
        std::vector<int> events;
        sim::ai::PitHooks hooks = sim::ai::session_pit_hooks(*session);
        hooks.display_event = [&](size_t, int event) { events.push_back(event); };
        sim::ai::PitStops pits(*field, program, 1, hooks);
        std::vector<race::CarInput> in(1);
        bool left = false;
        for (int step = 0; step < 60 * 200 && !left; ++step) {
            if (step == 20 * 60) pits.request(0);
            if (pits.car(0).service & 0x10) {
                field->set_control(0, control);
                pits.choose(0, 0xFE, 0xFE, 0xFE);
            }
            const bool leaving = field->kind(0) == 4;
            pits.before(*field, in);
            field->step(*session, in);
            pits.after(*session, *field);
            left = leaving && field->kind(0) == 0;
        }
        CHECK(left && pits.stops(0) == 1);
        CHECK(field->control(0) == control);
        if (control == 0) CHECK((events == std::vector<int>{1, 6}));
        else CHECK(events == std::vector<int>{1});
    }
}

TEST(ai_pits_online_boxes) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    // Two machines of an online race at Tsukuba: each its own car 0, the other car 1. By their number both own cars would
    // take one box; by their places on the race's grid each machine gives each car the same box, and the two differ.
    const std::vector<std::string> labels{"s500_63", "ka_01"};
    auto session = sim::Session::open(*disc, "tsukuba", labels);
    std::vector<size_t> computer{0, 1};
    auto field = sim::ai::Field::open(*disc, "tsukuba", *session, computer);
    const sim::Program program = sim::Program::load(*disc);
    sim::ai::PitStops by_number(*field, program, 2);
    sim::ai::PitRace first, second;
    first.box_places = {0, 1}, second.box_places = {1, 0}; // (the pole's machine, the second's)
    sim::ai::PitStops pole(*field, program, 2, {}, first), behind(*field, program, 2, {}, second);
    std::printf("  boxes by number %d / %d; the pole's machine %d / %d, the second's %d / %d\n", int(by_number.car(0).box), int(by_number.car(1).box),
                int(pole.car(0).box), int(pole.car(1).box), int(behind.car(0).box), int(behind.car(1).box));
    CHECK(by_number.car(0).box == 8 && by_number.car(1).box == 7);
    CHECK(pole.car(0).box == behind.car(1).box && pole.car(1).box == behind.car(0).box);
    CHECK(pole.car(0).box != behind.car(0).box);
}

// Every car of a field of 32 has one of the line's six boxes; the program's six cars keep theirs.
TEST(ai_pits_big_field_boxes) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const std::vector<std::string> labels{"s500_63", "ka_01"};
    auto session = sim::Session::open(*disc, "tsukuba", labels);
    std::vector<size_t> computer{0, 1};
    auto field = sim::ai::Field::open(*disc, "tsukuba", *session, computer);
    const sim::Program program = sim::Program::load(*disc);
    sim::ai::PitStops pits(*field, program, 32);
    std::vector<int> used(9, 0);
    for (int i = 0; i < 32; ++i) {
        const int box = pits.car(size_t(i)).box;
        CHECK(box >= 3 && box <= 8);
        if (i < 6) CHECK(box == 8 - i);
        else CHECK(box != 8); // (the player's own)
        if (box >= 3 && box <= 8) ++used[size_t(box)];
    }
    for (int box = 3; box < 8; ++box) CHECK(used[size_t(box)] == 6 || used[size_t(box)] == 7);
}

namespace {

// A whole field asked into the pits at once, from its standing start, until every car has stopped and is out again.
struct Crowd {
    int cars = 0, stopped = 0, out = 0;            // cars that stood in a box, that left the lane after it
    int hits = 0, held_hits = 0;                   // car-to-car hits on the lane; of them with a car standing in its box
    double back = 0, still = 0, longest = 0;       // seconds on the lane in reverse, standing outside a stop, the longest of a car
    int shared = 0;                                // stops begun in a box where another car stood
    double nearest = 1e9;                          // meters between two cars standing in boxes at once
    double merged = 1e9;                           // meters between two cars driving off their boxes or back on the course
    double seconds = 0;
    bool finite = true;
};

// `last_chance`: every car owes a stop it can make on this lap alone, so that boxes are shared.
std::optional<Crowd> crowd(Disc& disc, const std::string& course, int cars, double limit, bool last_chance = false) {
    db::SpecDb db = sim::ai::open_specdb(disc);
    const sim::Program program = sim::Program::load(disc);
    const gt3r::Volume* vol = &disc.volume();
    const auto read = [vol](const std::string& path) -> std::optional<Bytes> {
        const gt3r::Volume::Entry* e = vol->find(path);
        return e ? std::optional<Bytes>(vol->read(*e)) : std::nullopt;
    };
    const std::optional<Bytes> data = read("crs/" + course);
    const std::optional<course::AiData> ai = sim::ai::Field::read(read, course);
    if (!data || !ai) return std::nullopt;
    const course::CourseFile file = course::CourseFile::parse(*data);
    const std::optional<course::Runway> road = course::course_road(file, *data);
    if (!road || road->pit_stops.empty()) return std::nullopt;
    race::StartCourse starts(*road, file.section(*data, course::kSlotRunway), race::course_start(db, course).way);
    starts.set_race(race::Conductor::Other, std::vector<u8>(151, 0), -1);
    starts.add_lines(*ai, sim::ai::Tables::load(program));
    const race::StartRace& r = starts.race();
    std::vector<sim::Entry> entries(size_t(cars), sim::Entry{});
    std::vector<race::PlannedStart> plans;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!sim::stock_car(db, program, i % 2 ? "s500_63" : "ka_01", entries[i].equipment) && !sim::stock_car(db, program, "ka_01", entries[i].equipment)) return std::nullopt;
        entries[i].grid_place = int(i), entries[i].control = 2, entries[i].driver = 1;
        plans.push_back(race::plan_start(r, i, int(i)));
        race::put_start(entries[i], r, plans.back(), false, int(i), program);
    }
    sim::Session::Options options;
    options.hold_steps = 0;
    sim::Session session(db, program, std::make_shared<const course::Runway>(*road), entries, sim::course_row(db, course), &options);
    std::vector<size_t> computer(entries.size());
    for (size_t i = 0; i < computer.size(); ++i) computer[i] = i;
    const std::unique_ptr<sim::ai::Field> field = sim::ai::Field::open(disc, course, session, computer, sim::ai::Pace{});
    for (size_t i = 0; i < entries.size(); ++i) {
        field->start_line(i, race::first_line(r, plans[i], false, int(i), program, session.cars()[i].course_v, &session.cars()[i].position));
        session.set_driver_aids(i, field->params(i).aids, field->params(i).grip);
    }
    field->apply_start_delays(session);
    std::vector<race::CarInput> in(entries.size());
    for (u32 left = 120; left > 0; --left) field->step(session, in, -1, left);
    sim::ai::PitRace race;
    race.free_boxes = true;
    if (last_chance) race.laps = 3;
    sim::ai::PitStops pits(*field, program, entries.size(), sim::ai::session_pit_hooks(session), race);
    if (!pits.available()) return std::nullopt;

    Crowd c;
    c.cars = cars;
    struct Car {
        bool stopped = false, out = false, hit = false, held = false;
        double still = 0;
    };
    std::vector<Car> seen(entries.size());
    for (int step = 0; step < int(limit * 60) && c.out < cars; ++step) {
        c.seconds = step / 60.0;
        for (size_t i = 0; i < seen.size(); ++i)
            if (step > 20 * 60 && !seen[i].stopped && field->kind(i) == 0) pits.request(i); // (a car that missed the lane's start lost its request)
        for (size_t i = 0; last_chance && i < seen.size(); ++i) pits.set_owed(i, seen[i].stopped ? 0 : 3);
        pits.before(*field, in);
        field->step(session, in);
        pits.after(session, *field);
        for (size_t i = 0; i < seen.size(); ++i) {
            Car& s = seen[i];
            const bool lane = (pits.car(i).flags & 0x10) != 0, held = pits.car(i).hold != 0;
            const float v = session.record(i).speed.host();
            c.finite = c.finite && std::isfinite(v);
            const bool hit = lane && session.body(i).car_hit != 0;
            if (hit && !s.hit) {
                ++c.hits;
                for (size_t j = 0; j < seen.size(); ++j) {
                    const float x = session.cars()[i].position.x - session.cars()[j].position.x, z = session.cars()[i].position.z - session.cars()[j].position.z;
                    if (j != i && (held || pits.car(j).hold != 0) && x * x + z * z < 49) {
                        ++c.held_hits;
                        break;
                    }
                }
            }
            s.hit = hit;
            if (lane && !held) {
                if (v < -0.5f) c.back += 1 / 60.0;
                if (std::fabs(v) < 0.5f) c.still += 1 / 60.0, s.still += 1 / 60.0;
                c.longest = std::max(c.longest, s.still);
            }
            if (held && !s.held) {
                if (!s.stopped) s.stopped = true, ++c.stopped;
                for (size_t j = 0; j < seen.size(); ++j)
                    if (j != i && pits.car(j).hold != 0 && pits.car(j).box == pits.car(i).box) {
                        ++c.shared;
                        break;
                    }
            }
            if (held)
                for (size_t j = 0; j < i; ++j)
                    if (pits.car(j).hold != 0) {
                        const float x = session.cars()[i].position.x - session.cars()[j].position.x, z = session.cars()[i].position.z - session.cars()[j].position.z;
                        c.nearest = std::min(c.nearest, double(std::sqrt(x * x + z * z)));
                    }
            if (s.stopped && !held)
                for (size_t j = 0; j < i; ++j)
                    if (seen[j].stopped && pits.car(j).hold == 0) {
                        const float x = session.cars()[i].position.x - session.cars()[j].position.x, z = session.cars()[i].position.z - session.cars()[j].position.z;
                        c.merged = std::min(c.merged, double(std::sqrt(x * x + z * z)));
                    }
            s.held = held;
            if (s.stopped && !s.out && field->kind(i) == 0) s.out = true, ++c.out;
        }
    }
    return c;
}

} // namespace

// A big field sent in at once: every car stops and is out again; no car drives into one standing in its box, none backs out
// of the way, and two cars stand in one box only if nothing else is left. GT4R_PITS_CROWD="course ..." and
// GT4R_PITS_CROWD_CARS="n ..." run it elsewhere ("all": every course with a pit lane).
TEST(ai_pits_big_field_crowd) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const auto words = [](const char* key, const char* otherwise) {
        const char* v = std::getenv(key);
        std::istringstream s(v ? v : otherwise);
        std::vector<std::string> out;
        for (std::string w; s >> w;) out.push_back(w);
        return out;
    };
    std::vector<std::string> courses = words("GT4R_PITS_CROWD", "tsukuba");
    if (courses == std::vector<std::string>{"all"}) {
        courses.clear();
        for (const std::string& name : disc->volume().list_dir("crs/"))
            if (name.find_first_of("./") == std::string::npos) courses.push_back(name);
    }
    int ran = 0;
    for (const std::string& course : courses)
        for (const std::string& n : words("GT4R_PITS_CROWD_CARS", "16")) {
            const std::optional<Crowd> c = crowd(*disc, course, std::atoi(n.c_str()), 1500);
            if (!c) continue;
            std::printf("  %-16s %2d cars: %2d stopped, %2d out, %3d hits (%d with a car in its box), %.1f s back, %.1f s standing (%.1f the longest), %d shared, %.1f m apart, %.0f s\n",
                        course.c_str(), c->cars, c->stopped, c->out, c->hits, c->held_hits, c->back, c->still, c->longest, c->shared, c->nearest, c->seconds);
            CHECK(c->finite);
            CHECK(c->stopped == c->cars && c->out == c->cars);
            CHECK(c->held_hits == 0);
            CHECK(c->back < 1.0);
            CHECK(c->shared == 0);
            CHECK(c->nearest > 4);
            ++ran;
        }
    CHECK(ran > 0);
}

// Sixteen cars that all owe their stop on the same lap: more than the boxes, so some share one; every car makes its stop, and
// no two drive off inside each other.
TEST(ai_pits_big_field_last_chance) {
    Disc* disc = test::known_gt4_disc();
    if (!disc) SKIP("needs the Gran Turismo 4 disc (GT4R_DISC)");
    const std::optional<Crowd> c = crowd(*disc, "tsukuba", 16, 400, true);
    CHECK(c.has_value());
    if (!c) return;
    std::printf("  %d of %d cars stopped, %d sharing a box, %d hits (%d with a car in its box), %.1f s back, driving off %.1f m apart, %.0f s\n", c->stopped,
                c->cars, c->shared, c->hits, c->held_hits, c->back, c->merged, c->seconds);
    CHECK(c->stopped == c->cars && c->shared > 0);
    CHECK(c->held_hits == 0 && c->back < 1.0);
    CHECK(c->merged > 1.5); // (side by side at most: these cars are 1.4 and 1.6 m wide)
}

// At the lane's entry with five cars in it: another lap out, unless the car could not come back in time.
TEST(ai_pits_stay_out_pure) {
    using F = gt3r::ee::F;
    sim::ai::PitNeed n;
    n.lap = F(5000.0f);
    const F floor(0.6f), to_marker(200.0f);
    const auto out = [&](bool full, int owed, int entries) { return sim::ai::stay_out(n, full, floor, to_marker, owed, entries); };
    CHECK(out(true, 0, 10) && !out(false, 0, 10));
    CHECK(out(true, 1, 2) && !out(true, 1, 1) && !out(true, 2, 2)); // (a stop owed: not past its last entry)
    n.fuel_on = true, n.fuel_distance = F(50000.0f), n.fuel_used = F(20.0f); // 2,500 m a liter
    n.fuel = F(2.2f);
    CHECK(out(true, 0, 10)); // 5,500 m of 5,460
    n.fuel = F(2.1f);
    CHECK(!out(true, 0, 10));
    n.fuel = F(40.0f), n.wear_on = true, n.wear_limit = F(0.9f);
    n.wear = {F(1.0f), F(1.0f), F(0.85f), F(1.0f)};
    CHECK(out(true, 0, 10)); // (worn, over 0.75)
    n.wear[2] = F(0.74f);
    CHECK(!out(true, 0, 10));
    n.burst = {F(-10000.0f), F(-10000.0f), F(-10000.0f), F(-10000.0f)}, n.wear[2] = F(1.0f);
    CHECK(out(true, 0, 10)); // (new tires)
}
