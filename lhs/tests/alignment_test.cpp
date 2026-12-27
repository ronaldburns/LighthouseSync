// The alignment (LHSync's core) in simulated rooms full of things that look like base stations but aren't. What
// counts most is that it's never wrong: a tracker that isn't placed yet is a wait, one in the wrong place isn't.
#include <algorithm>
#include <memory>

#include "core/room/room_file.h"
#include "support/room.h"
#include "support/test.h"

using room::Pose;
using room::Station;
using test::Check;

namespace {

enum Layout {
  kUneven,  // four, two of them near the floor
  kLow,     // the same, but none higher than 88 cm
  kCorner,  // three in the corners of a square: turned by 90 degrees, two of them fit again
  kSquare,  // four in the corners of a square: turned by 90 degrees, it's the same room
  kThree,   // three, around someone who stays near the middle
};

struct Setup {
  const char *name;
  int seeds;                // so many rooms, each with another walk
  Layout layout = kUneven;
  double tilt = 0;          // deg, SteamVR's lighthouse space against the headset's
  double frame = 1 / 30.;   // s between pictures
  double exposure = 0.001;  // s
  bool clutter = true;      // lamps, reflections and controllers
  bool bright = false;      // most flashes at full brightness, not a few
  bool tracker = false;     // one's worn, on a foot. Only this tells a square room's four ways round apart
  int channel[4] = {9, 13, 6, 7};
  room::Headset headset = room::kSteamFrame;
  double chance = 0;        // of a flash in any picture; 0: as the base stations' rotors turn
  double told = 0;          // deg, how tilted the trackers say it is
};

constexpr double kStart = 1000;

// A headset and its driver in one of these rooms
class Simulation {
 public:
  Simulation(const Setup &setup, unsigned seed)
      : setup_(setup), random_(seed), sync_(Config(), [this](const std::string &s) { test::Note("%6.1f s  %s", now_ - kStart, s.c_str()); }) {
    std::string error;
    ready_ = Check(sync_.SetCalibration(room::Calibration(setup.headset), &error), "the calibration loads %s", error.c_str());
    optics_.Load(room::Calibration(setup.headset), &error);
    if (setup.headset != room::kSteamFrame) shutter_ = room::ShutterOf(setup.headset);
    else shutter_.period = setup.frame, shutter_.exposure = setup.exposure;
    const V3 uneven[] = {{0, 2.2, 0}, {1.71, .88, -2.25}, {-.91, 2.07, -4.14}, {.5, .42, -4.11}},
             low[] = {{0, .7, 0}, {1.71, .88, -2.25}, {-.91, .5, -4.14}, {.5, .42, -4.11}},
             square[] = {{-2.1, 2.3, -4.1}, {2.1, 2.2, -.1}, {2.0, 2.4, -4.2}, {-2.0, 2.3, 0}},
             three[] = {{-2.1, 2.3, -1.9}, {2.2, 2.2, 1.6}, {1.9, 2.4, -2.0}};
    const bool middle = setup.layout == kThree;
    const V3 *places = middle ? three : setup.layout == kUneven ? uneven : setup.layout == kLow ? low : square;
    for (int i = 0; i < (setup.layout == kCorner || middle ? 3 : 4); i++) {
      stations_.push_back({"LHB-AAAA000" + std::to_string(i + 1), places[i], setup.channel[i], {0, 1.1, middle ? 0 : -2.1}});
      stations_[i].Start(random_);
    }
    walk_ = middle ? std::make_unique<room::Walk>(random_, V3{0, 1.6, 0}, V3{.9, .12, .8})
                   : std::make_unique<room::Walk>(random_, V3{0, 1.62, -2.1}, V3{1.3, .12, 1.9});
    raw_ = InSpace(stations_, room::Space());
    for (auto &s : raw_) s.second = {Tilt() * s.second.first, Tilt() * s.second.second};
    sync_.SetChannels(Channels(stations_));
    if (setup.told) sync_.SetGravity(room::Rx(-setup.told / kDeg));
  }
  bool ready() const { return ready_; }

  // each(seconds since the start, the transform for the trackers) is called 20 times a second
  template <class F>
  void Run(double seconds, F each) {
    for (const double end = now_ + seconds; now_ < end; now_ += 0.001) {
      if (now_ >= next_pose_) {
        next_pose_ += 1 / pose_rate_;
        const Pose head = Seen(Pulled(Wander(walk_->At(now_))));
        sync_.OnHmdPose(now_, ToQuat(head.R), head.p);
        if (setup_.tracker) {
          const Pose real = walk_->At(now_);
          sync_.OnBodyPose(3, now_, ToLighthouse(real.p + real.R * V3{0.05, -1.45, 0.1}));
        }
      }
      if (now_ >= next_tick_) {
        next_tick_ += 0.05;
        sync_.SetStationsRaw(raw_, held_);
        sync_.OnPing(now_ - 0.002, now_, now_ - 0.001 - room::kHeadsetClock);
        each(now_ - kStart, sync_.Tick(now_));
      }
      if (now_ >= next_frame_) {
        const double t = next_frame_;
        next_frame_ += shutter_.period / (shutter_.others + 1);
        const bool looked_at = number_ % (shutter_.others + 1) == 0;
        const Pose head = walk_->At(t - kExpoDefault);
        for (int cam = shutter_.all_cameras ? 0 : 2; cam < 4; cam++) {
          const double found = shutter_.lag ? t + random_(0, shutter_.lag) : t;
          room::Picture picture(optics_, cam, head, random_);
          if (looked_at && !elsewhere_) Fill(picture, head, t);
          sync_.OnLine(now_ + shutter_.lag, looked_at ? picture.Line(number_, found).c_str() : picture.Skipped(number_, found).c_str());
        }
        number_++;
      }
    }
  }

  // SteamVR's idea of where the base stations are is off by up to `most` m
  void MisplaceStations(double most) {
    for (auto &s : raw_) s.second.first += V3{random_(-most, most), random_(-most, most), random_(-most, most)};
  }
  // it says so of one of them
  void Misreport(int i, V3 by) { raw_[stations_[i].serial].first += by; }
  void HoldRoom() { held_ = true; }  // as OpenHouse does
  // SteamVR is started again. The trackers' level takes a while to come
  void Restart() {
    sync_ = Sync(Config(), [this](const std::string &s) { test::Note("%6.1f s  %s", now_ - kStart, s.c_str()); });
    std::string error;
    sync_.SetCalibration(room::Calibration(setup_.headset), &error);
    sync_.SetChannels(Channels(stations_));
  }
  void TellLevel(double told) { sync_.SetGravity(room::Rx(-told / kDeg)); }
  // the headset's own tracking wanders around by up to so much, as real ones do
  void WanderHeadset(double degrees, double meters) { wander_deg_ = degrees, wander_m_ = meters; }
  // the headset finds itself somewhere else all at once, turned by 6 degrees
  void JumpHeadset() { jump_ = {Ry(6 / kDeg) * jump_.R, Ry(6 / kDeg) * jump_.p + V3{.1, .03, -.05}}; }
  void PosesAt(double rate) { pose_rate_ = rate; }
  // its tracking slides away and is pulled back 2 cm, 30 times a second, as it did on a real one that was taken off
  void PullHeadset(double seconds) { pull_from_ = now_, pull_to_ = now_ + seconds; }
  // a walk to another room, with none of the base stations in sight, and so far off by the end of it
  void Leave(double seconds, double degrees, V3 off) {
    elsewhere_ = true;
    for (int i = 1; i <= 100; i++) {
      jump_ = {Ry(degrees * i / 100 / kDeg), off * (i / 100.)};
      Run(seconds / 100, [](double, const Transform &) {});
    }
  }
  void Cover(bool on) { elsewhere_ = on; }  // its cameras
  void ComeBack() { elsewhere_ = false; }
  void SeeOnly(int n) { seen_ = n; }  // the first n base stations
  void FindPlace() { jump_ = space_; }
  // ...in so many steps
  void FindPlaceIn(int steps, double apart) {
    const V3 step = (space_.p - jump_.p) * (1. / steps);
    for (int i = 1; i < steps; i++) {
      jump_.p += step;
      Run(apart, [](double, const Transform &) {});
    }
    jump_ = space_;
  }
  // its space turns and moves, once and for all
  void MoveSpace(double degrees, V3 by) { space_ = jump_ = {Ry(degrees / kDeg) * jump_.R, Ry(degrees / kDeg) * jump_.p + by}; }
  // ...about base station i, which stays where the headset saw it
  void TurnAbout(int i, double degrees) {
    const V3 p = Seen({stations_[i].R, stations_[i].p}).p;
    MoveSpace(degrees, p - Ry(degrees / kDeg) * p);
  }
  // its tracking slides off by so much, with its cameras covered
  void Slide(double seconds, V3 by, bool covered = true) {
    elsewhere_ = covered;
    for (int i = 0; i < 100; i++) {
      jump_.p += by * .01;
      Run(seconds / 100, [](double, const Transform &) {});
    }
  }

  // the furthest the alignment puts a base station from where it is (m); -1 without an alignment
  double Off() {
    const Transform &x = sync_.last();
    if (!x.active) return -1;
    double off = 0;
    for (const Station &s : stations_) off = std::max(off, norm(ToM3(x.q) * raw_[s.serial].first + x.t - Seen({s.R, s.p}).p));
    return off;
  }
  // how far off level a transform leaves the trackers (deg)
  double OffLevel(const Transform &x) const { return TiltDeg(ToM3(x.q) * Tilt() * room::Space().R * T(jump_.R)); }

  std::string Spots() { return sync_.Spots(); }

 private:
  static SyncConfig Config() {
    SyncConfig c;
    c.dir = test::Dir();
    return c;
  }
  M3 Tilt() const { return room::Rx(setup_.tilt / kDeg); }
  V3 ToLighthouse(V3 p) const { return Tilt() * room::Space()(p); }
  Pose Seen(const Pose &p) const { return {jump_.R * p.R, jump_.R * p.p + jump_.p}; }  // by the headset's own tracking

  Pose Pulled(const Pose &p) const {
    if (now_ < pull_from_ || now_ >= pull_to_) return p;
    return {p.R, p.p + V3{0, 0, .66} * std::fmod(now_ - pull_from_, 1 / 30.)};
  }

  Pose Wander(const Pose &p) const {
    if (!wander_deg_) return p;
    const auto wave = [&](double period, double phase) { return std::sin(2 * kPi * now_ / period + phase); };
    return {::Tilt(wander_deg_ / kDeg * wave(7.3, 1), wander_deg_ / kDeg * wave(9.1, 2)) * p.R,
            p.p + V3{wave(8.3, 3), wave(6.7, 4), wave(11.9, 5)} * wander_m_};
  }

  void Fill(room::Picture &picture, const Pose &head, double t) {
    const V3 eye = picture.eye();
    for (const Station &s : stations_) {
      if (&s - &stations_[0] >= seen_) continue;
      if (setup_.chance ? random_.Chance(setup_.chance) : s.Lit(eye, t, shutter_.exposure) && random_.Chance(.9))
        picture.Add(s.p, 5, random_.Chance(setup_.bright ? .85 : .05) ? 255 : (int)random_(60, 220));
      // the laser off a glossy floor
      if (setup_.clutter && s.Lit({eye.x, -eye.y, eye.z}, t, shutter_.exposure) && random_.Chance(.4))
        picture.Add({s.p.x, -s.p.y, s.p.z}, 4, 255);
    }
    if (!setup_.clutter) return;
    static const V3 lamps[] = {{-.8, 2.45, -1.2}, {.9, 2.45, -3.0}, {-1.6, 1.7, -3.2}, {1.3, .8, -.6}, {-1.5, .75, -.4}, {.1, 2.0, .3}};
    for (V3 lamp : lamps) {
      if (random_.Chance(.93)) picture.Add(lamp, 8, 255);
      if (lamp.y > 1.5 && random_.Chance(.7)) picture.Add({lamp.x, -lamp.y, lamp.z}, 6, 255);  // its glint on the floor
    }
    for (int hand = 0; hand < 2; hand++) {  // the rings of lights on the controllers
      const double swing = 1.7 * t + 2 * hand;
      const V3 middle = head.p + head.R * V3{hand ? .22 : -.22, -.38 + .12 * std::sin(swing), -.42 + .1 * std::cos(1.3 * swing)};
      for (int i = 0; i < 8; i++)
        picture.Add(middle + head.R * V3{.05 * std::cos(i * kPi / 4), .05 * std::sin(i * kPi / 4), .02 * (i % 2)}, 5, 255);
    }
    if (random_.Chance(.3)) picture.Add(eye + picture.Look(room::Unit({random_(-1, 1), random_(-1, 1), 1})), 4, 255);
  }

  const Setup setup_;
  room::Shutter shutter_{0, 0, 0, 0, true};
  room::Random random_;
  Sync sync_;
  Optics optics_;
  std::vector<Station> stations_;
  std::unique_ptr<room::Walk> walk_;
  room::Raw raw_;
  Pose jump_, space_;
  double wander_deg_ = 0, wander_m_ = 0;
  bool ready_ = false, elsewhere_ = false, held_ = false;
  int seen_ = 4;
  double pull_from_ = 0, pull_to_ = 0;
  double pose_rate_ = 90;
  double now_ = kStart, next_pose_ = kStart, next_tick_ = kStart, next_frame_ = kStart + 1;
  unsigned number_ = 0;
};

const Setup kSetups[] = {
    {"lamps", 6},
    {"close-channels", 6, kUneven, 0, 0.030, 0.001, true, false, false, {1, 2, 3, 4}},
    {"low-stations", 4, kLow},
    {"long-exposure", 3, kUneven, 0, 1 / 30., 0.0022},
    {"bright", 3, kUneven, 0, 0.030, 0.001, true, true},
    {"no-lamps", 2, kUneven, 0, 1 / 30., 0.001, false},
    {"corner", 6, kCorner, 0, 1 / 30., 0.001, true, false, true},
    {"square", 6, kSquare, 0, 1 / 30., 0.001, true, false, true},
    {"tilted", 6, kUneven, 1, 1 / 30., 0.001, true, false, true},
    {"tilted-corner", 6, kCorner, 1, 1 / 30., 0.001, true, false, true},
    {"tilted-far", 6, kUneven, 2.5, 1 / 30., 0.001, true, false, true},
    // the other headsets. They only look at the brightest spots, and can't tell a lamp by how often it's lit
    {"quest-pro", 3, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kQuestPro},
    {"quest-2", 3, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kQuest2},
    {"pico-4", 3, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kPico4},
    {"pico-4-ultra", 3, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kPico4Ultra},
    {"galaxy-xr", 3, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kGalaxyXR},
    {"lamps-quest-pro", 3, kUneven, 0, 0, 0, true, true, true, {9, 13, 6, 7}, room::kQuestPro},
    {"lamps-pico-4", 3, kUneven, 0, 0, 0, true, true, true, {9, 13, 6, 7}, room::kPico4},
};
// Walks that came out wrong up to 2.0.0 and 1.28.6, among hundreds that didn't: many wrong places had as much support as
// the right one, and which were looked at more closely was left to chance...
const Setup kTied{"tied", 0, kThree, 0, 1 / 30., 0.001, false, true, false, {1, 5, 9, 0}};
const int kTiedSeeds[] = {17, 875};
// ...or nearly every flash was one base station's, and two others could share them
const Setup kShared{"shared", 0, kThree, 0, 1 / 30., 0.001, false, true, false, {1, 5, 9, 0}, room::kSteamFrame, .3};
const int kSharedSeeds[] = {17, 76, 346};

void NeverWrong(const Setup &setup, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  const double wrong = setup.tilt ? 0.4 : 0.05;  // m. Until the room's levelled, a tilt bends everything by a bit
  double first = -1, worst = 0, last = 0;
  int bad = 0, lost = 0;
  room.Run(150, [&](double t, const Transform &) {
    last = room.Off();
    if (last < 0) lost += first >= 0;
    else if (first < 0) first = t;
    bad += last > wrong;
    worst = std::max(worst, last);
  });
  test::Note("%s", room.Spots().c_str());
  if (setup.headset != room::kSteamFrame && setup.clutter)  // the lamps can win for a while
    test::KnownLimit(!bad, "with lamps and no way to tell them by how often they're lit: wrong for %.0f s", bad * 0.05);
  else Check(!bad, "never wrong: a base station was %.1f cm off at most (%.1f s over %.0f cm)", worst * 100, bad * 0.05, wrong * 100);
  // with lamps it can't leave out, it takes its time over which way round the room is; far off level, it has to find that too
  Check(first >= 0 && first < ((setup.headset != room::kSteamFrame && setup.clutter) || setup.tilt >= 2 ? 100 : 60), "aligned after %.1f s", first);
  Check(!lost, "stays aligned");
  Check(last >= 0 && last < 0.05, "%.1f cm off in the end", last * 100);
}

// Which way is level comes from what the cameras saw over the last minutes. After the headset's tracking jumps that
// starts over, and the first seconds alone can say something quite different (fixed in 1.28.4)
void StaysLevel(unsigned seed) {
  static const Setup setup{"", 0, kUneven, 0.5, 1 / 30., 0.001, true, false, true};
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.MisplaceStations(0.03);
  room.WanderHeadset(0.6, 0.02);
  room.Run(100, [](double, const Transform &) {});
  double worst = 0, least = 90;
  for (int i = 0; i < 8; i++) {
    room.JumpHeadset();
    room.Run(17, [&](double, const Transform &x) {
      if (!x.active) return;
      worst = std::max(worst, room.OffLevel(x));
      least = std::min(least, room.OffLevel(x));
    });
  }
  Check(worst - least < 0.2, "through 8 jumps, the room tips by %.2f degrees (%.2f off level at most)", worst - least, worst);
}

// The base station OpenHouse builds its room on was put up again somewhere else, so all of it is tilted. As OpenHouse believes
// its room more than the trackers, they say it's less than that. On a real one it was 12.1 degrees, and they said 9.7
const Setup kPutUpAgain[] = {{"moved", 6, kUneven, 12.1, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 9.7},
                        {"moved-lamps", 6, kUneven, 12.1, 1 / 30., 0.001, true, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 9.7},
                        {"moved-level-right", 3, kUneven, 12.1, 1 / 30., 0.001, true, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 12.1},
                        {"moved-no-level", 3, kUneven, 8, 1 / 30., 0.001, false, false, true}};

// The trackers can be further off than that
const Setup kSaidLess[] = {{"moved-said-half", 3, kUneven, 12.1, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 6},
                           {"moved-far", 3, kUneven, 20, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 13}};

void StationsMoved(const Setup &setup, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  double right = -1, last = -1;
  int bad = 0;
  room.Run(200, [&](double t, const Transform &) {
    last = room.Off();
    if (last < 0 || last > 0.05) right = -1;
    else if (right < 0) right = t;
    bad += last > 0.4;
  });
  test::Note("%s", room.Spots().c_str());
  Check(right >= 0 && right < 150, "right from %.0f s on (%.1f cm off in the end)", right, last * 100);
  Check(bad * 0.05 < 60, "more than 40 cm off for %.0f s", bad * 0.05);
}

// OpenHouse has a base station 20 cm too high. That's as good a reason for what the cameras see as a tilted room, but it isn't one
void WrongStation(Layout layout, int station, bool held, unsigned seed) {
  const Setup setup{"", 0, layout, 0, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 0.0001};
  Simulation room(setup, seed);
  if (!room.ready()) return;
  if (held) room.HoldRoom();
  room.Run(90, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  room.Misreport(station, {0, 0.2, 0});
  double tip = 0;
  room.Run(300, [&](double, const Transform &x) { if (x.active) tip = std::max(tip, room.OffLevel(x)); });
  Check(tip < 0.5, "the room is tipped by %.2f degrees at most", tip);
  room.Misreport(station, {0, -0.2, 0});
  room.Run(120, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "%.1f cm off once it's right again", room.Off() * 100);
}

// The level the cameras found is still there after a restart
void MovedThenRestarted(const Setup &setup, bool held, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  if (held) room.HoldRoom();
  room.Run(150, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  room.Restart();
  double worst = 0;
  room.Run(45, [&](double, const Transform &) { worst = std::max(worst, room.Off()); });
  if (setup.told) room.TellLevel(setup.told);
  room.Run(200, [&](double, const Transform &) { worst = std::max(worst, room.Off()); });
  Check(worst < 0.05, "%.1f cm off at most after a restart", worst * 100);
  Check(room.Off() >= 0, "aligned in the end");
}

// ...also if nobody puts the headset on for some minutes, and it only sees lamps. They pull at any alignment meanwhile: in a
// room that isn't tilted, one of these walks starts 6 cm off as well
void MovedThenUnused(unsigned seed) {
  const Setup &setup = kPutUpAgain[1];
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.HoldRoom();
  room.Run(200, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  room.Restart();
  room.TellLevel(setup.told);
  room.SeeOnly(0);
  room.Run(150, [](double, const Transform &) {});
  room.SeeOnly(4);
  double worst = 0, over = 0;
  room.Run(100, [&](double, const Transform &) { worst = std::max(worst, room.Off()), over += .05 * (room.Off() > 0.05); });
  Check(worst < 0.1 && over < 10, "%.1f cm off at most once it's worn, over 5 cm for %.1f s", worst * 100, over);
  Check(room.Off() >= 0 && room.Off() < 0.05, "%.1f cm off in the end", room.Off() * 100);
}

// Too little for the cameras to look for a level, and too much to go back to the trackers' one
const Setup kSaidLittle[] = {{"saved-level-said-4.2", 2, kUneven, 4.2, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 4.2},
                             {"saved-level-said-4.9", 2, kUneven, 4.9, 1 / 30., 0.001, false, false, true, {9, 13, 6, 7}, room::kSteamFrame, 0, 4.9}};

// The level the cameras found is saved, and then it's wrong: the base stations were moved again
void SavedLevelWrong(const Setup &setup, double saved, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.HoldRoom();
  room.Run(100, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  RoomFile file;
  const std::string path = test::Dir() + "/room.json";
  if (!Check(file.Load(path) == RoomFile::LoadResult::Ok, "the room is saved")) return;
  file.level = room::Rx(-saved / kDeg);
  file.by_cameras = true;
  file.Save(path);
  room.Restart();
  room.TellLevel(setup.told);
  double right = -1;
  room.Run(300, [&](double t, const Transform &) {
    if (room.Off() < 0 || room.Off() > 0.05) right = -1;
    else if (right < 0) right = t - 100;
  });
  Check(right >= 0 && right < 250, "saved as %.1f degrees: right from %.0f s on (%.1f cm off in the end)", saved, right, room.Off() * 100);
}

const Setup kHome{"", 0, kUneven, 0, 1 / 30., 0.001, false, true, true};
const Setup kQuestHome{"", 0, kUneven, 0, 0, 0, false, true, true, {9, 13, 6, 7}, room::kQuest2};

// Somebody takes the headset off to wipe its lenses. It hasn't gone anywhere, even if its tracking says so for a moment
void TakenOff(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  double worst = 0;
  for (int i = 0; i < 3; i++) {
    room.PullHeadset(.8);
    room.Run(20, [&](double, const Transform &) { worst = std::max(worst, room.Off()); });
  }
  Check(worst < 0.05, "taken off three times: %.1f cm off at most", worst * 100);
}

// The headset's tracking gets worse in another room, and finds its place when it's back
void OtherRoom(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.Run(60, [](double, const Transform &) {});
  Check(room.Off() >= 0 && room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  room.Leave(30, 3, {.2, .05, -.25});
  room.FindPlace();
  room.ComeBack();
  double worst = 0;
  room.Run(30, [&](double, const Transform &) { worst = std::max(worst, room.Off()); });
  Check(worst < 0.05, "back in the room: %.1f cm off at most", worst * 100);
}

// ...or its space is another one from then on
void NewSpace(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.Run(60, [](double, const Transform &) {});
  room.Leave(20, 0, {});
  for (int i = 0; i < 4; i++) room.JumpHeadset();
  room.ComeBack();
  double right = -1, now = 0;
  room.Run(40, [&](double t, const Transform &) {
    now = t;
    if (room.Off() > 0.05) right = -1;
    else if (right < 0) right = t;
  });
  Check(right >= 0 && right < now - 25, "back in the room, with its space moved: right after %.1f s", right - now + 40);
}

const auto kNothing = [](double, const Transform &) {};

double Worst(Simulation &room, double seconds) {
  double worst = 0;
  room.Run(seconds, [&](double, const Transform &) { worst = std::max(worst, room.Off()); });
  return worst;
}

// How long it's off by more than 5 cm
double Wrong(Simulation &room, double seconds) {
  int n = 0;
  room.Run(seconds, [&](double, const Transform &) { n += room.Off() > 0.05; });
  return n * 0.05;
}

// A small correction of its tracking long before changes nothing about that
void SmallThenLost(const Setup &setup, double rate, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.PosesAt(rate);
  room.Run(60, kNothing);
  room.MoveSpace(0, {.011, 0, 0});
  room.Run(60, kNothing);
  Check(room.Off() < 0.05, "aligned (%.1f cm off)", room.Off() * 100);
  room.Slide(30, {.18, .02, -.15});
  room.FindPlace();
  room.Cover(false);
  const double worst = Worst(room, 20);
  Check(worst < 0.05, "it lost its place and found it again: %.1f cm off at most", worst * 100);
}

// Its cameras are covered for a few seconds, and its tracking slides off meanwhile
void Covered(const Setup &setup, double rate, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.PosesAt(rate);
  room.Run(60, kNothing);
  room.Slide(4, {.18, 0, -.18});
  room.FindPlace();
  room.Cover(false);
  const double worst = Worst(room, 20);
  Check(worst < 0.05, "covered for 4 s: %.1f cm off at most", worst * 100);
}

// It moves twice, one right after the other, with base stations in sight
void MovesTwice(double apart, unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.MoveSpace(8, {.12, 0, -.09});
  room.Run(apart, kNothing);
  room.MoveSpace(3, {-.02, .01, .1});
  const double wrong = Wrong(room, 20);
  Check(wrong < 0.3, "its space moved twice, %.1f s apart: off for %.1f s", apart, wrong);
}

// The same with nothing in sight: one move, the other, both or none of them, only what it sees later can tell
void MovesTwiceUnseen(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.Cover(true);
  room.Run(10, kNothing);
  room.MoveSpace(8, {.12, 0, -.09});
  room.Run(1, kNothing);
  room.MoveSpace(5, {-.1, .01, .2});
  room.Run(10, kNothing);
  room.Cover(false);
  const double wrong = Wrong(room, 30);
  Check(wrong < 5, "its space moved twice, out of sight: off for %.1f s", wrong);
}

// Its cameras are covered so briefly that it still seems to know its place, and a small correction follows
void CoveredBriefly(const Setup &setup, double rate, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.PosesAt(rate);
  room.Run(60, kNothing);
  room.Slide(1, {.18, 0, -.18});
  room.FindPlace();
  room.Cover(false);
  room.Run(seed % 2 ? .25 : .6, kNothing);
  room.MoveSpace(0, {.012, 0, 0});
  const double wrong = Wrong(room, 40);
  Check(wrong < 5, "covered for 1 s: off for %.1f s", wrong);
}

// It finds its place in two steps
void TwoSteps(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.Slide(1, {.18, 0, -.18});
  room.FindPlaceIn(2, .3);
  room.Cover(false);
  const double wrong = Wrong(room, 40);
  Check(wrong < 5, "in two steps: off for %.1f s", wrong);
}

// Its space moves by a few centimeters with nothing in sight
void MovesABitUnseen(const Setup &setup, double rate, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.PosesAt(rate);
  room.Run(60, kNothing);
  room.Cover(true);
  room.Run(10, kNothing);
  room.MoveSpace(0, {.07, 0, -.05});
  room.Run(5, kNothing);
  room.Cover(false);
  const double wrong = Wrong(room, 40);
  Check(wrong < 8, "its space moved by 9 cm, out of sight: off for %.1f s", wrong);
}

// It loses its place and finds it again, five times, and sees nothing in between
void LostOften(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  for (int i = 0; i < 5; i++) {
    room.Slide(6, {i % 2 ? -.15 : .2, .02, .12});
    room.FindPlace();
    room.Run(1, kNothing);
  }
  room.Cover(false);
  const double wrong = Wrong(room, 40);
  Check(wrong < 5, "lost and found five times: off for %.1f s", wrong);
}

// ...further away each time, and it may move as well
void LostOftenFar(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room::Random random(seed + 2000);
  room.PosesAt(500);
  room.Run(60, kNothing);
  for (int i = 0; i < 5; i++) {
    if (i == 2) room.Cover(true), room.MoveSpace(random(-10, 10), {random(-.3, .3), 0, random(-.3, .3)});
    room.Slide(6, {random(-.4, .4), random(-.05, .05), random(-.4, .4)});
    room.FindPlace();
    room.Run(1, kNothing);
  }
  room.Cover(false);
  const double wrong = Wrong(room, 40);
  test::Note("LOST off for %.1f s", wrong);
  Check(wrong < 6, "lost and found five times, far off: off for %.1f s", wrong);
}

// Real corrections of a few centimeters, again and again, with base stations in sight
void CorrectsOften(const Setup &setup, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room::Random random(seed + 3000);
  room.PosesAt(500);
  room.Run(60, kNothing);
  double wrong = 0;
  for (int i = 0; i < 100; i++) {
    room.MoveSpace(random(-.3, .3), {random(-.03, .03), random(-.005, .005), random(-.03, .03)});
    wrong += Wrong(room, 4);
  }
  test::Note("OFTEN off for %.1f s", wrong);
  Check(wrong < 4, "100 corrections: off for %.1f s", wrong);
}

// It moves, and a small correction follows right after
void MovesThenCorrects(const Setup &setup, double rate, unsigned seed) {
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.PosesAt(rate);
  room.Run(60, kNothing);
  room.MoveSpace(8, {.25, 0, -.2});
  room.Run(.1, kNothing);
  room.MoveSpace(0, {.012, 0, 0});
  const double wrong = Wrong(room, 40);
  Check(wrong < 1, "a correction right after a jump: off for %.1f s", wrong);
}

// It loses its place with base stations in sight, which shows where it really is
void SlidesInSight(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.Slide(1, {.18, 0, -.18}, false);
  room.Run(2.5, kNothing);
  room.FindPlace();
  room.Run(.3, kNothing);
  const double wrong = Wrong(room, 20);
  Check(wrong < .1, "its tracking slid away and back: off for %.1f s", wrong);
}

// Its space moves with nothing in sight, and many small corrections follow
void MovesThenCreeps(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.Cover(true);
  room.Run(5, kNothing);
  room.MoveSpace(5, {.3, 0, -.2});
  for (int i = 0; i < 15; i++) room.Run(1, kNothing), room.MoveSpace(0, {.012, 0, .012});
  room.Cover(false);
  const double wrong = Wrong(room, 30);
  Check(wrong < 5, "its space moved, and 15 corrections: off for %.1f s", wrong);
}

// Its space turns about a base station, whose light then fits before and after it
void TurnsAboutStation(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.Cover(true);
  room.Run(5, kNothing);
  room.TurnAbout((seed - 1) % 4, 4);
  room.Cover(false);
  const double wrong = Wrong(room, 30);
  Check(wrong < 6, "its space turned about a base station: off for %.1f s", wrong);
}

// Everything that can happen to it, one after the other
void Mixed(const Setup &setup, double rate, unsigned seed, int stations = 4) {
  const bool frame = setup.headset == room::kSteamFrame;  // the others only see jumps of 5 cm and more
  Simulation room(setup, seed);
  if (!room.ready()) return;
  room.SeeOnly(stations);
  room::Random random(seed + 1000);
  room.PosesAt(rate);
  room.Run(60, kNothing);
  const auto some = [&](double most) { return V3{random(-most, most), random(-most, most) / 5, random(-most, most)}; };
  const auto small = [&] { room.MoveSpace(random(-.5, .5), some(.01)); };
  const auto large = [&](double degrees, double most) {
    if (frame) room.MoveSpace(random(-degrees, degrees), some(most));
    else room.MoveSpace(random(-3, 3), {random.Chance(.5) ? .35 : -.35, 0, random(-.3, .3)});
  };
  double wrong = 0, longest = 0;
  int n = 0;
  for (; n < 24; n++) {
    const int kind = frame ? (int)random(0, 8) : random.Chance(.3) ? 1 : random.Chance(.5) ? 5 : 6;
    const double before = wrong;
    double covered = 0;
    if (kind == 0) small();
    if (kind == 1) large(30, .5);
    if (kind == 2) room.MoveSpace(random(-3, 3), some(.08));
    if (kind == 3) {
      room.MoveSpace(random(-8, 8), some(.2));
      wrong += Wrong(room, random(.1, 1.5));
      room.MoveSpace(random(-8, 8), some(.2));
    }
    if (kind == 4) room.PullHeadset(random(.2, 1));
    if (kind >= 5) {
      covered = random.Chance(.5) ? random(.5, 4) : random(4, 30);
      if (kind == 6) {
        room.Cover(true);
        room.Run(covered, kNothing);
        large(15, .4);
      } else {
        room.Slide(covered, some(.3));
        if (frame && random.Chance(.4)) room.FindPlaceIn(2, random(.1, .6));
        else room.FindPlace();
      }
      if (kind == 7) room.Run(random(0, 2), kNothing), small();
      room.Cover(false);
    }
    wrong += Wrong(room, random(5, 30));
    if (wrong - before > .04) test::Note("event %d of kind %d, covered for %.1f s: off for %.1f s", n, kind, covered, wrong - before);
    longest = std::max(longest, wrong - before);
  }
  test::Note("MIXED %.1f s in all, %.1f s at most, after %d events", wrong, longest, n);
  Check(longest < (stations < 4 ? 28 : 10), "off for %.1f s at most", longest);
  Check(wrong < (stations < 4 ? 120 : 60), "off for %.1f s in all", wrong);
}

// It jumps away as its cameras are covered, and back before they see anything again
void ThereAndBack(unsigned seed) {
  Simulation room(kHome, seed);
  if (!room.ready()) return;
  room.PosesAt(500);
  room.Run(60, kNothing);
  room.JumpHeadset();
  room.Cover(true);
  room.Run(15, kNothing);
  room.FindPlace();
  room.Run(.5, kNothing);
  Check(room.Off() < 0.05, "away and back again: %.1f cm off", room.Off() * 100);
}

}  // namespace

std::vector<test::Case> test::AlignmentTests() {
  std::vector<Case> cases;
  for (const Setup &setup : kSetups)
    for (int seed = 1; seed <= setup.seeds; seed++)
      cases.push_back({std::string("alignment/") + setup.name + "-" + std::to_string(seed), [&setup, seed] { NeverWrong(setup, seed); }});
  for (const Setup &setup : kPutUpAgain)
    for (int seed = 1; seed <= setup.seeds; seed++)
      cases.push_back({std::string("stations/") + setup.name + "-" + std::to_string(seed), [&setup, seed] { StationsMoved(setup, seed); }});
  for (const Setup &setup : kSaidLess)
    for (int seed = 1; seed <= setup.seeds; seed++)
      cases.push_back({std::string("stations/") + setup.name + "-" + std::to_string(seed), [&setup, seed] { StationsMoved(setup, seed); }});
  for (int saved : {-12, 0, 5, 8, 17, 20})
    for (int seed = 1; seed <= 2; seed++)
      cases.push_back({"stations/saved-level-" + std::to_string(saved) + "-" + std::to_string(seed), [saved, seed] { SavedLevelWrong(kPutUpAgain[2], saved, seed); }});
  for (const Setup &setup : kSaidLittle)
    for (int seed = 1; seed <= setup.seeds; seed++)
      cases.push_back({std::string("stations/") + setup.name + "-" + std::to_string(seed), [&setup, seed] { SavedLevelWrong(setup, 12.1, seed); }});
  for (int seed = 1; seed <= 6; seed++) {
    const std::string n = std::to_string(seed);
    cases.push_back({"stations/one-wrong-" + n, [seed] { WrongStation(kUneven, 1, true, seed); }});
    cases.push_back({"stations/one-wrong-of-three-" + n, [seed] { WrongStation(kCorner, seed % 2 + 1, true, seed); }});
    cases.push_back({"stations/restart-" + n, [seed] { MovedThenRestarted(kPutUpAgain[0], false, seed); }});
    cases.push_back({"stations/restart-held-" + n, [seed] { MovedThenRestarted(kPutUpAgain[0], true, seed); }});
    cases.push_back({"stations/restart-unused-" + n, [seed] { MovedThenUnused(seed); }});
    cases.push_back({"stations/restart-no-level-" + n, [seed] { MovedThenRestarted(kPutUpAgain[3], false, seed); }});
  }
  for (int seed : kTiedSeeds) cases.push_back({"alignment/tied-" + std::to_string(seed), [seed] { NeverWrong(kTied, seed); }});
  for (int seed : kSharedSeeds) cases.push_back({"alignment/shared-" + std::to_string(seed), [seed] { NeverWrong(kShared, seed); }});
  for (int seed = 1; seed <= 6; seed++) cases.push_back({"level/after-jumps-" + std::to_string(seed), [seed] { StaysLevel(seed); }});
  for (int seed = 1; seed <= 6; seed++) {
    cases.push_back({"comeback/taken-off-" + std::to_string(seed), [seed] { TakenOff(seed); }});
    cases.push_back({"comeback/other-room-" + std::to_string(seed), [seed] { OtherRoom(seed); }});
    cases.push_back({"comeback/new-space-" + std::to_string(seed), [seed] { NewSpace(seed); }});
    cases.push_back({"comeback/small-then-lost-" + std::to_string(seed), [seed] { SmallThenLost(kHome, 500, seed); }});
    cases.push_back({"comeback/small-then-lost-quest-" + std::to_string(seed), [seed] { SmallThenLost(kQuestHome, 90, seed); }});
    cases.push_back({"comeback/covered-" + std::to_string(seed), [seed] { Covered(kHome, 500, seed); }});
    cases.push_back({"comeback/covered-quest-" + std::to_string(seed), [seed] { Covered(kQuestHome, 90, seed); }});
    cases.push_back({"comeback/moves-twice-" + std::to_string(seed), [seed] { MovesTwice(seed % 2 ? 0.3 : 0.8, seed); }});
    cases.push_back({"comeback/moves-twice-unseen-" + std::to_string(seed), [seed] { MovesTwiceUnseen(seed); }});
    cases.push_back({"comeback/covered-briefly-" + std::to_string(seed), [seed] { CoveredBriefly(kHome, 500, seed); }});
    cases.push_back({"comeback/covered-briefly-quest-" + std::to_string(seed), [seed] { CoveredBriefly(kQuestHome, 90, seed); }});
    cases.push_back({"comeback/two-steps-" + std::to_string(seed), [seed] { TwoSteps(seed); }});
    cases.push_back({"comeback/moves-a-bit-unseen-" + std::to_string(seed), [seed] { MovesABitUnseen(kHome, 500, seed); }});
    cases.push_back({"comeback/moves-a-bit-unseen-quest-" + std::to_string(seed), [seed] { MovesABitUnseen(kQuestHome, 90, seed); }});
    cases.push_back({"comeback/lost-often-" + std::to_string(seed), [seed] { LostOften(seed); }});
    cases.push_back({"comeback/slides-in-sight-" + std::to_string(seed), [seed] { SlidesInSight(seed); }});
    cases.push_back({"comeback/moves-then-creeps-" + std::to_string(seed), [seed] { MovesThenCreeps(seed); }});
    cases.push_back({"comeback/turns-about-station-" + std::to_string(seed), [seed] { TurnsAboutStation(seed); }});
    cases.push_back({"comeback/lost-often-far-" + std::to_string(seed), [seed] { LostOftenFar(seed); }});
    cases.push_back({"comeback/corrects-often-" + std::to_string(seed), [seed] { CorrectsOften(kHome, seed); }});
    cases.push_back({"comeback/corrects-often-lamps-" + std::to_string(seed), [seed] { CorrectsOften(kSetups[0], seed); }});
    cases.push_back({"comeback/moves-then-corrects-" + std::to_string(seed), [seed] { MovesThenCorrects(kHome, 500, seed); }});
    cases.push_back({"comeback/moves-then-corrects-quest-" + std::to_string(seed), [seed] { MovesThenCorrects(kQuestHome, 90, seed); }});
    cases.push_back({"mixed/frame-" + std::to_string(seed), [seed] { Mixed(kHome, 500, seed); }});
    cases.push_back({"mixed/two-stations-" + std::to_string(seed), [seed] { Mixed(kHome, 500, seed, 2); }});
    cases.push_back({"mixed/quest-" + std::to_string(seed), [seed] { Mixed(kQuestHome, 90, seed); }});
    cases.push_back({"comeback/there-and-back-" + std::to_string(seed), [seed] { ThereAndBack(seed); }});
  }
  return cases;
}
