// LighthouseSync dashboard: the models SteamVR and its drivers have of their devices.
#pragma once
#include <future>
#include <map>
#include <string>
#include <vector>

#include "openvr.h"
#include "shapes.h"

namespace lhs {

class SteamVrModels {
 public:
  using Shapes = std::map<std::string, room::MeshPtr>;
  // Call it often: it does one small step at a time and never waits for SteamVR. Puts the models called names into shapes,
  // or null for one SteamVR doesn't have
  void Load(vr::IVRRenderModels *rm, const std::vector<std::string> &names, double now, Shapes &shapes);
  void Stop(vr::IVRRenderModels *rm);  // before SteamVR goes. With the next one, what's missing is looked for again

 private:
  struct Part {
    std::string name;
    float m[12];
  };
  bool Step(vr::IVRRenderModels *rm);  // false: done
  void Drop(vr::IVRRenderModels *rm);  // the one it's loading
  std::string name_;
  double last_ = 0, spent_ = 0;          // seconds: the last call, and how long this one has been loading
  std::map<std::string, double> missed_;  // when SteamVR didn't have it
  std::vector<Part> parts_;
  size_t next_ = 0;
  vr::RenderModel_t *model_ = nullptr;
  std::map<int, bool> textures_;  // whether it could be used
  room::MeshMaker made_;
  std::future<room::MeshPtr> done_;  // the last step takes some milliseconds, so not on the page's thread
};

}  // namespace lhs
