// LighthouseSync dashboard: the 3D models of the devices. SteamVR's own ones, from SteamVR (steamvr_models.h) or from its
// files (model_files.h), and plain ones for when there's none.
#pragma once
#include <math.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

#include "swr.h"

namespace lhs::room {

struct Vec {
  float x = 0, y = 0, z = 0;
};
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Len(Vec a) { return sqrtf(Dot(a, a)); }
inline Vec Unit(Vec a) { float n = Len(a); return n > 1e-9f ? a * (1 / n) : a; }

struct Vertex {
  Vec p, n;           // metres, as the device's pose has them
  float u = -1, v = -1;  // in the skin, from its top left. u < 0: only the colour
  uint32_t c = 0xFFFFFFFFu;
};

struct Mesh {
  std::vector<Vertex> v;
  std::vector<uint32_t> idx;     // three a triangle
  swr::Image skin;               // the texture
  Vec lo, hi;
  float size = 0;          // across
  std::vector<Vec> outer;  // some of its outermost corners, for how much of the picture it covers
  std::shared_ptr<const Mesh> small;  // with fewer triangles, for when it's small on the picture. Its skin is this one's
  int Triangles() const { return (int)idx.size() / 3; }
};
using MeshPtr = std::shared_ptr<const Mesh>;

// puts a model together from its parts
class MeshMaker {
 public:
  // The first texture is the skin, the parts with another one get its colours on their corners. rgba: rows from the top
  void Texture(int id, const uint8_t *rgba, int w, int h);
  // m: where the part goes, 3 rows of 4, or null. texture: an id given to Texture, or -1
  void Add(const std::vector<Vertex> &v, const std::vector<uint32_t> &idx, const float *m, int texture);
  // null when there's nothing in it. A model with more triangles than `most` is thinned out
  MeshPtr Done(int most = 20000);

 private:
  Mesh mesh_;
  int skin_ = -1;
  std::vector<std::pair<int, swr::Image>> other_;
};

// lo, hi, size and outer
void Measure(Mesh &m);

// a part of a controller that isn't one of its own: SteamVR's battery sign and the lamp
bool SkipPart(const std::string &name);

// Fewer triangles: the corners in each cell of a grid become one
Mesh Thin(const Mesh &m, float cell);

enum PlainShape { kPlainHeadset, kPlainStation, kPlainController, kPlainTracker };
MeshPtr Plain(PlainShape s);

}  // namespace lhs::room
