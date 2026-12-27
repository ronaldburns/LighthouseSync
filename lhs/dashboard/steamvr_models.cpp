#include "steamvr_models.h"

#include <string.h>

#include <algorithm>

namespace lhs {

namespace {
const double kPatience = 30, kAgain = 300;  // seconds for one model, and until one that's missing is tried again
}

void SteamVrModels::Load(vr::IVRRenderModels *rm, const std::vector<std::string> &names, double now, Shapes &shapes) {
  if (!rm) return;
  if (name_.empty()) {
    for (const std::string &n : names) {
      auto got = shapes.find(n);
      auto missed = missed_.find(n);
      if (got != shapes.end() && (got->second || (missed != missed_.end() && now - missed->second < kAgain))) continue;
      name_ = n;
      break;
    }
    if (name_.empty()) return;
    const std::string &name = name_;
    last_ = now, spent_ = 0;
    parts_.clear(), textures_.clear(), next_ = 0;
    made_ = room::MeshMaker();
    char b[1024];
    const uint32_t n = rm->GetComponentCount(name.c_str());
    for (uint32_t i = 0; i < n; i++) {
      Part p;
      if (!rm->GetComponentName(name.c_str(), i, b, sizeof b)) continue;
      const std::string part = b;
      if (room::SkipPart(part) || !rm->GetComponentRenderModelName(name.c_str(), part.c_str(), b, sizeof b)) continue;
      p.name = b;
      vr::VRControllerState_t rest{};
      vr::RenderModel_ControllerMode_State_t mode{};
      vr::RenderModel_ComponentState_t st{};
      if (!rm->GetComponentState(name.c_str(), part.c_str(), &rest, &mode, &st) || !(st.uProperties & vr::VRComponentProperty_IsVisible)) continue;
      memcpy(p.m, st.mTrackingToComponentRenderModel.m, sizeof p.m);
      parts_.push_back(p);
    }
    if (parts_.empty()) parts_.push_back({name, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}});
    return;
  }
  spent_ += std::min(now - last_, 0.25);  // not the time the page was away
  last_ = now;
  auto finish = [&](room::MeshPtr m) {
    if (!m) missed_[name_] = now;
    shapes[name_] = m;
    Drop(rm);
  };
  if (done_.valid()) {
    if (done_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) finish(done_.get());
  } else if (spent_ > kPatience) {
    finish(nullptr);
  } else if (!Step(rm)) {
    done_ = std::async(std::launch::async, [made = std::move(made_)]() mutable { return made.Done(); });
  }
}

bool SteamVrModels::Step(vr::IVRRenderModels *rm) {
  if (next_ >= parts_.size()) return false;
  const Part &p = parts_[next_];
  if (!model_) {
    const auto e = rm->LoadRenderModel_Async(p.name.c_str(), &model_);
    if (e == vr::VRRenderModelError_Loading) { model_ = nullptr; return true; }
    if (e != vr::VRRenderModelError_None || !model_) { model_ = nullptr; next_++; return true; }
  }
  const int id = model_->diffuseTextureId;
  if (id >= 0 && !textures_.count(id)) {
    vr::RenderModel_TextureMap_t *t = nullptr;
    const auto e = rm->LoadTexture_Async(id, &t);
    if (e == vr::VRRenderModelError_Loading) return true;
    const bool ok = e == vr::VRRenderModelError_None && t && t->format == vr::VRRenderModelTextureFormat_RGBA8_SRGB;
    if (ok) made_.Texture(id, t->rubTextureMapData, t->unWidth, t->unHeight);
    if (t) rm->FreeTexture(t);
    textures_[id] = ok;
    return true;
  }
  const bool skin = id >= 0 && textures_[id];
  std::vector<room::Vertex> v(model_->unVertexCount);
  for (uint32_t i = 0; i < model_->unVertexCount; i++) {
    const vr::RenderModel_Vertex_t &q = model_->rVertexData[i];
    v[i].p = {q.vPosition.v[0], q.vPosition.v[1], q.vPosition.v[2]};
    v[i].n = {q.vNormal.v[0], q.vNormal.v[1], q.vNormal.v[2]};
    v[i].u = q.rfTextureCoord[0], v[i].v = q.rfTextureCoord[1];
    v[i].c = 0xFF808080u;
  }
  std::vector<uint32_t> idx(model_->rIndexData, model_->rIndexData + (size_t)model_->unTriangleCount * 3);
  made_.Add(v, idx, p.m, skin ? id : -1);
  rm->FreeRenderModel(model_);
  model_ = nullptr;
  next_++;
  return next_ < parts_.size();
}

void SteamVrModels::Stop(vr::IVRRenderModels *rm) {
  Drop(rm);
  missed_.clear();
}

void SteamVrModels::Drop(vr::IVRRenderModels *rm) {
  if (model_ && rm) rm->FreeRenderModel(model_);
  model_ = nullptr;
  done_ = {};
  name_.clear();
}

}  // namespace lhs
