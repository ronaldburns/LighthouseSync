#include "shapes.h"

#include <algorithm>
#include <functional>
#include <unordered_map>

namespace lhs::room {
namespace {

const float kPi = 3.14159265f;
const int kSmall = 3600;  // triangles

constexpr uint32_t Rgb(int r, int g, int b) { return 0xFF000000u | b << 16 | g << 8 | r; }

swr::Image Shrink(const uint8_t *rgba, int w, int h, int most) {
  swr::Image out;
  const int step = std::max(1, (std::max(w, h) + most - 1) / most);  // may be more than a thin texture is wide
  out.Resize(std::max(1, w / step), std::max(1, h / step));
  const int n = std::min(step, 3);  // of the pixels that become one, 3 x 3 are enough
  for (int y = 0; y < out.h; y++)
    for (int x = 0; x < out.w; x++) {
      int sum[3] = {};
      for (int j = 0; j < n; j++)
        for (int i = 0; i < n; i++) {
          const int sx = std::min(x * step + (i * 2 + 1) * step / (n * 2), w - 1), sy = std::min(y * step + (j * 2 + 1) * step / (n * 2), h - 1);
          const uint8_t *p = rgba + ((size_t)sy * w + sx) * 4;
          for (int k = 0; k < 3; k++) sum[k] += p[k];
        }
      out.px[(size_t)y * out.w + x] = Rgb(sum[0] / (n * n), sum[1] / (n * n), sum[2] / (n * n));
    }
  return out;
}

float Wrap(float t) { return t - floorf(t); }

uint32_t At(const swr::Image &t, float u, float v) {
  return t.px[(size_t)std::min((int)(Wrap(v) * t.h), t.h - 1) * t.w + std::min((int)(Wrap(u) * t.w), t.w - 1)];
}

void Bounds(Mesh &m) {
  if (m.v.empty()) return;
  m.lo = m.hi = m.v[0].p;
  for (const Vertex &q : m.v) {
    m.lo = {std::min(m.lo.x, q.p.x), std::min(m.lo.y, q.p.y), std::min(m.lo.z, q.p.z)};
    m.hi = {std::max(m.hi.x, q.p.x), std::max(m.hi.y, q.p.y), std::max(m.hi.z, q.p.z)};
  }
  Vec s = m.hi - m.lo;
  m.size = std::max({s.x, s.y, s.z});
  if (m.skin.empty()) return;
  double on = 0, of = 0;
  for (size_t i = 0; i + 2 < m.idx.size(); i += 3) {
    const Vertex &a = m.v[m.idx[i]], &b = m.v[m.idx[i + 1]], &c = m.v[m.idx[i + 2]];
    if (a.u < 0) continue;
    on += fabsf((b.u - a.u) * (c.v - a.v) - (c.u - a.u) * (b.v - a.v)) * m.skin[0].w * m.skin[0].h;
    of += Len(Cross(b.p - a.p, c.p - a.p));
  }
  m.texels = of > 0 ? (float)sqrt(on / of) : 0;
}

}  // namespace

void MeshMaker::Texture(int id, const uint8_t *rgba, int w, int h) {
  if (!rgba || w <= 0 || h <= 0) return;
  if (skin_ >= 0) {
    if (id != skin_) other_.push_back({id, Shrink(rgba, w, h, 256)});
    return;
  }
  skin_ = id;
  mesh_.skin.push_back(Shrink(rgba, w, h, 512));
  while (std::min(mesh_.skin.back().w, mesh_.skin.back().h) > 16) {
    const swr::Image &a = mesh_.skin.back();
    mesh_.skin.push_back(Shrink((const uint8_t *)a.px.data(), a.w, a.h, std::max(a.w, a.h) / 2));
  }
}

void MeshMaker::Add(const std::vector<Vertex> &v, const std::vector<uint32_t> &idx, const float *m, int texture) {
  const uint32_t first = (uint32_t)mesh_.v.size();
  const swr::Image *other = nullptr;
  for (auto &o : other_)
    if (o.first == texture) other = &o.second;
  for (Vertex q : v) {
    if (m) {
      q.p = {m[0] * q.p.x + m[1] * q.p.y + m[2] * q.p.z + m[3], m[4] * q.p.x + m[5] * q.p.y + m[6] * q.p.z + m[7],
             m[8] * q.p.x + m[9] * q.p.y + m[10] * q.p.z + m[11]};
      q.n = {m[0] * q.n.x + m[1] * q.n.y + m[2] * q.n.z, m[4] * q.n.x + m[5] * q.n.y + m[6] * q.n.z,
             m[8] * q.n.x + m[9] * q.n.y + m[10] * q.n.z};
    }
    if (texture < 0 || texture != skin_) {
      if (other) q.c = At(*other, q.u, q.v);
      q.u = q.v = -1;
    } else {
      q.u = std::max(q.u, 0.f);
    }
    mesh_.v.push_back(q);
  }
  for (size_t i = 0; i + 2 < idx.size(); i += 3)
    if (idx[i] < v.size() && idx[i + 1] < v.size() && idx[i + 2] < v.size())
      for (int k = 0; k < 3; k++) mesh_.idx.push_back(first + idx[i + k]);
}

MeshPtr MeshMaker::Done(int most) {
  if (mesh_.idx.empty()) return nullptr;
  Bounds(mesh_);
  if (!(mesh_.size > 1e-4f)) return nullptr;
  auto fewer = [&](int than) {
    Mesh m;
    float cell = mesh_.size / 160;
    do m = Thin(mesh_, cell), cell *= 1.25f;
    while (m.Triangles() > than);
    return m;
  };
  if (mesh_.Triangles() > most) {
    Mesh m = fewer(most);
    m.skin = std::move(mesh_.skin);
    mesh_ = std::move(m);
  }
  if (mesh_.Triangles() > kSmall) mesh_.small = std::make_shared<Mesh>(fewer(kSmall));
  return std::make_shared<Mesh>(std::move(mesh_));
}

bool SkipPart(const std::string &name) { return name == "status" || name == "led"; }

Mesh Thin(const Mesh &m, float cell) {
  Mesh out;
  // one place for each cell, so the surface stays closed. Its corners keep their own side and their own part of the skin
  struct Place { Vec sum; int n = 0; };
  std::unordered_map<uint64_t, Place> places;
  std::unordered_map<uint64_t, uint32_t> corners;
  std::vector<uint32_t> to(m.v.size());
  auto place = [&](Vec p) {
    auto k = [&](float a, float lo) { return (uint64_t)((a - lo) / cell + 0.5f); };
    return k(p.x, m.lo.x) << 40 | k(p.y, m.lo.y) << 20 | k(p.z, m.lo.z);
  };
  std::vector<uint64_t> at(m.v.size());
  for (size_t i = 0; i < m.v.size(); i++) {
    at[i] = place(m.v[i].p);
    Place &q = places[at[i]];
    q.sum = q.sum + m.v[i].p;
    q.n++;
  }
  for (size_t i = 0; i < m.v.size(); i++) {
    const Vertex &q = m.v[i];
    const float ax = fabsf(q.n.x), ay = fabsf(q.n.y), az = fabsf(q.n.z);
    const uint64_t side = ax > ay && ax > az ? (q.n.x > 0) : ay > az ? 2 + (q.n.y > 0) : 4 + (q.n.z > 0);
    const uint64_t skin = q.u < 0 ? 0xFFF : (uint64_t)(Wrap(q.u) * 31) << 6 | (uint64_t)(Wrap(q.v) * 31);
    uint64_t key = at[i] * 1099511628211ull ^ (side << 12 | skin) * 0x9E3779B97F4A7C15ull;
    auto found = corners.find(key);
    if (found == corners.end()) {
      Vertex w = q;
      const Place &pl = places[at[i]];
      w.p = pl.sum * (1.f / pl.n);
      found = corners.emplace(key, (uint32_t)out.v.size()).first;
      out.v.push_back(w);
    } else {
      out.v[found->second].n = out.v[found->second].n + q.n;
    }
    to[i] = found->second;
  }
  for (Vertex &q : out.v) q.n = Unit(q.n);
  for (size_t i = 0; i < m.idx.size(); i += 3) {
    const uint32_t a = m.idx[i], b = m.idx[i + 1], c = m.idx[i + 2];
    if (at[a] == at[b] || at[b] == at[c] || at[a] == at[c]) continue;
    out.idx.insert(out.idx.end(), {to[a], to[b], to[c]});
  }
  Bounds(out);
  out.texels = m.texels;
  return out;
}

// ---------------------------------------------------------------- plain shapes

namespace {

struct Builder {
  Mesh m;
  Vec at, rot;  // where the next piece goes: degrees around x, then y, then z

  Vec Turn(Vec p) const {
    const float r = kPi / 180;
    float c = cosf(rot.x * r), s = sinf(rot.x * r);
    p = {p.x, p.y * c - p.z * s, p.y * s + p.z * c};
    c = cosf(rot.y * r), s = sinf(rot.y * r);
    p = {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
    c = cosf(rot.z * r), s = sinf(rot.z * r);
    return {p.x * c - p.y * s, p.x * s + p.y * c, p.z};
  }
  void Put(Vec p, Vec n, uint32_t c) {
    Vertex q;
    q.p = at + Turn(p), q.n = Turn(n), q.c = c;
    m.v.push_back(q);
  }
  // a sheet of nu x nv corners
  void Sheet(int nu, int nv, const std::function<void(int, int, Vec &, Vec &)> &f, uint32_t c, bool closed_u = false, bool closed_v = false) {
    const uint32_t first = (uint32_t)m.v.size();
    for (int j = 0; j < nv; j++)
      for (int i = 0; i < nu; i++) {
        Vec p, n;
        f(i, j, p, n);
        Put(p, n, c);
      }
    for (int j = 0; j < (closed_v ? nv : nv - 1); j++)
      for (int i = 0; i < (closed_u ? nu : nu - 1); i++) {
        const uint32_t a = first + j * nu + i, b = first + j * nu + (i + 1) % nu, d = first + (j + 1) % nv * nu + i, e = first + (j + 1) % nv * nu + (i + 1) % nu;
        m.idx.insert(m.idx.end(), {a, b, e, a, e, d});
      }
  }
  // a box with round edges. bend: how far its sides reach back in a curve, for a face plate
  void Box(Vec half, float round, uint32_t c, float bend = 0) {
    const int k = 4, flat[3] = {bend ? 6 : 1, 1, 1};
    const float h[3] = {half.x, half.y, half.z};
    auto along = [&](int i, int t) {  // the corners along one side, close together where it's round
      const float in = h[t] - round;
      if (i <= k) return -in - round * tanf(kPi / 4 * (k - i) / k);
      if (i > k + flat[t]) return in + round * tanf(kPi / 4 * (i - k - flat[t]) / k);
      return -in + 2 * in * (i - k) / flat[t];
    };
    for (int side = 0; side < 6; side++) {
      const int a = side / 2, b = (a + 1) % 3, d = (a + 2) % 3;
      Sheet(2 * k + 1 + flat[b], 2 * k + 1 + flat[d], [&](int i, int j, Vec &p, Vec &n) {
        float q[3], in[3];
        q[a] = side % 2 ? h[a] : -h[a];
        q[b] = along(i, b), q[d] = along(j, d);
        for (int t = 0; t < 3; t++) in[t] = std::clamp(q[t], -(h[t] - round), h[t] - round);
        n = Unit({q[0] - in[0], q[1] - in[1], q[2] - in[2]});
        p = Vec{in[0], in[1], in[2]} + n * round;
        if (bend) {
          const float s = p.x / half.x;
          n = Unit({n.x - n.z * 2 * bend * s / half.x, n.y, n.z});
          p.z += bend * s * s;
        }
      }, c);
    }
  }
  // a profile (distance from the axis, place along z) turned around z. It goes so that the outside is on its right
  struct Turned { float r, z; };
  void Lathe(const std::vector<Turned> &prof, uint32_t c, int around = 40) {
    auto side = [&](size_t s) {
      const float dr = prof[s + 1].r - prof[s].r, dz = prof[s + 1].z - prof[s].z;
      return Unit({dz, -dr, 0});
    };
    for (size_t s = 0; s + 1 < prof.size(); s++) {
      Vec n[2] = {side(s), side(s)};
      if (s > 0 && Dot(n[0], side(s - 1)) > 0.6f) n[0] = Unit(n[0] + side(s - 1));  // smooth where it bends little
      if (s + 2 < prof.size() && Dot(n[1], side(s + 1)) > 0.6f) n[1] = Unit(n[1] + side(s + 1));
      Sheet(around, 2, [&](int i, int j, Vec &p, Vec &q) {
        const float t = 2 * kPi * i / around, r = prof[s + j].r;
        p = {cosf(t) * r, sinf(t) * r, prof[s + j].z};
        q = {cosf(t) * n[j].x, sinf(t) * n[j].x, n[j].y};
      }, c, true);
    }
  }
  // a band or tube along a path: thick across it in the path's plane, wide out of it. The plane's normal is y
  void Band(const std::function<Vec(float)> &path, float from, float to, float thick, float wide, uint32_t c, bool closed, int steps = 48) {
    const int ring = 16;
    Sheet(ring, closed ? steps : steps + 1, [&](int i, int j, Vec &p, Vec &n) {
      const float t = from + (to - from) * j / steps, h = (to - from) / steps * 0.5f;
      const Vec mid = path(t), fwd = Unit(path(t + h) - path(t - h)), out = Unit(Cross({0, 1, 0}, fwd));
      const float a = 2 * kPi * i / ring, ca = cosf(a), sa = sinf(a);
      auto sq = [](float x) { return x < 0 ? -powf(-x, 0.6f) : powf(x, 0.6f); };  // rounder than a box, flatter than a tube
      p = mid + out * (thick * sq(ca)) + Vec{0, wide * sq(sa), 0};
      n = Unit(out * (ca / thick) + Vec{0, sa / wide, 0});
    }, c, true, closed);
  }
};

const uint32_t kShell = Rgb(92, 97, 105), kDark = Rgb(48, 51, 57), kGlass = Rgb(26, 28, 32), kLed = Rgb(150, 190, 250);

// shaped like a Steam Frame: a flat, curved front with a camera in each corner, and a strap with the battery at the back
Mesh Headset() {
  Builder b;
  b.at = {0, 0, -0.064f};
  b.Box({0.086f, 0.047f, 0.014f}, 0.0135f, kGlass, 0.024f);
  b.at = {0, 0, -0.038f};
  b.Box({0.089f, 0.050f, 0.026f}, 0.016f, kShell, 0.024f);
  b.at = {0, -0.002f, 0.002f};
  b.Box({0.074f, 0.041f, 0.026f}, 0.014f, kDark, 0.018f);
  for (float x : {-1.f, 1.f})
    for (float y : {-1.f, 1.f}) {
      b.at = {x * 0.066f, y * 0.029f, -0.0635f};
      b.rot = {0, 180 - x * 20, 0};
      b.Lathe({{0.0095f, -0.004f}, {0.0095f, 0.001f}, {0.0085f, 0.002f}, {0.0065f, 0.002f}}, Rgb(74, 78, 86), 24);
      b.Lathe({{0.0065f, 0.0012f}, {0.0035f, 0.0028f}, {0, 0.0034f}}, Rgb(16, 20, 30), 24);
      b.rot = {};
    }
  b.at = {0, 0.004f, 0.075f};
  auto head = [](float t) { return Vec{cosf(t) * 0.082f, 0, sinf(t) * 0.102f}; };
  b.Band(head, -0.62f, kPi + 0.62f, 0.0045f, 0.017f, kDark, false);
  b.at = {0, 0.004f, 0.177f};
  b.Box({0.044f, 0.027f, 0.012f}, 0.011f, kShell, -0.012f);
  for (float x : {-1.f, 1.f}) {
    b.at = {x * 0.083f, -0.004f, 0.062f};
    b.Box({0.007f, 0.021f, 0.026f}, 0.0065f, kShell);
  }
  return b.m;
}

Mesh Station() {
  Builder b;
  b.at = {0, 0, 0.004f};
  b.Box({0.0375f, 0.0325f, 0.024f}, 0.011f, kShell);
  b.at = {0, 0, -0.017f};
  b.Box({0.0345f, 0.0295f, 0.011f}, 0.0095f, kGlass, 0.004f);
  b.at = {0, -0.0215f, -0.0275f};
  b.Box({0.0022f, 0.0022f, 0.001f}, 0.0009f, kLed);
  return b.m;
}

Mesh Tracker() {
  Builder b;
  b.Lathe({{0.0395f, -0.0175f}, {0.0405f, -0.013f}, {0.0405f, -0.004f}, {0.0395f, 0.001f}, {0.036f, 0.0045f}, {0.030f, 0.006f}, {0, 0.006f}}, kDark, 48);
  b.Lathe({{0, -0.03f}, {0.013f, -0.0297f}, {0.024f, -0.0285f}, {0.032f, -0.0262f}, {0.037f, -0.0225f}, {0.0395f, -0.0175f}}, kShell, 48);
  b.Lathe({{0.0404f, -0.0108f}, {0.0414f, -0.0098f}, {0.0414f, -0.0072f}, {0.0404f, -0.0062f}}, Rgb(120, 126, 136), 48);
  b.at = {0, 0.026f, -0.0282f};
  b.Lathe({{0, -0.0014f}, {0.0015f, -0.0012f}, {0.0026f, -0.0004f}, {0.0026f, 0.003f}}, kLed, 16);
  return b.m;
}

Mesh Controller() {
  Builder b;
  b.rot = {-8, 0, 0};
  b.at = {0, -0.010f, 0.095f};
  b.Box({0.0155f, 0.0175f, 0.056f}, 0.0145f, kDark);
  b.rot = {12, 0, 0};
  b.at = {0, 0.004f, 0.036f};
  b.Box({0.022f, 0.0125f, 0.026f}, 0.0115f, kShell);
  b.at = {0, 0.0165f, 0.030f};
  b.rot = {-78, 0, 0};
  b.Lathe({{0.008f, -0.003f}, {0.008f, 0.004f}, {0.0068f, 0.0055f}, {0, 0.005f}}, kGlass, 24);
  b.rot = {};
  b.at = {0, -0.018f, 0.032f};
  b.Box({0.008f, 0.012f, 0.010f}, 0.0065f, kDark);
  b.rot = {28, 0, 0};
  b.at = {0, 0.006f, 0.026f};
  b.Band([](float t) { return Vec{cosf(t) * 0.052f, 0, sinf(t) * 0.052f}; }, 0, 2 * kPi, 0.0045f, 0.008f, kShell, true, 56);
  return b.m;
}

}  // namespace

MeshPtr Plain(PlainShape s) {
  static MeshPtr made[4];
  if (!made[s]) {
    auto m = std::make_shared<Mesh>(s == kPlainHeadset ? Headset() : s == kPlainStation ? Station() : s == kPlainController ? Controller() : Tracker());
    Bounds(*m);
    made[s] = m;
  }
  return made[s];
}

}  // namespace lhs::room
