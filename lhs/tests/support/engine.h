// LHSync's engine and camera model, the way the tests use them.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "core/engine/engine_core.h"
#include "core/link/protocol.h"
#include "core/math/linalg.h"
#include "core/rig/rig.h"

using namespace lhsync;

constexpr double kExpoDefault = kPoseDelayDefault;

// A headset's cameras, from what its software sends
class Optics {
 public:
  bool Load(const std::string &calibration, std::string *error) { return ParseRig(calibration, rig_, traits_, error, &parser_); }
  bool Ray(int cam, double x, double y, V3 &o, V3 &d) const { return rig_.Ray(cam, x, y, o, d); }
  bool Pose(int cam, M3 &R, V3 &t) const { return rig_.Pose(cam, R, t); }
  // where a direction from the camera lands on its picture; false off it
  bool Pixel(int cam, V3 d, double &x, double &y) const { return rig_.Pixel(cam, d * (1 / norm(d)), x, y); }
  const std::string &parser() const { return parser_; }  // the headset module that read it
  const CameraRig &rig() const { return rig_; }

 private:
  CameraRig rig_;
  RigTraits traits_;
  std::string parser_;
};

struct SyncConfig {
  std::string dir;
};

// The engine by itself, without the service around it
class Sync {
 public:
  using LogFn = std::function<void(const std::string &)>;
  Sync(const SyncConfig &config, LogFn log) {
    CoreConfig c;
    c.dir = config.dir;
    core_ = std::make_unique<EngineCore>(c, [log](const char *code, std::vector<Field> fields) { log(FormatEvent({0, code, std::move(fields)})); });
  }
  bool SetCalibration(const std::string &json, std::string *error) { return core_->SetCalibration(json, error); }
  void SetChannels(const std::map<std::string, int> &channels) { core_->SetChannels(channels); }
  void SetStationsRaw(const std::map<std::string, std::pair<V3, M3>> &raw, bool held = false) { core_->SetStationsRaw(raw, held); }
  void OnHmdPose(double t, const Quat &q, V3 p) { core_->OnHmdPose(t, q, p); }
  void SetGravity(const M3 &tilt) { core_->SetGravity(true, tilt); }
  void OnBodyPose(int device, double t, V3 raw) { core_->OnBodyPose(device, t, raw); }
  void OnPing(double sent, double received, double headset) { core_->OnPing(sent, received, headset); }
  void OnLine(double pc, const char *line) {
    CameraFrame f;
    if (ParseFrame(line, f)) core_->OnCameraFrame(pc, f);
  }
  Transform Tick(double now) { return last_ = core_->Tick(now); }
  const Transform &last() const { return last_; }
  std::string Spots() {
    const SpotCounts s = core_->spots();
    return Fmt("%ld bright spots: %ld used, %ld while still, %ld while turning fast, %ld lamps, %ld dim, %ld other", s.seen, s.used, s.still, s.fast,
               s.big, s.dim, s.other);
  }

 private:
  std::unique_ptr<EngineCore> core_;
  Transform last_;
};
