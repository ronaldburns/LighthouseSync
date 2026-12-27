// The Tracking view's room in 3D: where things are in the picture, SteamVR's models, and the pointer.
#include <math.h>

#include <algorithm>
#include <map>

#include "imgui.h"
#include "imgui_internal.h"
#include "lhs/dashboard/room3d.h"
#include "lhs/dashboard/steamvr_models.h"
#include "lhs/dashboard/ui.h"
#include "support/test.h"

using namespace lhs;
using namespace lhs::room;
using test::Check;

namespace {

bool Close(float a, float b, float by = 0.01f) { return fabsf(a - b) < by; }
bool Close(Vec a, Vec b, float by = 0.001f) { return Len(a - b) < by; }

Box TheRoom() { return {{-2, 0, -1.5f}, {2, 2.4f, 1.5f}}; }

void Projection() {
  const Box b = TheRoom();
  const Fit fit{8, 300, 200};
  Eye e = Look(b, {0, 0}, fit, 500);
  Check(Close(e.Show(b.Mid()), {300, 200, 8}), "the middle of the room is in the middle, 8 m away");
  Check(Close(e.Show(b.Mid() + Vec{1, 0, 0}), {362.5f, 200, 8}), "a metre to the right is 500 / 8 pixels to the right");
  Check(Close(e.Show(b.Mid() + Vec{0, 1, 0}), {300, 137.5f, 8}), "a metre up is as many pixels up");
  Check(Close(e.Show(b.Mid() + Vec{1, 0, 3}), {400, 200, 5}), "the same 3 m nearer is bigger");
  e = Look(b, {0, 90}, fit, 500);
  Check(Close(e.Show(b.Mid() + Vec{1, 0, 0}), {362.5f, 200, 8}, 0.01f) && Close(e.Show(b.Mid() + Vec{0, 0, -1}), {300, 137.5f, 8}, 0.01f),
        "from above the right is on the right and forward is up");
  e = Look(b, {90, 0}, fit, 500);
  Check(Close(e.at, b.Mid() + Vec{8, 0, 0}) && Close(e.Show(b.Mid() + Vec{0, 0, -1}), {362.5f, 200, 8}, 0.01f), "turned by 90 degrees the eye is on the right of the room");
  e = Look(b, {37, 21, 2}, fit, 500);
  Check(Close(Len(e.at - b.Mid()), 4) && Close(Dot(e.right, e.up), 0) && Close(Dot(e.right, e.fwd), 0) && Close(Len(e.up), 1), "at twice the zoom it's half as far away");
}

void Clipping() {
  Vec a{1, 2, 3}, b{0, 0, 1};
  Check(Cut(a, b) && Close(a, {1, 2, 3}) && Close(b, {0, 0, 1}), "a line in front of the eye stays");
  a = {1, 0, 2}, b = {-1, 0, -2};
  Check(Cut(a, b) && Close(a, {1, 0, 2}) && Close(b, {kNear / 2, 0, kNear}), "one that goes behind it ends in front of it");
  a = {-1, 0, -2}, b = {1, 0, 2};
  Check(Cut(a, b) && Close(b, {1, 0, 2}) && Close(a, {kNear / 2, 0, kNear}), "the same the other way around");
  a = {1, 1, -1}, b = {2, 2, 0};
  Check(!Cut(a, b), "one behind the eye is gone");

  // the eye right between the devices, at every angle: nothing outside the picture is written, which would crash
  Scene s;
  s.box = TheRoom();
  s.have_area = true;
  s.area[0] = {-1.5f, 0, -1}, s.area[1] = {1.5f, 0, -1}, s.area[2] = {1.5f, 0, 1}, s.area[3] = {-1.5f, 0, 1};
  for (int i = 0; i < 9; i++) {
    Thing t;
    t.mesh = Plain((PlainShape)(i % 4)).get();
    t.at = {-1.f + (i % 3), 0.2f + 0.9f * (i / 3), 0.4f * (i % 2)};
    t.least = 30, t.light = i % 4 == kPlainStation;
    s.things.push_back(t);
  }
  Picture p;
  int inside = 0;
  for (int yaw = 0; yaw < 360; yaw += 24)
    for (int up = 0; up <= 90; up += 15) {
      Turn t{(float)yaw, (float)up, kNearest};
      p.Draw(s, Look(s.box, t, {6, 60, 45}, 150), 121, 90, 1, 10);
      for (const Thing &q : s.things) inside += q.x0 >= 0 && q.y0 >= 0 && q.x1 <= 121 && q.y1 <= 90;
    }
  Check(inside == 15 * 7 * 9, "close up, the devices stay inside the picture (%d)", inside);
}

void Angles() {
  Turn t{10, 130, 100};
  Limit(t);
  Check(t.up == 90 && t.zoom == kNearest, "not over the top, and not nearer than %g times", kNearest);
  t = {10, -20, 0.01f};
  Limit(t);
  Check(t.up == 0 && t.zoom == kFarthest && t.yaw == 10, "not below the floor, and not too far away");

  Turn a{0, 0}, b{0, 90};
  float last = 0;
  bool on = true;
  int n = 0;
  for (; on && n < 200; n++) {
    on = Ease(a, b, 1 / 60.f);
    if (a.up < last || a.up > 90) break;
    last = a.up;
  }
  Check(!on && a.up == 90 && n > 10 && n < 60, "a turn goes one way, stops exactly, and takes under a second (%d frames)", n);

  const Box r = TheRoom();
  const Fit fit = FitBox(r, Turn(), 700, 30, 30, 570, 420);
  const Vec q{0.4f, 0.1f, 0.6f};
  Turn z{25, 30};
  const Vec before = Look(r, z, fit, 700).Show(q);
  for (int i = 0; i < 8; i++) z = Zoom(r, z, 1.2f, q);
  const Vec after = Look(r, z, fit, 700).Show(q);
  Check(Close(before.x, after.x, 0.5f) && Close(before.y, after.y, 0.5f) && Close(before.z / after.z, z.zoom, 0.05f), "zooming in, what's under the pointer stays there");
  for (int i = 0; i < 12; i++) z = Zoom(r, z, 1 / 1.2f, {1, 1, 1});
  Check(Len(z.off) == 0, "zooming out goes back to the middle of the room");
}

void InFrame() {
  const float sizes[][2] = {{585, 652}, {250, 413}, {1326, 972}, {737, 846}, {900, 330}};
  const Box boxes[] = {TheRoom(), {{-1.5f, 0, -1.5f}, {1.5f, 2.2f, 1.5f}}, {{-6, -0.3f, -1}, {1, 3, 7}}, {{0, 0, 0}, {0.5f, 2.2f, 9}}};
  int out = 0, loose = 0;
  for (auto &s : sizes)
    for (const Box &b : boxes)
      for (Turn t : {Turn(), Turn{0, 90}, Turn{0, 0}, Turn{-140, 60}, Turn{75, 8, 3}}) {
        const float x0 = 34, y0 = 50, x1 = s[0] - 34, y1 = s[1] - 48;
        Turn whole = t;
        whole.zoom = 1;
        const Eye e = Look(b, whole, FitBox(b, t, Focal(s[0], s[1]), x0, y0, x1, y1), Focal(s[0], s[1]));
        float l = 1e9f, r = -1e9f, u = 1e9f, d = -1e9f;
        for (int i = 0; i < 8; i++) {
          const Vec p = e.Show({i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z});
          l = std::min(l, p.x), r = std::max(r, p.x), u = std::min(u, p.y), d = std::max(d, p.y);
        }
        out += l < x0 - 0.5f || r > x1 + 0.5f || u < y0 - 0.5f || d > y1 + 0.5f;
        loose += r - l < x1 - x0 - 1 && d - u < y1 - y0 - 1;
      }
  Check(out == 0, "the whole room is in the picture, in each size and turned any way (%d aren't)", out);
  Check(loose == 0, "and fills it one way (%d don't)", loose);
}

// ---------------------------------------------------------------- models

Mesh Ball(int n, float r) {  // closed, with a seam in its skin like SteamVR's models have
  Mesh m;
  for (int j = 0; j <= n; j++)
    for (int i = 0; i <= n * 2; i++) {
      const float a = 3.14159265f * (i % (n * 2)) / n, b = 3.14159265f * j / n;
      Vertex v;
      v.n = {j % n ? sinf(b) * cosf(a) : 0.f, cosf(b), j % n ? sinf(b) * sinf(a) : 0.f};
      v.p = v.n * r;
      v.u = i / (n * 2.f), v.v = j / (float)n;
      m.v.push_back(v);
    }
  for (int j = 0; j < n; j++)
    for (int i = 0; i < n * 2; i++) {
      const uint32_t a = j * (n * 2 + 1) + i, b = a + 1, c = a + n * 2 + 1, d = c + 1;
      if (j) m.idx.insert(m.idx.end(), {a, b, d});
      if (j + 1 < n) m.idx.insert(m.idx.end(), {a, d, c});
    }
  m.lo = {-r, -r, -r}, m.hi = {r, r, r}, m.size = r * 2;
  return m;
}

int OpenEdges(const Mesh &m) {  // edges of an odd number of triangles: where one could look inside
  auto key = [&](uint32_t i) { return std::make_tuple(lroundf(m.v[i].p.x * 1e6f), lroundf(m.v[i].p.y * 1e6f), lroundf(m.v[i].p.z * 1e6f)); };
  std::map<std::pair<decltype(key(0)), decltype(key(0))>, int> n;
  for (size_t i = 0; i < m.idx.size(); i += 3)
    for (int k = 0; k < 3; k++) {
      auto a = key(m.idx[i + k]), b = key(m.idx[i + (k + 1) % 3]);
      n[{std::min(a, b), std::max(a, b)}]++;
    }
  return (int)std::count_if(n.begin(), n.end(), [](auto &e) { return e.second % 2; });
}

void Thinning() {
  const Mesh ball = Ball(80, 0.05f);
  Check(OpenEdges(ball) == 0, "the ball is closed to begin with, with %d triangles", ball.Triangles());
  for (float cell : {0.004f, 0.01f, 0.02f}) {
    const Mesh m = Thin(ball, cell);
    Check(m.Triangles() > 20 && m.Triangles() < ball.Triangles() / 4, "%g mm cells: %d triangles", cell * 1000, m.Triangles());
    Check(OpenEdges(m) == 0, "still closed");
    Check(Len(m.lo - ball.lo) < cell * 1.8f && Len(m.hi - ball.hi) < cell * 1.8f, "about as big as before");
    float in = 0;
    for (const Vertex &v : m.v) in = std::max(in, 1 - Dot(v.n, Unit(v.p)));
    Check(in < 0.2f, "its sides still face out (%.2f)", in);
  }
  std::vector<uint8_t> px(64 * 64 * 4, 200);
  MeshMaker made;
  made.Texture(3, px.data(), 64, 64);
  made.Add(ball.v, ball.idx, nullptr, 3);
  const MeshPtr whole = made.Done(100000);
  Check(whole && whole->Triangles() == ball.Triangles() && whole->skin.size() == 3 && whole->texels > 0, "a model under the limit is left alone, with its skin in %zu sizes", whole->skin.size());
  MeshMaker again;
  again.Texture(3, px.data(), 64, 64);
  again.Add(ball.v, ball.idx, nullptr, 3);
  const MeshPtr few = again.Done(6000);
  Check(few && few->Triangles() <= 6000 && few->Triangles() > 3600 && few->skin.size() == 3, "one over it is thinned out to %d of 6000", few->Triangles());
  Check(few->small && few->small->Triangles() <= 3600 && few->small->Triangles() > 1200 && OpenEdges(*few->small) == 0, "and has one for when it's far away, with %d", few->small->Triangles());
  Check(!MeshMaker().Done(), "nothing gives no model");
}

void ThinTextures() {
  for (auto size : {std::pair<int, int>{2048, 1}, {1, 2048}, {4096, 2}, {3, 1500}, {700, 699}}) {
    const auto [w, h] = size;
    std::vector<uint8_t> px((size_t)w * h * 4, 20);
    px.resize(px.size() + 4096 * 64, 250);  // what a read outside of it would find
    MeshMaker made;
    const Mesh ball = Ball(4, 0.1f);
    made.Texture(1, px.data(), w, h);
    made.Add(ball.v, ball.idx, nullptr, 1);
    const MeshPtr m = made.Done();
    int wrong = 0;
    for (const swr::Image &s : m->skin)
      for (uint32_t c : s.px) wrong += c != 0xFF141414u;
    Check(!m->skin.empty() && !wrong && m->skin[0].w >= 1 && m->skin[0].h >= 1, "a skin of %d x %d becomes %d x %d, with nothing from outside it", w, h, m->skin[0].w, m->skin[0].h);
  }
}

uint32_t Middle(const swr::Image &i, const Thing &t) { return i.px[(size_t)((t.y0 + t.y1) / 2) * i.w + (size_t)((t.x0 + t.x1) / 2)]; }
int R(uint32_t c) { return c & 255; }
int B(uint32_t c) { return c >> 16 & 255; }

void Depth() {
  Mesh red = Ball(16, 0.1f), blue = red;
  for (Vertex &v : red.v) v.u = -1, v.c = 0xFF2020E0u;
  for (Vertex &v : blue.v) v.u = -1, v.c = 0xFFE02020u;
  Scene s;
  s.box = TheRoom();
  Thing a, b;
  a.mesh = &red, b.mesh = &blue, a.least = b.least = 40;
  const Vec mid = s.box.Mid();
  const Eye e = Look(s.box, {0, 0}, {6, 150, 100}, 300);
  for (bool turned : {false, true}) {
    a.at = mid + Vec{0, 0, turned ? -1.f : 1.f}, b.at = mid;
    for (bool first : {false, true}) {
      s.things = first ? std::vector<Thing>{a, b} : std::vector<Thing>{b, a};
      Picture p;
      const uint32_t c = Middle(p.Draw(s, e, 300, 200, 1, 10), s.things[0]);
      Check(turned ? B(c) > R(c) + 40 : R(c) > B(c) + 40, "the %s ball in front covers the other one, %s in the list", turned ? "blue" : "red", first ? "first" : "last");
    }
  }
  s.things = {a, b};
  s.things[0].at = mid + Vec{-1, 0, 2}, s.things[1].at = mid + Vec{1, 0, -2};
  Picture p;
  p.Draw(s, e, 300, 200, 1, 10);
  const Thing &n = s.things[0], &f = s.things[1];
  Check(n.x1 - n.x0 > f.x1 - f.x0 && f.x1 - f.x0 >= 30, "the nearer one is bigger, %g to %g pixels", n.x1 - n.x0, f.x1 - f.x0);
  Check(n.x1 < f.x0 && n.away < f.away, "and on its side of the picture");

  // one model with two balls in it: its own depth, not the order of its triangles
  for (bool swap : {false, true}) {
    Mesh both = swap ? blue : red;
    const Mesh &other = swap ? red : blue;
    const uint32_t first = (uint32_t)both.v.size();
    for (Vertex &v : both.v) v.p.z += swap ? -0.05f : 0.05f;
    for (Vertex v : other.v) v.p.z += swap ? 0.05f : -0.05f, both.v.push_back(v);
    for (uint32_t i : other.idx) both.idx.push_back(first + i);
    Thing t;
    t.mesh = &both, t.at = mid, t.least = 40;
    s.things = {t};
    Picture q;
    const uint32_t c = Middle(q.Draw(s, e, 300, 200, 1, 10), s.things[0]);
    Check(R(c) > B(c) + 40, "within a model the nearer side is seen");
  }

  s.things = {a};
  s.things[0].at = mid;
  Picture lost;
  s.things[0].on = false;
  const uint32_t c = Middle(lost.Draw(s, e, 300, 200, 1, 10), s.things[0]);
  Check(abs(R(c) - B(c)) < 25, "a device that isn't tracking is gray");

  Picture still;
  s.things = {a, b};
  still.Draw(s, e, 300, 200, 1, 10);
  still.Draw(s, e, 300, 200, 1, 10);
  Check(still.drawn == 2 && still.floors == 1, "nothing is drawn again when nothing changed");
  s.things[0].at.x += 0.1f;
  still.Draw(s, e, 300, 200, 1, 10);
  Check(still.drawn == 3 && still.floors == 1, "only the one that moved");
  still.Draw(s, Look(s.box, {5, 0}, {6, 150, 100}, 300), 300, 200, 1, 10);
  Check(still.drawn == 5 && still.floors == 2, "all of it when the view turns");
}

// Devices worn on one body, in a big room seen from the start view
void Neighbors() {
  Scene s;
  s.box = {{-3.25f, 0, -3}, {3.25f, 2.5f, 2.75f}};
  auto add = [&](PlainShape p, Vec at, float least) {
    Thing t;
    t.mesh = Plain(p).get(), t.at = at, t.least = least;
    s.things.push_back(t);
  };
  add(kPlainHeadset, {0.2f, 1.65f, 0.1f}, 61);
  add(kPlainController, {0.6f, 1.1f, 0}, 47), add(kPlainController, {-0.3f, 1.1f, 0}, 47);
  for (Vec p : {Vec{0.15f, 1.35f, 0}, Vec{0.1f, 1, 0.15f}, Vec{0.35f, 0.5f, 0.1f}, Vec{0, 0.5f, 0.1f}, Vec{0.35f, 0.1f, 0.3f}, Vec{0, 0.1f, 0.2f}}) add(kPlainTracker, p, 33);
  add(kPlainTracker, {-2.8f, 0.1f, -2.2f}, 33);  // one put down far from the others
  const float w = 585, h = 652, f = Focal(w, h);
  for (float zoom : {1.f, 2.f, 6.f}) {
    Turn t;
    t.zoom = zoom;
    const Eye e = Look(s.box, t, FitBox(s.box, t, f, 34, 50, w - 34, h - 48), f);
    const std::vector<float> size = Picture::Sizes(s, e);
    int small = 0, before = 0, after = 0;
    for (size_t i = 0; i < size.size(); i++) {
      const Vec a = e.Show(s.things[i].at);
      small += size[i] < s.things[i].mesh->size * f / a.z * 0.999f;
      for (size_t k = 0; k < i; k++) {  // whose middles are nearer than they are wide
        const Vec b = e.Show(s.things[k].at);
        const float apart = hypotf(a.x - b.x, a.y - b.y);
        before += apart < (s.things[i].least + s.things[k].least) * 0.4f;
        after += apart < (size[i] + size[k]) * 0.4f;
      }
    }
    Check(!small, "%g times: none is smaller than it really is", zoom);
    if (zoom == 1) Check(before > 12 && after < before / 2, "in the whole room %d pairs would cover each other, now it's %d", before, after);
    if (zoom == 1) Check(size.back() >= 33 * 0.8f, "one on its own is as large as before (%.0f pixels)", size.back());
    if (zoom == 2) Check(!after, "nearer none do");
  }
}

void Big() {
  Scene s;
  s.box = TheRoom();
  s.have_area = true;
  s.area[0] = {-1.5f, 0, -1}, s.area[1] = {1.5f, 0, -1}, s.area[2] = {1.5f, 0, 1}, s.area[3] = {-1.5f, 0, 1};
  Thing t;
  t.mesh = Plain(kPlainTracker).get(), t.at = {0.5f, 1, 0}, t.least = 40;
  s.things = {t};
  // the same view just under and over the size from which the floor is drawn at half of it
  const int w = 1500, h0 = (int)(kBig / w), h1 = h0 + 2;
  Picture a, b;
  const Fit fit{6, 750, 500};
  const swr::Image &x = a.Draw(s, Look(s.box, Turn(), fit, 1500), w, h0, 1, 0), &y = b.Draw(s, Look(s.box, Turn(), fit, 1500), w, h1, 1, 0);
  double off = 0, most = 0;
  for (int i = 0; i < w * (h0 - 4); i++)
    for (int k = 0; k < 24; k += 8) {
      const double d = abs((int)(x.px[i] >> k & 255) - (int)(y.px[i] >> k & 255));
      off += d, most = std::max(most, d);
    }
  off /= (double)w * h0 * 3;
  Check(off < 1.5, "a big picture looks like a smaller one: %.2f of 255 apart, %g at most", off, most);

  // moving a device leaves nothing behind
  s.things[0].at.x -= 0.8f;
  b.Draw(s, Look(s.box, Turn(), fit, 1500), w, h1, 1, 0);
  Picture fresh;
  const swr::Image &z = fresh.Draw(s, Look(s.box, Turn(), fit, 1500), w, h1, 1, 0);
  Check(y.px == z.px && b.floors == 1, "after a device moved, the picture is the same as a new one");
}

void HowOften() {
  Check(ui::Every(ui::kTracking, true) <= 1 / 30. + 1e-9, "30 times a second in the window in use");
  Check(ui::Every(ui::kTracking, false) >= 0.1 - 1e-9 && ui::Every(ui::kTracking, false) < 0.2, "10 times next to a game");
  Check(ui::Every(ui::kOverview, true) >= 0.2 - 1e-9, "the pages that don't move less often");
}

void MissingModel() {
  Model m;
  Device d;
  for (int kind : {kDevHmd, kDevStation, kDevController, kDevTracker, kDevOther}) {
    d.kind = kind;
    d.shape = "{new}something_from_2030";
    const Mesh *plain = ui::ShapeOf(m, d);
    m.shapes[d.shape] = nullptr;
    Check(plain && plain->Triangles() > 100 && ui::ShapeOf(m, d) == plain, "a device of kind %d without a model has a plain shape", kind);
    m.shapes.clear();
  }
  d.kind = kDevHmd;
  m.shapes["generic_hmd"] = Plain(kPlainTracker);
  Check(ui::ShapeOf(m, d) == Plain(kPlainTracker).get(), "a headset without a model of its own is SteamVR's");
  m.shapes[d.shape] = Plain(kPlainStation);
  Check(ui::ShapeOf(m, d) == Plain(kPlainStation).get(), "its own comes first");
  d.kind = kDevTracker, d.shape = "other";
  Check(ui::ShapeOf(m, d) == Plain(kPlainTracker).get(), "SteamVR's headset isn't used for a tracker");
  for (PlainShape s : {kPlainHeadset, kPlainStation, kPlainController, kPlainTracker}) {
    const Mesh &p = *Plain(s);
    int in = 0;
    for (uint32_t i : p.idx) in += i >= p.v.size();
    Check(!in && p.size > 0.05f && p.size < 0.4f && p.Triangles() < 12000, "plain shape %d is %.0f cm, %d triangles", s, p.size * 100, p.Triangles());
  }
}

// SteamVR's side of it: each model is ready on the third time it's asked for
class FakeModels : public vr::IVRRenderModels {
 public:
  struct Part { std::string name, model; bool shown = true; float x = 0; };
  std::map<std::string, std::vector<Part>> parts;
  std::map<std::string, int> known;  // the texture of each model, -1: none
  std::map<std::string, int> asked;
  int out = 0;
  bool stuck = false;

  vr::EVRRenderModelError LoadRenderModel_Async(const char *name, vr::RenderModel_t **to) override {
    if (!known.count(name)) return vr::VRRenderModelError_InvalidModel;
    if (stuck || ++asked[name] < 3) return vr::VRRenderModelError_Loading;
    static const vr::RenderModel_Vertex_t v[4] = {{{0, 0, 0}, {0, 0, 1}, {0, 0}}, {{0.1f, 0, 0}, {0, 0, 1}, {1, 0}}, {{0.1f, 0.1f, 0}, {0, 0, 1}, {1, 1}}, {{0, 0.1f, 0}, {0, 0, 1}, {0, 1}}};
    static const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
    *to = new vr::RenderModel_t{v, 4, idx, 2, known[name]};
    out++;
    return vr::VRRenderModelError_None;
  }
  void FreeRenderModel(vr::RenderModel_t *m) override { out -= m != nullptr; delete m; }
  vr::EVRRenderModelError LoadTexture_Async(vr::TextureID_t id, vr::RenderModel_TextureMap_t **to) override {
    if (++asked[std::to_string(id)] < 3) return vr::VRRenderModelError_Loading;
    static const std::vector<uint8_t> px(32 * 32 * 4, 77);
    *to = new vr::RenderModel_TextureMap_t{32, 32, px.data(), id == 9 ? vr::VRRenderModelTextureFormat_BC7 : vr::VRRenderModelTextureFormat_RGBA8_SRGB, 1};
    out++;
    return vr::VRRenderModelError_None;
  }
  void FreeTexture(vr::RenderModel_TextureMap_t *t) override { out -= t != nullptr; delete t; }
  uint32_t GetComponentCount(const char *m) override { return (uint32_t)parts[m].size(); }
  uint32_t GetComponentName(const char *m, uint32_t i, char *to, uint32_t n) override { return Give(parts[m][i].name, to, n); }
  uint32_t GetComponentRenderModelName(const char *m, const char *c, char *to, uint32_t n) override { return Give(Find(m, c).model, to, n); }
  bool GetComponentState(const char *m, const char *c, const vr::VRControllerState_t *, const vr::RenderModel_ControllerMode_State_t *, vr::RenderModel_ComponentState_t *s) override {
    *s = {};
    for (int i = 0; i < 3; i++) s->mTrackingToComponentRenderModel.m[i][i] = 1;
    s->mTrackingToComponentRenderModel.m[0][3] = Find(m, c).x;
    s->uProperties = Find(m, c).shown ? vr::VRComponentProperty_IsVisible : 0;
    return true;
  }
  vr::EVRRenderModelError LoadTextureD3D11_Async(vr::TextureID_t, void *, void **) override { return vr::VRRenderModelError_NotSupported; }
  vr::EVRRenderModelError LoadIntoTextureD3D11_Async(vr::TextureID_t, void *) override { return vr::VRRenderModelError_NotSupported; }
  void FreeTextureD3D11(void *) override {}
  uint32_t GetRenderModelName(uint32_t, char *, uint32_t) override { return 0; }
  uint32_t GetRenderModelCount() override { return 0; }
  uint64_t GetComponentButtonMask(const char *, const char *) override { return 0; }
  bool GetComponentStateForDevicePath(const char *, const char *, vr::VRInputValueHandle_t, const vr::RenderModel_ControllerMode_State_t *, vr::RenderModel_ComponentState_t *) override { return false; }
  bool RenderModelHasComponent(const char *, const char *) override { return false; }
  uint32_t GetRenderModelThumbnailURL(const char *, char *, uint32_t, vr::EVRRenderModelError *) override { return 0; }
  uint32_t GetRenderModelOriginalPath(const char *, char *, uint32_t, vr::EVRRenderModelError *) override { return 0; }
  const char *GetRenderModelErrorNameFromEnum(vr::EVRRenderModelError) override { return ""; }

 private:
  static uint32_t Give(const std::string &s, char *to, uint32_t n) {
    if (s.empty()) return 0;
    snprintf(to, n, "%s", s.c_str());
    return (uint32_t)s.size() + 1;
  }
  const Part &Find(const char *m, const char *c) { return *std::find_if(parts[m].begin(), parts[m].end(), [&](const Part &p) { return p.name == c; }); }
};

void SteamVrsModels() {
  FakeModels f;
  f.known = {{"tracker", 5}, {"hand/body", 1}, {"hand/button", 1}, {"hand/status", 2}, {"hand/wheel", 1}, {"odd", 9}, {"bare", -1}, {"slow", -1}};
  f.parts["hand"] = {{"body", "hand/body"}, {"button", "hand/button", true, 0.3f}, {"status", "hand/status"}, {"wheel", "hand/wheel", false}, {"tip", ""}, {"gone", "hand/gone"}};
  SteamVrModels loader;
  SteamVrModels::Shapes got;
  double now = 0;
  int n = 0;
  for (; n < 2000 && got.size() < 5; n++) {
    loader.Load(&f, {"tracker", "hand", "odd", "bare", "nothing"}, now += 0.01, got);
    Sleep(1);
  }
  Check(got.size() == 5 && n > 15, "five models loaded in %d steps, one after the other", n);
  Check(got["tracker"] && got["tracker"]->Triangles() == 2 && got["tracker"]->skin.size() == 2 && !got["tracker"]->small && got["tracker"]->v[1].u == 1, "a model in one piece, with its skin");
  Check(got["hand"] && got["hand"]->Triangles() == 4 && Close(got["hand"]->hi.x, 0.4f), "a controller: only the parts one sees, each in its place");
  Check(got["odd"] && got["odd"]->skin.empty() && got["bare"] && got["bare"]->v[0].u < 0, "without a skin that can be used, or with none, it's gray");
  Check(got.count("nothing") && !got["nothing"], "one SteamVR doesn't have is remembered as missing");
  Check(f.out == 0, "everything SteamVR gave out went back");
  f.stuck = true;
  auto wait = [&](double seconds) {
    for (const double end = now + seconds; now < end;) loader.Load(&f, {"slow"}, now += 0.02, got);
  };
  wait(10);
  now += 600;  // the page is left, and comes back
  wait(10);
  Check(!got.count("slow"), "a slow one gets time, and the time the page was away doesn't count");
  wait(15);
  Check(got.count("slow") && !got["slow"], "but not forever");
  f.stuck = false;
  wait(20);
  Check(!got["slow"], "it isn't asked for again at once");
  now += 300;
  for (int i = 0; i < 2000 && !got["slow"]; i++) wait(0.02), Sleep(1);
  Check(got["slow"] != nullptr, "but after some minutes, and then it's there");
  got["gone"] = nullptr;
  f.known["gone"] = -1;
  loader.Stop(&f);
  for (int i = 0; i < 2000 && !got["gone"]; i++) loader.Load(&f, {"gone"}, now += 0.02, got), Sleep(1);
  Check(got["gone"] != nullptr, "SteamVR started again: what was missing is looked for again");
  got.clear(), f.asked.clear();
  for (int i = 0; i < 5; i++) loader.Load(&f, {"tracker"}, now, got);
  loader.Stop(&f);
  Check(f.out == 0, "SteamVR quits in the middle of it: nothing is kept");
  loader.Load(nullptr, {"tracker"}, now, got);
  Check(got.empty(), "without SteamVR nothing happens");
}

// ---------------------------------------------------------------- the pointer

struct NoActions : Actions {
  void Command(int) override {}
  void SetSetting(const char *, const std::string &) override {}
  void PrefsChanged() override {}
  void Power(const std::string &, int) override {}
  void Scan() override {}
  void CheckUpdates() override {}
  void InstallUpdate() override {}
  void OpenDataFolder() override {}
  void OpenUrl(const std::string &) override {}
  void Copy(const std::string &) override {}
  void EditText(const char *, const std::string &, const std::string &) override {}
  void HeadsetCheck() override {}
  void HeadsetInstall() override {}
};

struct Page {
  ImFontAtlas atlas;
  Model m;
  ui::View v;
  NoActions a;
  ImVec2 at{-FLT_MAX, -FLT_MAX};

  explicit Page(bool vr) {
    ui::LoadFonts(&atlas);
    ImGui::SetCurrentContext(ImGui::CreateContext(&atlas));
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.DisplaySize = vr ? ImVec2(1600, 1000) : ImVec2(1180, 760);
    io.DeltaTime = 1 / 60.f;
    ui::ApplyStyle(vr ? 1.45f : 1.f);
    v.vr = vr;
    v.page = ui::kTracking;
    m.vr = true;
    for (int i = 0; i < 18; i++) {  // enough for a list that's longer than the page
      Device d;
      d.kind = i == 0 ? kDevHmd : i < 3 ? kDevStation : kDevTracker;
      d.serial = "LHR-" + std::to_string(1000 + i);
      d.tracking = true;
      d.p[0] = -1.2f + 0.15f * i, d.p[1] = i < 3 ? 2.f : 0.1f * i, d.p[2] = 0.1f * (i % 5);
      m.devices.push_back(d);
    }
    Frames(3);
  }
  ~Page() { ImGui::DestroyContext(); }
  void Frames(int n) {
    for (int i = 0; i < n; i++) {
      ui::AtlasNewFrame(&atlas);
      ImGui::NewFrame();
      ui::Draw(m, v, a);
      ImGui::Render();
      swr::UpdateTextures(ImGui::GetDrawData());
    }
  }
  void Move(ImVec2 p) { ImGui::GetIO().AddMousePosEvent((at = p).x, p.y), Frames(1); }
  void Press(bool down) { ImGui::GetIO().AddMouseButtonEvent(0, down), Frames(1); }
  void Click() { Press(true), Press(false); }
  void Wheel(float n) { ImGui::GetIO().AddMouseWheelEvent(0, n), Frames(1); }
  ImGuiWindow *Window() {
    for (ImGuiWindow *w : ImGui::GetCurrentContext()->Windows)
      if (strstr(w->Name, "/page_")) return w;
    return nullptr;
  }
  float Scrolled() { return Window()->Scroll.y; }
  bool Over(const char *item, ImVec2 p) {
    Move(p), Frames(1);
    return ImGui::GetCurrentContext()->HoveredId == Window()->GetID(item);
  }
  bool Find(const char *item) {  // puts the pointer on it
    const float s = ImGui::GetIO().DisplaySize.x / 1180;
    for (float y = 60 * s; y < 180 * s; y += 9 * s)
      for (float x = 230 * s; x < 520 * s; x += 12 * s)
        if (Over(item, {x, y})) return true;
    return false;
  }
};

void Pointer(bool vr) {
  Page p(vr);
  const float w = ImGui::GetIO().DisplaySize.x, h = ImGui::GetIO().DisplaySize.y;
  const ImVec2 mid(w * 0.45f, h * 0.55f), list(w * 0.85f, h * 0.55f);
  Check(p.Window() && p.Window()->ScrollMax.y > 100, "the page is longer than the window, so it could scroll");
  Check(p.Over("room", mid), "the pointer is over the picture");
  const Turn start;
  Check(p.v.turn.yaw == start.yaw && p.v.turn.up == start.up, "the start view");

  p.Press(true);
  p.Move({mid.x + 50, mid.y + 20});
  Check(p.v.turn.yaw < start.yaw - 5 && p.v.turn.up > start.up + 2, "a drag turns it, at once");
  const float yaw = p.v.turn.yaw;
  p.Move({list.x, mid.y + 20});
  Check(p.v.turn.yaw < yaw - 20, "also when the pointer leaves the picture");
  p.Move({w + 200, h + 300});
  Check(p.v.turn.up == 90, "and the window. It stops straight above");
  p.Press(false);
  const Turn left = p.v.turn;
  p.Move({mid.x, mid.y}), p.Move({mid.x + 90, mid.y});
  Check(p.v.turn.yaw == left.yaw && p.v.turn.up == left.up, "let go, it stays");
  Check(p.Scrolled() == 0, "the page didn't scroll");

  p.Wheel(3);
  p.Frames(60);
  const float zoom = p.v.turn.zoom;
  Check(zoom > 1.02f && p.Scrolled() == 0, "the wheel zooms in (%.2f) and the page stays", zoom);
  for (int i = 0; i < 300; i++) p.Wheel(5);
  p.Frames(60);
  Check(p.v.turn.zoom == kNearest && p.Scrolled() == 0, "not nearer than %g", kNearest);
  for (int i = 0; i < 400; i++) p.Wheel(-5);
  p.Frames(60);
  Check(p.v.turn.zoom == kFarthest && p.Scrolled() == 0, "not farther than %g", kFarthest);

  p.Move(mid);
  p.Frames(60);
  float last = p.v.turn.yaw;
  bool turned = true;
  for (int i = 0; i < 4; i++) {  // drags as fast as clicks, each from the same place
    p.Press(true), p.Move({mid.x + 30, mid.y}), p.Move({mid.x + 60, mid.y}), p.Press(false), p.Move(mid);
    turned = turned && p.v.turn.yaw < last - 5;
    last = p.v.turn.yaw;
  }
  p.Frames(60);
  Check(turned && p.v.turn.yaw == last && p.v.turn.zoom == kFarthest, "quick drags each turn it, and none goes back to the start");
  p.Click(), p.Press(true), p.Move({mid.x + 60, mid.y}), p.Press(false), p.Frames(60);
  Check(p.v.turn.yaw < last - 5 && p.v.turn.zoom == kFarthest, "a click and a quick drag neither");
  p.Move(mid), p.Frames(60);
  p.Click(), p.Press(true), p.Move({mid.x + 2, mid.y + 1});
  Check(p.v.turn.zoom == kFarthest, "the second press alone does nothing yet");
  p.Press(false);
  p.Frames(90);
  Check(Close(remainderf(p.v.turn.yaw - start.yaw, 360), 0) && p.v.turn.up == start.up && p.v.turn.zoom == 1, "a double click goes back to the start");

  Check(p.Find("From above"), "the button is there");
  p.Wheel(-1), p.Frames(30);
  Check(p.v.turn.zoom < 1 && p.Scrolled() == 0, "over a button the wheel zooms too");
  p.Click();
  const float on_the_way = p.v.turn.up;
  p.Frames(60);
  Check(on_the_way < 80 && p.v.turn.up == 90 && Close(remainderf(p.v.turn.yaw, 360), 0) && p.v.turn.zoom == 1, "From above turns it there, smoothly");
  Check(p.Find("From the front"), "the other one");
  p.Click(), p.Frames(60);
  Check(p.v.turn.up == 0, "From the front too");

  p.Move(list), p.Frames(2);
  p.Wheel(-3), p.Frames(2);
  Check(p.Scrolled() > 10 && p.v.turn.zoom == 1, "over the list the page scrolls and the picture stays");

  // devices that move about in the room don't move the picture
  const Fit fit = p.v.fit;
  for (int i = 0; i < 60; i++) {
    for (size_t k = 3; k < p.m.devices.size(); k++) p.m.devices[k].p[0] += 0.004f * sinf(i * 0.4f + k);
    p.Frames(1);
  }
  Check(fit.away == p.v.fit.away && fit.x == p.v.fit.x && fit.y == p.v.fit.y, "the picture is calm while devices move");
  p.m.devices[5].p[0] = 4;
  p.Frames(120);
  Check(p.v.shown.hi.x >= 4 && p.v.fit.away > fit.away, "one that goes farther is still in it");
  p.m.devices[5].p[0] = 0;
  p.Frames(60);
  Check(p.v.shown.hi.x >= 4, "back for a second, the picture waits");
  p.Frames(240);
  Check(p.v.shown.hi.x < 2 && Close(p.v.fit.away, fit.away, 0.01f), "back for longer, it's as before");
  // SteamVR can say anything about a device it lost
  const float bad[] = {INFINITY, -INFINITY, NAN, 1e30f};
  for (float b : bad)
    for (int where = 0; where < 3; where++) {
      Device &d = p.m.devices[5 + where];
      const Device was = d;
      (where < 2 ? d.p[where * 2] : d.R[4]) = b;
      for (int view : {0, 1}) p.v.track_view = view, p.Frames(3);
      p.v.track_view = 0;
      const Vec size = p.v.shown.hi - p.v.shown.lo;
      Check(Len(size) > 3 && Len(size) < 9 && p.v.fit.away > 1 && p.v.fit.away < 30, "a pose with %g in it: the room is %.1f m", b, Len(size));
      d = was;
    }
  p.Frames(60);
  Check(Close(p.v.fit.away, fit.away, 0.01f), "and nothing is left of it");
  p.m.devices.clear(), p.m.vr = false;
  p.Frames(3);
  p.v.track_view = 1;
  p.Frames(3);
  Check(p.Window() != nullptr, "without SteamVR the room is empty, in both views");
}

}  // namespace

std::vector<test::Case> test::TrackingViewTests() {
  return {{"tracking-view/projection", Projection}, {"tracking-view/clipping", Clipping}, {"tracking-view/angles", Angles}, {"tracking-view/in-frame", InFrame},
          {"tracking-view/thinning", Thinning}, {"tracking-view/thin-textures", ThinTextures}, {"tracking-view/neighbors", Neighbors}, {"tracking-view/big", Big}, {"tracking-view/how-often", HowOften},
          {"tracking-view/depth", Depth}, {"tracking-view/missing-model", MissingModel}, {"tracking-view/steamvr-models", SteamVrsModels},
          {"tracking-view/mouse", [] { Pointer(false); }}, {"tracking-view/laser-pointer", [] { Pointer(true); }}};
}
