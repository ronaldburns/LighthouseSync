#include "room3d.h"

#include <algorithm>

namespace lhs::room {

namespace {

const float kPi = 3.14159265f;

void Axes(const Turn &t, Eye &e) {
  const float y = t.yaw * kPi / 180, u = t.up * kPi / 180, cy = cosf(y), sy = sinf(y), cu = cosf(u), su = sinf(u);
  e.right = {cy, 0, -sy};
  e.up = {-su * sy, cu, -su * cy};
  e.fwd = {-cu * sy, -su, -cu * cy};
}

bool Near(Vec a, Vec b, float by) { return fabsf(a.x - b.x) < by && fabsf(a.y - b.y) < by && fabsf(a.z - b.z) < by; }

}  // namespace

void Box::Add(Vec p) {
  lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
  hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}

void Limit(Turn &t) {
  t.up = std::clamp(t.up, 0.f, 90.f);  // from the floor's height to straight above
  t.zoom = std::clamp(t.zoom, kFarthest, kNearest);
}

bool Ease(Turn &a, const Turn &b, float dt) {
  const float k = 1 - expf(-12 * dt);
  a.yaw += (b.yaw - a.yaw) * k;
  a.up += (b.up - a.up) * k;
  a.zoom *= powf(b.zoom / a.zoom, k);
  a.off = a.off + (b.off - a.off) * k;
  if (fabsf(a.yaw - b.yaw) > 0.05f || fabsf(a.up - b.up) > 0.05f || fabsf(a.zoom / b.zoom - 1) > 0.001f || !Near(a.off, b.off, 0.001f)) return true;
  a = b;
  return false;
}

float Focal(float w, float h) { return std::max(w, h) * 0.5f / tanf(20 * kPi / 180); }

Eye Look(const Box &b, const Turn &t, const Fit &fit, float f) {
  Eye e;
  Axes(t, e);
  e.at = b.Mid() + t.off - e.fwd * (fit.away / t.zoom);
  e.f = f, e.cx = fit.x, e.cy = fit.y;
  return e;
}

Fit FitBox(const Box &b, const Turn &t, float f, float x0, float y0, float x1, float y1) {
  Turn at = t;
  at.zoom = 1, at.off = {};
  auto measure = [&](float away, float *r) {
    const Eye e = Look(b, at, {away, 0, 0}, f);
    r[0] = r[1] = 1e9f, r[2] = r[3] = -1e9f;
    for (int i = 0; i < 8; i++) {
      const Vec s = e.See({i & 1 ? b.hi.x : b.lo.x, i & 2 ? b.hi.y : b.lo.y, i & 4 ? b.hi.z : b.lo.z});
      if (s.z < kNear) return false;
      const Vec q = e.Put(s);
      r[0] = std::min(r[0], q.x), r[1] = std::min(r[1], q.y), r[2] = std::max(r[2], q.x), r[3] = std::max(r[3], q.y);
    }
    return r[2] - r[0] <= x1 - x0 && r[3] - r[1] <= y1 - y0;
  };
  float in = 0, out = 1000, r[4];
  for (int i = 0; i < 40; i++) {
    const float mid = (in + out) * 0.5f;
    (measure(mid, r) ? out : in) = mid;
  }
  measure(out, r);
  return {out, (x0 + x1 - r[0] - r[2]) * 0.5f, (y0 + y1 - r[1] - r[3]) * 0.5f};
}

Turn Zoom(const Box &b, const Turn &t, float k, Vec q) {
  Turn n = t;
  n.zoom *= k;
  Limit(n);
  const float was = std::max(t.zoom, 1.f), is = std::max(n.zoom, 1.f);
  if (is > was) n.off = (q - b.Mid()) + (b.Mid() + t.off - q) * (was / is);
  else if (is < was) n.off = t.off * ((is - 1) / (was - 1));  // back to the room's middle on the way out
  const Vec most = (b.hi - b.lo) * 0.5f;
  n.off = {std::clamp(n.off.x, -most.x, most.x), std::clamp(n.off.y, -most.y, most.y), std::clamp(n.off.z, -most.z, most.z)};
  return n;
}

bool Cut(Vec &a, Vec &b) {
  if (a.z < kNear && b.z < kNear) return false;
  if (a.z < kNear) a = b + (a - b) * ((b.z - kNear) / (b.z - a.z));
  if (b.z < kNear) b = a + (b - a) * ((a.z - kNear) / (a.z - b.z));
  return true;
}

// How large each device is drawn, in pixels. The real size close up. From far away at least t.least, a bit more for what's
// nearer than the middle, but no more than fits next to the others
std::vector<float> Sizes(const Scene &s, const Eye &e) {
  const size_t n = s.things.size();
  std::vector<float> real(n), want(n), size(n);
  std::vector<Vec> at(n);
  for (size_t i = 0; i < n; i++) {
    const Thing &t = s.things[i];
    at[i] = e.See(t.at);
    if (!t.mesh || at[i].z < kNear) continue;
    real[i] = t.mesh->size * e.f / at[i].z;
    want[i] = std::max(real[i], t.least * std::clamp(sqrtf(Len(e.at - s.box.Mid()) / at[i].z), 0.8f, 1.35f));
    at[i] = e.Put(at[i]);
  }
  for (size_t i = 0; i < n; i++) {
    size[i] = want[i];
    for (size_t k = 0; k < n; k++)
      if (k != i && want[k] > 0 && want[i] > 0) size[i] = std::min(size[i], 2.2f * hypotf(at[i].x - at[k].x, at[i].y - at[k].y) * want[i] / (want[i] + want[k]));
    size[i] = std::max({size[i], real[i], want[i] * 0.5f});
  }
  return size;
}

void Place(Picture &p) {
  const Eye &e = p.e;
  const std::vector<float> size = Sizes(p.s, e);
  p.order.clear();
  for (size_t i = 0; i < size.size(); i++) {
    Thing &t = p.s.things[i];
    t.away = e.See(t.at).z;
    t.x0 = t.x1 = t.y0 = t.y1 = 0;
    if (!t.mesh || t.away < kNear) continue;
    p.order.push_back((int)i);
    t.scale = size[i] / (t.mesh->size * e.f / t.away);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (Vec q : t.mesh->outer) {
      q = q * t.scale;
      const float *R = t.R;
      const Vec s = e.See(t.at + Vec{R[0] * q.x + R[1] * q.y + R[2] * q.z, R[3] * q.x + R[4] * q.y + R[5] * q.z, R[6] * q.x + R[7] * q.y + R[8] * q.z});
      if (s.z < kNear) continue;
      const Vec at = e.Put(s);
      x0 = std::min(x0, at.x), x1 = std::max(x1, at.x), y0 = std::min(y0, at.y), y1 = std::max(y1, at.y);
    }
    const float w = (float)p.w, h = (float)p.h;
    x0 = std::clamp(floorf(x0) - 1, 0.f, w), x1 = std::clamp(ceilf(x1) + 1, 0.f, w), y0 = std::clamp(floorf(y0) - 1, 0.f, h), y1 = std::clamp(ceilf(y1) + 1, 0.f, h);
    if (x0 < x1 && y0 < y1) t.x0 = x0, t.x1 = x1, t.y0 = y0, t.y1 = y1;
  }
  std::stable_sort(p.order.begin(), p.order.end(), [&](int a, int b) { return p.s.things[a].away > p.s.things[b].away; });
}

}  // namespace lhs::room
