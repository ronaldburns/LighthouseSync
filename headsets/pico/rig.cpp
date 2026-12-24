// Rig parser of the Pico 4, 4 Pro and 4 Enterprise. By UbootVRC (github.com/UbootVRC/QuestLHSync).
//
// The headset part sends {"kind": "pico", "device": ..., "cameras": [{"id", "w", "h", "intrinsics": [xi, fu, fv, pu, pv],
// "distortion": [k1, k2, p1, p2], "T_BS": IMU <- camera, 4 x 4 row by row}]} from the factory calibration
// (/mnt/vendor/persist/pvr/mav0/cam<i>/sensor.yaml, Kalibr's omni-radtan).
#include <cmath>
#include <string>
#include <vector>

#include "core/rig/registry.h"
#include "core/rig/rig.h"
#include "core/util/json.h"

namespace {

using lhsync::JVal;
using lhsync::M3;
using lhsync::V3;

// The cameras are given against the headset's IMU, not against the head SteamVR's poses are of, and the headset does not
// store that transform. It is taken from the cameras' layout: the two pairs mirror each other across the IMU's y (the
// left-right axis), they face its -z (forward), and the pair looking out sits above the pair looking down (+x is up). The
// head is between the eyes, kEyeDepth behind the cameras and level with their middle.
constexpr double kEyeDepth = 0.06;  // m
constexpr M3 kHeadFromImu{{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}};

bool Accepts(const JVal &payload) {
  const JVal *kind = payload.get("kind"), *cams = payload.get("cameras");
  return kind && kind->t == JVal::Str && kind->s == "pico" && cams && cams->t == JVal::Arr;
}

bool Parse(const JVal &root, lhsync::CameraRig &rig, lhsync::RigTraits &traits, std::string *error) {
  if (!Accepts(root)) {
    if (error) *error = "not a Pico calibration (no cameras)";
    return false;
  }
  rig = lhsync::CameraRig();
  std::vector<V3> at;
  std::vector<int> ids;
  for (const JVal &c : root.get("cameras")->a) {
    const JVal *id = c.get("id"), *w = c.get("w"), *h = c.get("h"), *in = c.get("intrinsics"), *di = c.get("distortion"),
               *pose = c.get("T_BS");
    if (!id || !w || !h || !in || !di || !pose) continue;
    const int i = (int)id->num(-1);
    const std::vector<double> f = in->nums(), d = di->nums(), T = pose->nums();
    if (i < 0 || i >= lhsync::kMaxCam || !(w->num() > 0) || !(h->num() > 0) || f.size() != 5 || d.size() != 4 || T.size() != 16) continue;
    double sum = 0;
    for (const auto &v : {f, d, T})
      for (double x : v) sum += x;
    if (!std::isfinite(sum) || !(f[1] > 0) || !(f[2] > 0)) continue;
    lhsync::RigCamera &k = rig.cams[i];
    k.w = (int)w->num();
    k.h = (int)h->num();
    k.lens.model = lhsync::LensModel::Omni;
    k.lens.fx = f[1], k.lens.fy = f[2], k.lens.cx = f[3], k.lens.cy = f[4];
    k.lens.k[0] = d[0], k.lens.k[1] = d[1], k.lens.k[2] = f[0];
    k.lens.p[0] = d[2], k.lens.p[1] = d[3];
    M3 R;
    for (int r = 0; r < 3; r++)
      for (int q = 0; q < 3; q++) R.m[r][q] = T[r * 4 + q];
    k.R = kHeadFromImu * R;
    k.valid = true;
    at.push_back({T[3], T[7], T[11]});
    ids.push_back(i);
  }
  if (ids.empty()) {
    if (error) *error = "no usable camera in the Pico calibration";
    return false;
  }
  V3 head;  // in the IMU's axes
  for (V3 p : at) head += p * (1.0 / at.size());
  head += V3{0, 0, kEyeDepth};
  for (size_t n = 0; n < ids.size(); n++) rig.cams[ids[n]].t = kHeadFromImu * (at[n] - head);
  const JVal *device = root.get("device");
  rig.codename = device && device->t == JVal::Str ? device->s : "";
  traits = lhsync::RigTraits();
  return true;
}

}  // namespace

extern const lhsync::RigParser kRig_pico = {"pico", Accepts, Parse};
