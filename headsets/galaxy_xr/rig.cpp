// Rig parser of the Galaxy XR (github.com/stearnsbq/questlhsync-galaxy-xr): Meta's layout under a key of its own.
#include <string>

#include "core/rig/camera_list.h"
#include "core/rig/registry.h"
#include "core/rig/rig.h"
#include "core/util/json.h"

namespace {

using lhsync::JVal;

bool Accepts(const JVal &payload) {
  const JVal *kind = payload.get("kind"), *cams = payload.get("GxrCameraCalibration");
  return kind && kind->t == JVal::Str && (kind->s == "galaxy_xr" || kind->s == "galaxy_xr_sensor") && cams &&
         cams->t == JVal::Arr;
}

bool Parse(const JVal &root, lhsync::CameraRig &rig, lhsync::RigTraits &traits, std::string *error) {
  if (!Accepts(root)) {
    if (error) *error = "no GxrCameraCalibration list";
    return false;
  }
  if (!lhsync::ParseCameraList(*root.get("GxrCameraCalibration"), rig, error)) return false;
  traits = lhsync::RigTraits();
  traits.exact_time = root.get("kind")->s == "galaxy_xr_sensor";  // its frame times are the sensor's own
  return true;
}

}  // namespace

extern const lhsync::RigParser kRig_galaxy_xr = {"galaxy_xr", Accepts, Parse};
