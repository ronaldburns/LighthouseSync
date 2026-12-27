// LighthouseSync dashboard: the room in 3D, drawn on the CPU into an image the page shows.
#pragma once
#include <vector>

#include "shapes.h"
#include "swr.h"

namespace lhs::room {

struct Box {
  Vec lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
  void Add(Vec p);
  Vec Mid() const { return (lo + hi) * 0.5f; }
};

// how the room is turned, in degrees around and up, how near it is, and where the middle moved by zooming
struct Turn {
  float yaw = 30, up = 26, zoom = 1;
  Vec off;
};
constexpr float kNearest = 14, kFarthest = 0.6f;
void Limit(Turn &t);
// a step from a to b that gets there smoothly, dt seconds later. False once it's there
bool Ease(Turn &a, const Turn &b, float dt);

// where the eye is and how it sees: at x, y of the picture and how far away
struct Eye {
  Vec at, right, up, fwd;
  float f = 1, cx = 0, cy = 0;  // pixels per metre at a metre away, and the picture's middle
  Vec See(Vec p) const { p = p - at; return {Dot(p, right), Dot(p, up), Dot(p, fwd)}; }  // right, up and away from it
  Vec Put(Vec s) const { return {cx + f * s.x / s.z, cy - f * s.y / s.z, s.z}; }          // seen, on the picture
  Vec Show(Vec p) const { return Put(See(p)); }
};
constexpr float kNear = 0.05f;  // metres. Nothing nearer is drawn
constexpr size_t kBig = 1500000;  // pixels. The floor of a bigger picture is drawn at half the size

// how far the eye is at zoom 1, and where the middle of the room is on the picture
struct Fit {
  float away = 0, x = 0, y = 0;
};
Fit FitBox(const Box &b, const Turn &t, float f, float x0, float y0, float x1, float y1);  // all of b between x0 y0 and x1 y1
float Focal(float w, float h);
Eye Look(const Box &b, const Turn &t, const Fit &fit, float f);
// the turn after zooming by k with the pointer over q: q stays where it is
Turn Zoom(const Box &b, const Turn &t, float k, Vec q);

// cuts a line, as seen by the eye, to the part in front of it. False: there is none
bool Cut(Vec &a, Vec &b);

struct Thing {
  const Mesh *mesh = nullptr;
  Vec at;
  float R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  float least = 0;     // the size it has at least on the picture, in pixels
  bool on = true;      // tracking: else gray and see-through
  bool light = false;  // a base station's light
  // from Draw: where it is on the picture, and how far away
  float x0 = 0, y0 = 0, x1 = 0, y1 = 0, away = 0;
};

struct Scene {
  Box box;
  bool have_area = false;
  Vec area[4];
  std::vector<Thing> things;
};

struct Area {  // pixels, up to x1 and y1
  int x0 = 1 << 30, y0 = 1 << 30, x1 = 0, y1 = 0;
  static Area Of(float x0, float y0, float x1, float y1, int w, int h);  // all pixels it touches, inside w x h
  void Add(const Area &a);
};

// The picture. It only draws what changed: the floor when the view or the room did, a device when it moved
class Picture {
 public:
  // px: pixels of a line that's one wide at 100%
  const swr::Image &Draw(Scene &s, const Eye &e, int w, int h, float px, float corner);
  static std::vector<float> Sizes(const Scene &s, const Eye &e);
  int drawn = 0, floors = 0;  // how many devices and floors were drawn, for the tests

 private:
  struct Sprite {
    const Mesh *mesh = nullptr;
    Vec at;
    float R[9] = {}, scale = 0;
    bool on = false;
    int x = 0, y = 0, w = 0, h = 0;
    std::vector<uint32_t> px;  // premultiplied
  };
  void Floor(const Scene &s, const Eye &e, float px, float corner);
  void FloorInto(swr::Image &img, const Scene &s, const Eye &e, float px, float share);
  void Render(const Thing &t, const Eye &e, float scale, Sprite &out);
  swr::Image img_, floor_, half_;
  std::vector<Sprite> sprites_;
  std::vector<Area> drawn_;  // where something is on the floor
  std::vector<Vec> pos_;
  std::vector<float> lit_, rim_, depth_;
  std::vector<uint32_t> color_;
  Eye eye_;
  Scene was_;
  float px_ = 0;
};

}  // namespace lhs::room
