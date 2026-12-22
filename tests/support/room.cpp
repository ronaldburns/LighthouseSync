#include "room.h"

#include <stdio.h>

#include <algorithm>

namespace room {

std::string Calibration() {
  const V3 look[4] = {{-.45, -.45, -.75}, {.45, -.45, -.75}, {-.55, .5, -.7}, {.55, .5, -.7}};
  std::string cams;
  for (int i = 0; i < 4; i++) {
    const V3 z = Unit(look[i]), x = Unit(cross(z, V3{0, 1, 0}));
    const bool big = i < 2;
    char b[900];
    snprintf(b, sizeof b,
             "%s{\"width\":%d,\"height\":%d,\"extrinsics\":{\"__units\":\"mm\",\"plus_x\":[%.9f,%.9f,%.9f],"
             "\"plus_z\":[%.9f,%.9f,%.9f],\"position\":[%d,20,-40]},\"intrinsics\":[{\"cameraModel\":\"kb\",\"fx\":%d,"
             "\"fy\":%d,\"cx\":%d,\"cy\":%d,\"k1\":0.01,\"k2\":-0.004,\"k3\":0.001,\"k4\":0}]}",
             i ? "," : "", big ? 1056 : 640, big ? 1024 : 480, x.x, x.y, x.z, z.x, z.y, z.z, i % 2 ? 60 : -60,
             big ? 480 : 300, big ? 480 : 300, big ? 528 : 322, big ? 512 : 238);
    cams += b;
  }
  const std::string same = "{\"plus_x\":[1,0,0],\"plus_z\":[0,0,1],\"position\":[0,0,0]}";
  return "{\"kind\":\"steam_frame\",\"xrservice\":{\"cameras\":[" + cams + "]},\"device_config\":{\"cv\":{\"cad_from_cal\":" +
         same + "},\"head\":" + same + "}}";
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

}  // namespace room
