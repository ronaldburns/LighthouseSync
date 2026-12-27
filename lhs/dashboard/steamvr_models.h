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
  void Stop(vr::IVRRenderModels *rm);  // before SteamVR goes, or with null after it

 private:
  struct Part {
    std::string name;
    float m[12];
  };
  bool Step(vr::IVRRenderModels *rm);  // false: done
  std::string name_;
  double since_ = 0;
  std::vector<Part> parts_;
  size_t next_ = 0;
  vr::RenderModel_t *model_ = nullptr;
  std::map<int, bool> textures_;  // whether it could be used
  room::MeshMaker made_;
  std::future<room::MeshPtr> done_;  // the last step takes some milliseconds, so not on the page's thread
};

}  // namespace lhs
