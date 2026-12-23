// A made-up room for the tests, with a headset walking around in it: base stations that sweep their lasers the way real
// ones do, lamps, reflections and controllers. The right answer is known, so the tests can tell how far off the
// alignment is. Everything comes from a seed: a test does the same thing every time.
//
// Two spaces: the headset's, which positions here are in, and SteamVR's lighthouse space (Space), turned and moved
// against it. Finding the way from one to the other is what LighthouseSync does.
#pragma once
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../../src/driver/sync.h"

namespace room {

using Raw = std::map<std::string, std::pair<V3, M3>>;  // the base stations as SteamVR has them

class Random {
 public:
  explicit Random(unsigned seed) : g_(seed) {}
  double operator()(double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(g_); }
  bool Chance(double p) { return (*this)(0, 1) < p; }

 private:
  std::mt19937 g_;
};

inline V3 Unit(V3 v) { return v * (1 / norm(v)); }
inline M3 Rx(double a) {  // a tilt about the x axis
  M3 R;
  R.m[1][1] = R.m[2][2] = std::cos(a);
  R.m[2][1] = std::sin(a);
  R.m[1][2] = -R.m[2][1];
  return R;
}
inline M3 Facing(V3 from, V3 to) {  // a base station looks along its own -z
  const V3 z = Unit(from - to), x = Unit(cross(V3{0, 1, 0}, z)), y = cross(z, x);
  M3 R;
  for (int r = 0; r < 3; r++) R.m[r][0] = x[r], R.m[r][1] = y[r], R.m[r][2] = z[r];
  return R;
}

struct Pose { M3 R; V3 p; };

// The headset's space -> SteamVR's lighthouse space
struct Space {
  M3 R = Ry(-0.6);
  V3 t = Ry(-0.6) * V3{-0.4, -0.1, 0.7};
  V3 operator()(V3 p) const { return R * p + t; }
  M3 operator()(const M3 &turn) const { return R * turn; }
  // turned about a point of the lighthouse space, as SteamVR does when it works the base stations' places out again
  void Turn(const M3 &by, V3 about) { R = by * R; t = by * (t - about) + about; }
};

// The headsets the driver knows. Quest 1, 2 and Pro send Meta's calibration files; a rooted Pico 4 has our own headset
// part, and a Pico 4 Ultra and a Galaxy XR have ones from other projects
enum Headset { kSteamFrame, kQuestPro, kQuest2, kPico4, kPico4Ultra, kGalaxyXR };

// Their cameras, all made up: 0 and 1 look down and to the sides, 2 and 3 up. Of a Steam Frame's the alignment only uses
// the upper two, and a Quest Pro only sends those
struct Camera { V3 look, at; int w, h; };
Camera CameraOf(Headset headset, int cam);
// ... as the headset part sends them to the PC
std::string Calibration(Headset headset = kSteamFrame);

// How a headset takes pictures: one the reader looks for spots in every `period` s, with `others` between them that it
// only counts. The stamp is when the reader found it, up to `lag` s late
struct Shutter { double period, exposure, lag; int others; bool all_cameras; };
Shutter ShutterOf(Headset headset);

struct Station {
  std::string serial;
  V3 p;
  int channel;  // 1 to 16; 0: a 1.0 base station
  V3 facing{0, 1.2, 0};
  M3 R{};
  double period = 0, phase = 0;  // of its rotor

  void Start(Random &random);
  // whether its laser crosses `at` during a camera's exposure that ends at t
  bool Lit(V3 at, double t, double exposure) const;
};
// SteamVR's list of them, and their channels
Raw InSpace(const std::vector<Station> &stations, const Space &space);
std::map<std::string, int> Channels(const std::vector<Station> &stations);

// A head that wanders around, turning and nodding, without ever repeating itself
class Walk {
 public:
  Walk(Random &random, V3 middle, V3 reach);
  Pose At(double t) const;

 private:
  struct Wave { double size[5], speed[5], phase[5]; };
  double Sum(const Wave &w, double t) const;
  Wave yaw_, pitch_, x_, y_, z_;
  V3 middle_, reach_;
};

// One camera's picture as the headset sends it: the bright spots, no image
class Picture {
 public:
  Picture(const Optics &optics, int cam, const Pose &head, Random &random);
  // a light at `at`; false if this camera can't see it
  bool Add(V3 at, int pixels, int brightness);
  std::string Line(unsigned number, double t) const;  // t: when it was taken, by the headset's clock
  std::string Skipped(unsigned number, double t) const;  // one the headset's reader didn't look for spots in
  V3 eye() const { return eye_; }                     // where the camera is
  V3 Look(V3 d) const { return R_ * d; }              // a direction from the camera's own axes
  int count() const { return count_; }
  int last_x10() const { return x10_; }
  int last_y10() const { return y10_; }

 private:
  const Optics &optics_;
  Random &random_;
  int cam_, count_ = 0, x10_ = 0, y10_ = 0;
  M3 R_;
  V3 eye_;
  std::string spots_;
};

// The headset's clock starts at another moment than the PC's
constexpr double kHeadsetClock = 500;

}  // namespace room
