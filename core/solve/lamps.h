// Lamps, told from base stations by how often they are lit.
// A 2.0 base station's lasers cross a camera's short exposure only now and then: even close up it is lit in about a
// quarter of the pictures. A light that is there in nearly every one is a lamp, a LED or their glint, whatever its size.
// Each camera's spots are followed from picture to picture to tell. (A Steam Frame recording: 430 of 928 other lights'
// spots left out, and none of the stations' 3066.)
#pragma once
#include <deque>
#include <map>
#include <vector>

#include "core/math/vec.h"

namespace lhsync {

// A sighting, by what stays the same when its pose is looked up again: camera, frame time on the headset's clock (s) and
// solid angle (sr).
struct SightingKey {
  int cam = 0;
  double g = 0;
  float sr = 0;
};

class Lamps {
 public:
  static constexpr double kSpan = 0.7;   // s of a light's sightings looked at
  static constexpr int kFrames = 18;     // pictures they cover at least
  static constexpr double kShare = 0.9;  // lit in this share of them: a lamp
  static constexpr double kGap = 0.35;   // s; a light gone longer is another one
  static constexpr double kNear = 1.2;   // deg; the next picture's spot this near is the same light

  // A picture's spots: rays in headset space, and a key for each. lamp: 1 for a lamp's; late: the keys of earlier spots
  // that turn out to be one's.
  void Frame(int cam, double t, const std::vector<V3> &O, const std::vector<V3> &D, const std::vector<SightingKey> &key,
             std::vector<char> &lamp, std::vector<SightingKey> &late);
  void Clear() { cams_.clear(); }

 private:
  struct Hit { double t; long f; SightingKey key; };
  struct Light { V3 O, D, turn; double t = 0; std::deque<Hit> hits; bool lamp = false; };
  struct Cam { std::vector<Light> l; long f = 0; };
  std::map<int, Cam> cams_;
};

}  // namespace lhsync
