// Rig parser of the Pico 4 Ultra with PicoLHSync (github.com/orzkwsk/QuestLHSync-Pico4Ultra): Meta's layout, with the
// cameras against the headset's IMU (x up, y left, z back) and fixed offsets in place and size that its own driver takes
// off again. The numbers are that driver's.
#include <string>

#include "core/rig/camera_list.h"
#include "core/rig/registry.h"
#include "core/rig/rig.h"
#include "core/util/json.h"

namespace {

using lhsync::JVal;

bool Accepts(const JVal &payload) {
  const JVal *kind = payload.get("kind"), *cams = payload.get("PicoCameraCalibration");
  return kind && kind->t == JVal::Str && kind->s == "pico" && cams && cams->t == JVal::Arr;
}

bool Parse(const JVal &root, lhsync::CameraRig &rig, lhsync::RigTraits &traits, std::string *error) {
  if (!Accepts(root)) {
    if (error) *error = "no PicoCameraCalibration list";
    return false;
  }
  if (!lhsync::ParseCameraList(*root.get("PicoCameraCalibration"), rig, error)) return false;
  constexpr lhsync::M3 kHeadFromImu{{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};
  constexpr lhsync::V3 kOffset{-0.02, 0.05, 0.04};  // m
  constexpr double kScale = 1 - 0.0058;
  for (lhsync::RigCamera &c : rig.cams) {
    if (!c.valid) continue;
    c.R = kHeadFromImu * c.R;
    c.t = kHeadFromImu * (c.t - kOffset);
    c.lens.fx /= kScale;
    c.lens.fy /= kScale;
    c.lens.cy -= 1;
  }
  traits = lhsync::RigTraits();
  return true;
}

}  // namespace

extern const lhsync::RigParser kRig_pico_ultra = {"pico_ultra", Accepts, Parse};
