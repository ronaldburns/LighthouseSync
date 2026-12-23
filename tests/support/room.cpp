#include "room.h"

#include <stdio.h>

#include <algorithm>

namespace room {

namespace {
// x right, y down, z ahead, in the head's axes (x right, y up, z back)
M3 Axes(const Camera &c) {
  const V3 z = Unit(c.look), x = Unit(cross(z, V3{0, 1, 0})), y = cross(z, x);
  M3 R;
  for (int r = 0; r < 3; r++) R.m[r][0] = x[r], R.m[r][1] = y[r], R.m[r][2] = z[r];
  return R;
}

// 4 x 4, row by row
std::string Matrix(const M3 &R, V3 t) {
  std::string s = "[";
  char b[160];
  for (int r = 0; r < 3; r++) {
    snprintf(b, sizeof b, "%.9f,%.9f,%.9f,%.9f,", R.m[r][0], R.m[r][1], R.m[r][2], t[r]);
    s += b;
  }
  return s + "0,0,0,1]";
}

std::string FrameCalibration() {
  std::string cams;
  for (int i = 0; i < 4; i++) {
    const Camera c = CameraOf(kSteamFrame, i);
    const M3 R = Axes(c);
    const bool big = i < 2;
    char b[900];
    snprintf(b, sizeof b,
             "%s{\"width\":%d,\"height\":%d,\"extrinsics\":{\"__units\":\"mm\",\"plus_x\":[%.9f,%.9f,%.9f],"
             "\"plus_z\":[%.9f,%.9f,%.9f],\"position\":[%.3f,%.3f,%.3f]},\"intrinsics\":[{\"cameraModel\":\"kb\",\"fx\":%d,"
             "\"fy\":%d,\"cx\":%d,\"cy\":%d,\"k1\":0.01,\"k2\":-0.004,\"k3\":0.001,\"k4\":0}]}",
             i ? "," : "", c.w, c.h, R.m[0][0], R.m[1][0], R.m[2][0], R.m[0][2], R.m[1][2], R.m[2][2], c.at.x * 1000,
             c.at.y * 1000, c.at.z * 1000, big ? 480 : 300, big ? 480 : 300, big ? 528 : 322, big ? 512 : 238);
    cams += b;
  }
  const std::string same = "{\"plus_x\":[1,0,0],\"plus_z\":[0,0,1],\"position\":[0,0,0]}";
  return "{\"kind\":\"steam_frame\",\"xrservice\":{\"cameras\":[" + cams + "]},\"device_config\":{\"cv\":{\"cad_from_cal\":" +
         same + "},\"head\":" + same + "}}";
}

// Meta's layout, which the Pico 4 Ultra's and the Galaxy XR's apps took over
std::string MetaCalibration(Headset headset) {
  std::string cams;
  for (int i = 0; i < 4; i++) {
    const Camera c = CameraOf(headset, i);
    M3 R = Axes(c);
    V3 at = c.at;
    double f = c.w > 640 ? 480 : 290, cx = c.w / 2. + 2, cy = c.h / 2. - 2;
    char lens[200];
    if (headset == kPico4Ultra) {  // against its IMU (x up, y left, z back), and shifted and scaled by its app
      const M3 imu_from_head = T(M3{{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}});
      R = imu_from_head * R;
      at = imu_from_head * at + V3{-0.02, 0.05, 0.04};
      f *= 1 - 0.0058;
      cy += 1;
    }
    if (headset == kQuestPro || headset == kQuest2)
      snprintf(lens, sizeof lens, "{\"Model\":\"Pinhole\",\"Coefficients\":[%.6f,%.6f,%.6f]}", f, cx, cy);
    else
      snprintf(lens, sizeof lens, "{\"Model\":\"PinholeXY\",\"Coefficients\":[%.6f,%.6f,%.6f,%.6f]}", f, f, cx, cy);
    char b[900];
    snprintf(b, sizeof b,
             "%s{\"Id\":\"%d\",\"SensorType\":\"%s\",\"Shutter\":{\"Type\":\"Global\"},\"ImageSize\":[%d,%d],"
             "\"DeviceFromCamera\":%s,\"Projection\":%s,\"Distortion\":{\"Model\":\"Fisheye62\",\"Coefficients\":"
             "[0.02,-0.01,0.003,0,0,0,0.0003,-0.0002]}}",
             i ? "," : "", i, c.w > 640 ? "OG01A" : headset == kGalaxyXR ? "S5K931" : "OV7251", c.w, c.h, Matrix(R, at).c_str(), lens);
    cams += b;
  }
  if (headset == kGalaxyXR) return "{\"kind\":\"galaxy_xr\",\"GxrCameraCalibration\":[" + cams + "]}";
  if (headset == kPico4Ultra)
    return "{\"kind\":\"pico\",\"Device\":{\"DeviceType\":\"A9210\"},\"PicoCameraCalibration\":[" + cams + "]}";
  return std::string("{\"Device\":{\"DeviceType\":\"") + (headset == kQuestPro ? "Seacliff" : "Hollywood") +
         "\"},\"CameraCalibration\":[" + cams + "]}";
}

// What pico/src/pico.c makes of the headset's own files: against its IMU (x up, y left, z back), which sits off to a side
std::string PicoCalibration() {
  std::string cams;
  const M3 imu_from_head = T(M3{{{0, -1, 0}, {1, 0, 0}, {0, 0, 1}}});
  for (int i = 0; i < 4; i++) {
    const Camera c = CameraOf(kPico4, i);
    char b[900];
    snprintf(b, sizeof b,
             "%s\n {\"id\": %d, \"w\": %d, \"h\": %d, \"model\": \"omni\", \"intrinsics\": [1.6, 702.5, 701.5, 322.25, 238.5], "
             "\"distortion_model\": \"radtan\", \"distortion\": [-0.12, 0.03, 0.0005, -0.0003], \"T_BS\": %s}",
             i ? "," : "", i, c.w, c.h, Matrix(imu_from_head * Axes(c), imu_from_head * c.at + V3{0.013, 0.052, -0.031}).c_str());
    cams += b;
  }
  return "{\"kind\": \"pico\", \"device\": \"PICOA8110\", \"cameras\": [" + cams + "\n]}\n";
}
}  // namespace

Camera CameraOf(Headset headset, int cam) {
  static const V3 look[4] = {{-.45, -.45, -.75}, {.45, -.45, -.75}, {-.55, .5, -.7}, {.55, .5, -.7}};
  const double side = cam % 2 ? .06 : -.06;
  // a Pico's calibration doesn't say where the head is: the driver takes it to be 6 cm behind the middle of the cameras
  if (headset == kPico4) return {look[cam], {side, cam < 2 ? -.02 : .02, -.06}, 640, 480};
  const bool big = cam < 2 && (headset == kSteamFrame || headset == kQuestPro);
  if (headset == kGalaxyXR) return {look[cam], {side, .02, -.04}, 640, 640};
  return {look[cam], {side, .02, -.04}, !big ? 640 : headset == kSteamFrame ? 1056 : 1280, big ? 1024 : 480};
}

Shutter ShutterOf(Headset headset) {
  switch (headset) {
    case kQuestPro: return {0.080, 0.0015, 0.0025, 2, false};  // long, short, long, and a gap
    case kQuest2: return {0.080, 0.0015, 0.0025, 2, true};
    case kPico4: return {1 / 30., 0.004, 0.0015, 1, true};     // the brighter one of each pair
    case kPico4Ultra: return {1 / 30., 0.0015, 0.0005, 1, true};
    case kGalaxyXR: return {1 / 30., 0.0015, 0.0015, 1, true};
    default: return {1 / 30., 0.001, 0, 0, true};
  }
}

std::string Calibration(Headset headset) {
  return headset == kSteamFrame ? FrameCalibration() : headset == kPico4 ? PicoCalibration() : MetaCalibration(headset);
}

void Station::Start(Random &random) {
  R = Facing(p, facing);
  // a rotor is off by up to 30 millionths, and the 60 Hz of 1.0 base stations by more
  period = channel ? RotorPeriod(channel) * (1 + random(-3e-5, 3e-5)) : 1 / 60. * (1 + random(-3e-4, 3e-4));
  phase = random(0, 1);
}

bool Station::Lit(V3 at, double t, double exposure) const {
  const V3 d = T(R) * (at - p);
  const double n = norm(d);
  if (d.z > -0.25 * n) return false;  // behind it
  const double azimuth = std::atan2(d.x, -d.z), elevation = std::asin(d.y / n);
  if (std::fabs(elevation) > 55 / kDeg) return false;
  const auto turned = [&](double angle) { return std::fmod((t - 900) / period + phase - angle / (2 * kPi) + 1000, 1.0); };
  // a 1.0 base station flashes its whole field of view and sweeps it for a good part of each turn
  if (!channel) return turned(0) < 0.4;
  // a 2.0 one has two flat beams, tilted 30 degrees each way
  const double lean = std::asin(std::clamp(std::tan(elevation) * std::tan(30 / kDeg), -1., 1.));
  return turned(azimuth + lean + kPi / 3) < exposure / period || turned(azimuth - lean - kPi / 3) < exposure / period;
}

Raw InSpace(const std::vector<Station> &stations, const Space &space) {
  Raw raw;
  for (const Station &s : stations) raw[s.serial] = {space(s.p), space(s.R)};
  return raw;
}

std::map<std::string, int> Channels(const std::vector<Station> &stations) {
  std::map<std::string, int> channels;
  for (const Station &s : stations) channels[s.serial] = s.channel;
  return channels;
}

Walk::Walk(Random &random, V3 middle, V3 reach) : middle_(middle), reach_(reach) {
  for (Wave *w : {&yaw_, &pitch_, &x_, &y_, &z_})
    for (int i = 0; i < 5; i++) {
      w->size[i] = random(.5, 1);
      w->speed[i] = random(.05, .6);
      w->phase[i] = random(0, 2 * kPi);
    }
}

double Walk::Sum(const Wave &w, double t) const {  // -1 to 1; slower waves are bigger
  double sum = 0, most = 0;
  for (int i = 0; i < 5; i++) {
    const double size = w.size[i] / (1 + 3 * w.speed[i]);
    sum += size * std::sin(w.speed[i] * t + w.phase[i]);
    most += size;
  }
  return sum / most;
}

Pose Walk::At(double t) const {
  return {Ry(4.5 * Sum(yaw_, t)) * Rx(-0.12 + 0.6 * Sum(pitch_, t)),
          middle_ + V3{reach_.x * Sum(x_, t), reach_.y * Sum(y_, t), reach_.z * Sum(z_, t)}};
}

Picture::Picture(const Optics &optics, int cam, const Pose &head, Random &random) : optics_(optics), random_(random), cam_(cam) {
  M3 R;
  V3 t;
  optics.Pose(cam, R, t);
  R_ = head.R * R;
  eye_ = head.p + head.R * t;
}

bool Picture::Add(V3 at, int pixels, int brightness) {
  double x, y;
  if (count_ >= 48 || !optics_.Pixel(cam_, T(R_) * (at - eye_), x, y)) return false;
  x10_ = (int)std::lround((x + .5 + random_(-.3, .3)) * 10);
  y10_ = (int)std::lround((y + .5 + random_(-.3, .3)) * 10);
  if (x10_ < 0 || y10_ < 0) return false;
  char b[64];
  snprintf(b, sizeof b, " %d %d %d %d", x10_, y10_, pixels, brightness);
  spots_ += b;
  count_++;
  return true;
}

std::string Picture::Line(unsigned number, double t) const {
  char b[96];
  snprintf(b, sizeof b, "F %d %u %lld 20 %d", cam_, number, (long long)std::llround((t - kHeadsetClock) * 1e6), count_);
  return b + spots_;
}

std::string Picture::Skipped(unsigned number, double t) const {
  char b[96];
  snprintf(b, sizeof b, "F %d %u %lld 60 -1", cam_, number, (long long)std::llround((t - kHeadsetClock) * 1e6));
  return b;
}

}  // namespace room
