#include "room3d.h"

#include <emmintrin.h>
#include <string.h>

#include <algorithm>
#include <execution>
#include <numeric>

#include "theme.h"

namespace lhs::room {

using namespace ui;  // the dashboard's colours

namespace {

const float kPi = 3.14159265f;

void Axes(const Turn &t, Eye &e) {
  const float y = t.yaw * kPi / 180, u = t.up * kPi / 180, cy = cosf(y), sy = sinf(y), cu = cosf(u), su = sinf(u);
  e.right = {cy, 0, -sy};
  e.up = {-su * sy, cu, -su * cy};
  e.fwd = {-cu * sy, -su, -cu * cy};
}

float Red(ImU32 c) { return (float)(c & 255); }
float Green(ImU32 c) { return (float)((c >> 8) & 255); }
float Blue(ImU32 c) { return (float)((c >> 16) & 255); }

// below 1, spread so that the soft gradients show no steps
const float kDither[4][4] = {{0.03f, 0.53f, 0.16f, 0.66f}, {0.78f, 0.28f, 0.91f, 0.41f}, {0.22f, 0.72f, 0.09f, 0.59f}, {0.97f, 0.47f, 0.84f, 0.34f}};

// c over the pixel, a: 0 to 1
inline void Mix(uint32_t &px, ImU32 c, float a, float dither) {
  const __m128i none = _mm_setzero_si128();
  auto wide = [&](uint32_t v) { return _mm_cvtepi32_ps(_mm_unpacklo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128((int)v), none), none)); };
  const __m128 under = wide(px), out = _mm_add_ps(_mm_add_ps(under, _mm_mul_ps(_mm_sub_ps(wide(c), under), _mm_set1_ps(a))), _mm_set1_ps(dither));
  const __m128i w = _mm_packs_epi32(_mm_cvttps_epi32(out), none);
  px = (px & 0xFF000000u) | ((uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(w, none)) & 0xFFFFFFu);
}

struct F4 {
  __m128 v;
  F4(__m128 x) : v(x) {}
  F4(float x) : v(_mm_set1_ps(x)) {}
};
inline F4 operator+(F4 a, F4 b) { return _mm_add_ps(a.v, b.v); }
inline F4 operator-(F4 a, F4 b) { return _mm_sub_ps(a.v, b.v); }
inline F4 operator*(F4 a, F4 b) { return _mm_mul_ps(a.v, b.v); }
inline F4 operator/(F4 a, F4 b) { return _mm_div_ps(a.v, b.v); }
inline F4 Min(F4 a, F4 b) { return _mm_min_ps(a.v, b.v); }
inline F4 Max(F4 a, F4 b) { return _mm_max_ps(a.v, b.v); }
inline F4 Abs(F4 a) { return _mm_andnot_ps(_mm_set1_ps(-0.f), a.v); }
inline F4 Root(F4 a) { return _mm_sqrt_ps(a.v); }
inline F4 Round(F4 a) { return _mm_cvtepi32_ps(_mm_cvtps_epi32(a.v)); }
inline F4 Pick(F4 more, F4 than, F4 a, F4 b) {  // a where more > than, else b
  const __m128 m = _mm_cmpgt_ps(more.v, than.v);
  return _mm_or_ps(_mm_and_ps(m, a.v), _mm_andnot_ps(m, b.v));
}
inline F4 Part(F4 a) { return Min(Max(a, 0.f), 1.f); }

// where a row of the picture meets the floor: x and z for its first pixel, for each next one, and for the row below
struct FloorRow {
  float x, z, dx, dz, t, ty;
  bool Of(const Eye &e, int y) {
    const float s = (e.cy - (y + 0.5f)) / e.f, down = -(e.fwd.y + e.up.y * s);
    if (down < 1e-4f) return false;
    t = e.at.y / down;
    ty = -t * e.up.y / (e.f * down);
    const float r = (0.5f - e.cx) / e.f;
    x = e.at.x + t * (e.fwd.x + e.up.x * s + e.right.x * r);
    z = e.at.z + t * (e.fwd.z + e.up.z * s + e.right.z * r);
    dx = t * e.right.x / e.f;
    dz = t * e.right.z / e.f;
    return true;
  }
};

// a triangle whose colour fades from corner to corner, in the rows from..to
struct Fade { float x, y, a; };
void FadeTriangle(swr::Image &img, Fade p, Fade q, Fade r, ImU32 c, int from, int to) {
  if (q.y < p.y) std::swap(p, q);
  if (r.y < q.y) std::swap(q, r);
  if (q.y < p.y) std::swap(p, q);
  const float area = (q.x - p.x) * (r.y - p.y) - (r.x - p.x) * (q.y - p.y);
  if (fabsf(area) < 1e-3f) return;
  const float ax = ((q.a - p.a) * (r.y - p.y) - (r.a - p.a) * (q.y - p.y)) / area;
  const float ay = ((r.a - p.a) * (q.x - p.x) - (q.a - p.a) * (r.x - p.x)) / area;
  const int y0 = std::max(from, (int)ceilf(p.y - 0.5f)), y1 = std::min(to, (int)ceilf(r.y - 0.5f));
  for (int y = y0; y < y1; y++) {
    const float yy = y + 0.5f;
    float xl = p.x + (r.x - p.x) * (yy - p.y) / (r.y - p.y);
    float xr = yy < q.y ? p.x + (q.x - p.x) * (yy - p.y) / (q.y - p.y) : q.x + (r.x - q.x) * (yy - q.y) / std::max(1e-6f, r.y - q.y);
    if (xl > xr) std::swap(xl, xr);
    const int x0 = std::max(0, (int)ceilf(xl - 0.5f)), x1 = std::min(img.w, (int)ceilf(xr - 0.5f));
    float a = p.a + (x0 + 0.5f - p.x) * ax + (yy - p.y) * ay;
    uint32_t *row = &img.px[(size_t)y * img.w];
    const float *dither = kDither[y & 3];
    int x = x0;
    F4 a4(_mm_setr_ps(a, a + ax, a + 2 * ax, a + 3 * ax));
    const F4 d4(_mm_setr_ps(dither[x & 3], dither[(x + 1) & 3], dither[(x + 2) & 3], dither[(x + 3) & 3]));
    for (; x + 4 <= x1; x += 4, a4 = a4 + F4(4 * ax)) {
      const __m128i under = _mm_loadu_si128((const __m128i *)(row + x)), low = _mm_set1_epi32(255);
      const F4 k = Max(a4, 0.f), rr = _mm_cvtepi32_ps(_mm_and_si128(under, low)), gg = _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(under, 8), low)),
               bb = _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(under, 16), low));
      const __m128i ri = _mm_cvttps_epi32((rr + (F4(Red(c)) - rr) * k + d4).v), gi = _mm_cvttps_epi32((gg + (F4(Green(c)) - gg) * k + d4).v),
                    bi = _mm_cvttps_epi32((bb + (F4(Blue(c)) - bb) * k + d4).v);
      _mm_storeu_si128((__m128i *)(row + x), _mm_or_si128(_mm_or_si128(ri, _mm_slli_epi32(gi, 8)), _mm_or_si128(_mm_slli_epi32(bi, 16), _mm_set1_epi32((int)0xFF000000u))));
    }
    for (a += (x - x0) * ax; x < x1; x++, a += ax)
      if (a > 0) Mix(row[x], c, a, dither[x & 3]);
  }
}

void ThinLine(swr::Image &img, Vec a, Vec b, float wide, ImU32 c, float alpha) {
  const float len = hypotf(b.x - a.x, b.y - a.y);
  if (len < 0.5f) return;
  const float ux = (b.x - a.x) / len, uy = (b.y - a.y) / len, reach = wide * 0.5f + 0.5f;
  const bool tall = fabsf(uy) > fabsf(ux);
  const int n = tall ? img.h : img.w, across = tall ? img.w : img.h;
  const float from = tall ? std::min(a.y, b.y) : std::min(a.x, b.x), to = tall ? std::max(a.y, b.y) : std::max(a.x, b.x);
  for (int i = std::max(0, (int)from); i < std::min(n, (int)to + 1); i++) {
    const float t = (i + 0.5f - (tall ? a.y : a.x)) / (tall ? uy : ux), mid = tall ? a.x + ux * t : a.y + uy * t;
    const float r = reach / (tall ? fabsf(uy) : fabsf(ux));
    for (int j = std::max(0, (int)(mid - r)); j <= std::min(across - 1, (int)(mid + r)); j++) {
      const int x = tall ? j : i, y = tall ? i : j;
      const float px = x + 0.5f - a.x, py = y + 0.5f - a.y, along = px * ux + py * uy, off = fabsf(px * uy - py * ux);
      const float in = std::clamp(reach - off, 0.f, 1.f) * std::clamp(std::min(along, len - along) + 0.5f, 0.f, 1.f);
      if (in > 0) Mix(img.px[(size_t)y * img.w + x], c, in * alpha, 0.5f);
    }
  }
}

// What's on the floor around a place: paint(pixel, distance, a pixel's size there, dither), in metres
template <class Paint>
void OnFloor(swr::Image &img, const Eye &e, Vec at, float reach, Area &drawn, Paint paint) {
  float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
  for (int i = 0; i < 4; i++) {
    const Vec s = e.See({at.x + (i & 1 ? reach : -reach), 0, at.z + (i & 2 ? reach : -reach)});
    if (s.z < kNear) return;
    const Vec q = e.Put(s);
    x0 = std::min(x0, q.x), x1 = std::max(x1, q.x), y0 = std::min(y0, q.y), y1 = std::max(y1, q.y);
  }
  const Area a = Area::Of(x0, y0, x1, y1, img.w, img.h);
  drawn.Add(a);
  FloorRow f;
  for (int y = a.y0; y < a.y1; y++) {
    if (!f.Of(e, y)) continue;
    const float up = f.t / e.f;
    for (int x = a.x0; x < a.x1; x++) {
      const float X = f.x + f.dx * x, Z = f.z + f.dz * x, px = X - at.x, pz = Z - at.z, d = sqrtf(px * px + pz * pz);
      if (d > reach) continue;
      const float gx = d > 1e-5f ? px / d : 1, gz = d > 1e-5f ? pz / d : 0;
      const float along = f.dx * gx + f.dz * gz;
      const float down = f.ty * ((X - e.at.x) / f.t * gx + (Z - e.at.z) / f.t * gz) - up * (e.up.x * gx + e.up.z * gz);
      paint(img.px[(size_t)y * img.w + x], d, sqrtf(along * along + down * down), kDither[y & 3][x & 3]);
    }
  }
}

// f(from, to) for the rows 0 to n, on a few threads. Never more than four: a game may be running
template <class F>
void Rows(int n, F f) {
  const int parts = std::clamp(n / 32, 1, 4);
  int part[4];
  std::iota(part, part + parts, 0);
  std::for_each(std::execution::par, part, part + parts, [&](int i) { f(n * i / parts, n * (i + 1) / parts); });
}

template <class F>
void EachRow(int n, F f) {
  Rows(n, [&](int from, int to) {
    for (int y = from; y < to; y++) f(y);
  });
}

// twice as big, smooth between the pixels
void Double(const swr::Image &from, swr::Image &to) {
  Rows(to.h, [&](int y0, int y1) {
    std::vector<uint32_t> line(from.w + 2);
    for (int y = y0; y < y1; y++) {
      const int a = std::min(y / 2, from.h - 1), b = std::clamp(y & 1 ? a + 1 : a - 1, 0, from.h - 1);
      const uint32_t *pa = &from.px[(size_t)a * from.w], *pb = &from.px[(size_t)b * from.w];
      int x = 0;
      for (; x + 4 <= from.w; x += 4) {
        const __m128i va = _mm_loadu_si128((const __m128i *)(pa + x)), vb = _mm_loadu_si128((const __m128i *)(pb + x));
        _mm_storeu_si128((__m128i *)(&line[1] + x), _mm_avg_epu8(va, _mm_avg_epu8(va, vb)));
      }
      auto mix = [](uint32_t p, uint32_t q) { return ((p | q) - (((p ^ q) >> 1) & 0x7F7F7F7Fu)); };  // the average, rounded up as above
      for (; x < from.w; x++) line[1 + x] = mix(pa[x], mix(pa[x], pb[x]));
      line[0] = line[1], line[from.w + 1] = line[from.w];
      uint32_t *out = &to.px[(size_t)y * to.w];
      for (x = 0; x + 8 <= to.w; x += 8) {
        const uint32_t *p = &line[1 + x / 2];
        const __m128i m = _mm_loadu_si128((const __m128i *)p), l = _mm_loadu_si128((const __m128i *)(p - 1)), r = _mm_loadu_si128((const __m128i *)(p + 1));
        const __m128i even = _mm_avg_epu8(m, _mm_avg_epu8(m, l)), odd = _mm_avg_epu8(m, _mm_avg_epu8(m, r));
        _mm_storeu_si128((__m128i *)(out + x), _mm_unpacklo_epi32(even, odd));
        _mm_storeu_si128((__m128i *)(out + x + 4), _mm_unpackhi_epi32(even, odd));
      }
      for (; x < to.w; x++) {
        const uint32_t *p = &line[1 + std::min(x / 2, from.w - 1)];
        out[x] = mix(*p, mix(*p, x & 1 ? p[1] : p[-1]));
      }
    }
  });
}

bool Near(Vec a, Vec b, float by) { return fabsf(a.x - b.x) < by && fabsf(a.y - b.y) < by && fabsf(a.z - b.z) < by; }
bool Near(const float *a, const float *b, float by) {
  for (int i = 0; i < 9; i++)
    if (fabsf(a[i] - b[i]) >= by) return false;
  return true;
}

}  // namespace

// ---------------------------------------------------------------- the view

void Box::Add(Vec p) {
  lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
  hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}

Area Area::Of(float x0, float y0, float x1, float y1, int w, int h) {
  auto in = [](float v, int most) { return (int)std::clamp(v, 0.f, (float)most); };
  Area a{in(floorf(x0), w), in(floorf(y0), h), in(ceilf(x1) + 1, w), in(ceilf(y1) + 1, h)};
  return a.x0 < a.x1 && a.y0 < a.y1 ? a : Area();
}

void Area::Add(const Area &a) {
  if (a.x0 >= a.x1 || a.y0 >= a.y1) return;
  x0 = std::min(x0, a.x0), y0 = std::min(y0, a.y0), x1 = std::max(x1, a.x1), y1 = std::max(y1, a.y1);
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

// ---------------------------------------------------------------- the floor, and the base stations' light

void Picture::Floor(const Scene &s, const Eye &e, float px, float corner) {
  // a big one is drawn at half the size: it's soft, and the devices on it aren't
  if ((size_t)floor_.w * floor_.h > kBig) {
    if (half_.w != (floor_.w + 1) / 2 || half_.h != (floor_.h + 1) / 2) half_.Resize((floor_.w + 1) / 2, (floor_.h + 1) / 2);
    Eye to = e;
    to.f *= 0.5f, to.cx *= 0.5f, to.cy *= 0.5f;
    FloorInto(half_, s, to, px, 0.5f);
    Double(half_, floor_);
    for (int i = 0; i < 4 && s.have_area; i++) {  // but its sharpest line is as fine as in a small one
      Vec a = e.See({s.area[i].x, 0, s.area[i].z}), b = e.See({s.area[(i + 1) % 4].x, 0, s.area[(i + 1) % 4].z});
      if (Cut(a, b)) ThinLine(floor_, e.Put(a), e.Put(b), 1.6f * px, col::accent, 0.6f);
    }
  } else {
    FloorInto(floor_, s, e, px, 1);
  }
  // round corners
  const int w = floor_.w, h = floor_.h, c = (int)ceilf(corner);
  for (int y = 0; y < std::min(c, h); y++)
    for (int x = 0; x < std::min(c, w); x++) {
      const float in = std::clamp(corner + 0.5f - hypotf(corner - x - 0.5f, corner - y - 0.5f), 0.f, 1.f);
      const uint32_t a = (uint32_t)(in * 255 + 0.5f) << 24;
      for (size_t at : {(size_t)y * w + x, (size_t)y * w + w - 1 - x, (size_t)(h - 1 - y) * w + x, (size_t)(h - 1 - y) * w + w - 1 - x})
        floor_.px[at] = (floor_.px[at] & 0xFFFFFFu) | a;
    }
  floors++;
}

void Picture::FloorInto(swr::Image &img, const Scene &s, const Eye &e, float px, float share) {
  const int w = img.w, h = img.h;
  const float thin = px * share;  // a line, in this image's pixels
  const Vec mid = s.box.Mid(), size = s.box.hi - s.box.lo;
  const float reach = hypotf(size.x, size.z) * 0.62f + 1.2f;
  // the play area's sides, each pointing out
  float sx[4] = {}, sz[4] = {}, sd[4] = {};
  if (s.have_area) {
    float turn = 0;
    for (int i = 0; i < 4; i++) {
      const Vec a = s.area[i], b = s.area[(i + 1) % 4];
      turn += a.x * b.z - b.x * a.z;
    }
    for (int i = 0; i < 4; i++) {
      const Vec a = s.area[i], b = s.area[(i + 1) % 4], d = Unit({b.x - a.x, 0, b.z - a.z});
      const float o = turn > 0 ? 1.f : -1.f;
      sx[i] = d.z * o, sz[i] = -d.x * o, sd[i] = -(sx[i] * a.x + sz[i] * a.z);
    }
  }
  const F4 bright[3] = {F4(Red(col::accent)), F4(Green(col::accent)), F4(Blue(col::accent))};
  const float top[3] = {25, 28, 32}, low[3] = {20, 22, 26}, lit[3] = {43, 47, 54}, rule[3] = {104, 112, 124};
  const F4 first(_mm_setr_ps(0, 1, 2, 3));
  EachRow(h, [&](int y) {
    uint32_t *row = &img.px[(size_t)y * w];
    const float down = (y + 0.5f) / h, back[3] = {top[0] + (low[0] - top[0]) * down, top[1] + (low[1] - top[1]) * down, top[2] + (low[2] - top[2]) * down};
    const F4 dither(_mm_loadu_ps(kDither[y & 3]));
    FloorRow f;
    const bool floor = f.Of(e, y);
    for (int x = 0; x < w; x += 4) {
      F4 r = back[0], g = back[1], b = back[2];
      if (floor) {
        const F4 i = first + F4((float)x), X = F4(f.x) + F4(f.dx) * i, Z = F4(f.z) + F4(f.dz) * i;
        const F4 ox = X - F4(mid.x), oz = Z - F4(mid.z);
        F4 fade = Part(F4(1) - (ox * ox + oz * oz) * F4(1 / (reach * reach)));
        // how much floor a pixel covers, along x and along z
        const F4 yx = (X - F4(e.at.x)) * F4(f.ty / f.t) - F4(f.t * e.up.x / e.f), yz = (Z - F4(e.at.z)) * F4(f.ty / f.t) - F4(f.t * e.up.z / e.f);
        const F4 wx = Root(F4(f.dx * f.dx) + yx * yx) + F4(1e-6f), wz = Root(F4(f.dz * f.dz) + yz * yz) + F4(1e-6f);
        const F4 pool = fade * fade;
        r = r + (F4(lit[0]) - r) * pool, g = g + (F4(lit[1]) - g) * pool, b = b + (F4(lit[2]) - b) * pool;
        // a line each metre. Where it's thinner than a pixel it gets weaker instead
        const float half = 0.004f * px;
        const F4 rx = Round(X), rz = Round(Z);
        const F4 hx = Min(Max(F4(half), wx * F4(0.5f * thin)), wx * F4(0.8f * thin)), hz = Min(Max(F4(half), wz * F4(0.5f * thin)), wz * F4(0.8f * thin));
        F4 lx = Part((hx - Abs(X - rx)) / wx + F4(0.5f)) * Part(F4(half * 5) / hx), lz = Part((hz - Abs(Z - rz)) / wz + F4(0.5f)) * Part(F4(half * 5) / hz);
        lx = lx * Pick(F4(0.5f), Abs(rx), F4(0.55f), F4(0.27f)), lz = lz * Pick(F4(0.5f), Abs(rz), F4(0.55f), F4(0.27f));
        const F4 line = Max(lx, lz) * fade;
        r = r + (F4(rule[0]) - r) * line, g = g + (F4(rule[1]) - g) * line, b = b + (F4(rule[2]) - b) * line;
        if (s.have_area) {
          F4 d = -1e9f, nx = 0.f;
          for (int k = 0; k < 4; k++) {
            const F4 dk = X * F4(sx[k]) + Z * F4(sz[k]) + F4(sd[k]);
            nx = Pick(dk, d, F4(sx[k] * sx[k]), nx);
            d = Max(d, dk);
          }
          const F4 wd = Root(nx * wx * wx + (F4(1) - nx) * wz * wz);
          const F4 hd = wd * F4(0.8f * thin), off = Abs(d) * F4(1 / 0.075f);
          const F4 edge = Part((hd - Abs(d)) / wd + F4(0.5f)) * F4(share < 1 ? 0.f : 0.62f);
          const F4 glow = F4(0.20f) / (F4(1) + off * off) + Pick(F4(0), d, F4(0.045f), F4(0));
          const F4 a = Max(edge, glow) * Part(fade * F4(5));
          r = r + (bright[0] - r) * a, g = g + (bright[1] - g) * a, b = b + (bright[2] - b) * a;
        }
      }
      const __m128i ri = _mm_cvttps_epi32((r + dither).v), gi = _mm_cvttps_epi32((g + dither).v), bi = _mm_cvttps_epi32((b + dither).v);
      const __m128i out = _mm_or_si128(_mm_or_si128(ri, _mm_slli_epi32(gi, 8)), _mm_or_si128(_mm_slli_epi32(bi, 16), _mm_set1_epi32((int)0xFF000000u)));
      if (x + 4 <= w) {
        _mm_storeu_si128((__m128i *)(row + x), out);
      } else {
        uint32_t last[4];
        _mm_storeu_si128((__m128i *)last, out);
        memcpy(row + x, last, (size_t)(w - x) * 4);
      }
    }
  });
  // each base station's light: a cone that gets weaker with the distance and toward its own edge
  for (const Thing &t : s.things) {
    if (!t.light || !t.on) continue;
    const int around = 32, steps = 4;
    const Vec axis{-t.R[2], -t.R[5], -t.R[8]}, side{t.R[0], t.R[3], t.R[6]}, up{t.R[1], t.R[4], t.R[7]};
    const float wide = tanf(34 * kPi / 180), len = 2.3f;
    Fade p[steps + 1][around + 1];
    bool ok = true;
    for (int j = 0; j <= steps && ok; j++)
      for (int i = 0; i <= around; i++) {
        const float a = 2 * kPi * (i % around) / around, d = len * j / steps, fall = 1 - (float)j / steps;
        const Vec out = side * cosf(a) + up * sinf(a), at = t.at + axis * d + out * (d * wide);
        const Vec seen = e.See(at);
        if (seen.z < kNear) { ok = false; break; }
        const float facing = fabsf(Dot(Unit(out - axis * wide), Unit(at - e.at)));
        const Vec q = e.Put(seen);
        p[j][i] = {q.x, q.y, 0.13f * fall * fall * facing * facing};
      }
    if (!ok) continue;
    Rows(h, [&](int from, int to) {
      for (int j = 0; j < steps; j++)
        for (int i = 0; i < around; i++) {
          FadeTriangle(img, p[j][i], p[j + 1][i], p[j + 1][i + 1], col::accent, from, to);
          if (j) FadeTriangle(img, p[j][i], p[j + 1][i + 1], p[j][i + 1], col::accent, from, to);
        }
    });
  }
}

// ---------------------------------------------------------------- a device

void Picture::Render(const Thing &t, const Eye &e, float scale, Sprite &out) {
  const Mesh &m = t.mesh->small && t.mesh->size * scale * e.f < 100 * t.away ? *t.mesh->small : *t.mesh;
  const std::vector<swr::Image> &skins = t.mesh->skin;
  const float *R = t.R;
  auto back = [&](Vec d) { return Vec{R[0] * d.x + R[3] * d.y + R[6] * d.z, R[1] * d.x + R[4] * d.y + R[7] * d.z, R[2] * d.x + R[5] * d.y + R[8] * d.z}; };
  const Vec right = back(e.right) * scale, up = back(e.up) * scale, fwd = back(e.fwd) * scale, c = e.See(t.at);
  // light from above on the left, from the eye's side, so a device looks the same from everywhere
  const Vec key = back(Unit(Vec{0, 1.1f, 0} - e.right * 0.75f - e.fwd * 0.7f)), sky = back({0, 1, 0}), eye = back(Unit(e.at - t.at));
  const Vec half = Unit(key + eye);
  const size_t n = m.v.size();
  pos_.resize(n), lit_.resize(n), rim_.resize(n);
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  for (size_t i = 0; i < n; i++) {
    const Vertex &q = m.v[i];
    const Vec s{c.x + Dot(q.p, right), c.y + Dot(q.p, up), c.z + Dot(q.p, fwd)};
    if (s.z < kNear) { pos_[i] = {0, 0, 0}; continue; }
    const float iz = 1 / s.z;
    const Vec p{e.cx + e.f * s.x * iz, e.cy - e.f * s.y * iz, iz};
    pos_[i] = p;
    x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
    const float d = Dot(q.n, key), face = std::max(0.f, Dot(q.n, eye)), edge = 1 - face, h = std::max(0.f, Dot(q.n, half)), h4 = h * h * h * h, h16 = h4 * h4 * h4 * h4;
    lit_[i] = 0.46f + 0.20f * Dot(q.n, sky) + 0.62f * std::max(0.f, (d + 0.2f) / 1.2f);
    rim_[i] = edge * edge * edge * (0.75f + 0.25f * Dot(q.n, sky)) + 0.28f * h16;
  }
  out.x = std::clamp((int)floorf(x0) - 1, 0, img_.w), out.y = std::clamp((int)floorf(y0) - 1, 0, img_.h);
  out.w = std::clamp((int)ceilf(x1) + 1, 0, img_.w) - out.x, out.h = std::clamp((int)ceilf(y1) + 1, 0, img_.h) - out.y;
  out.px.clear();
  drawn++;
  if (x1 < x0 || out.w <= 0 || out.h <= 0) { out.w = out.h = 0; return; }
  const float across = std::max(x1 - x0, y1 - y0);
  int ss = across < 70 ? 4 : across < 240 ? 3 : 2;
  if ((size_t)out.w * out.h * ss * ss > 4000000) ss = 1;
  const int W = out.w * ss, H = out.h * ss;
  depth_.assign((size_t)W * H, 0);
  color_.assign((size_t)W * H, 0);
  // the skin whose pixels are about as big as the samples
  const swr::Image *skin = nullptr;
  if (!skins.empty()) {
    float per = m.texels * c.z / std::max(1e-3f, e.f * scale * ss);
    size_t l = 0;
    while (l + 1 < skins.size() && per > 1.5f) per *= 0.5f, l++;
    skin = &skins[l];
  }
  // most devices are black. Here that's a gray, or they'd be holes in the page, and a lighter one while they're small
  const float small = std::clamp((190 - across) / 110, 0.f, 1.f), black = 46 + 50 * small, edge = 104 + 76 * small;
  const float ox = (float)out.x, oy = (float)out.y;
  auto triangles = [&](int from, int to) {  // the rows from..to of samples
    for (size_t i = 0; i + 2 < m.idx.size(); i += 3) {
      uint32_t ia = m.idx[i], ib = m.idx[i + 1], ic = m.idx[i + 2];
      const Vec &a = pos_[ia];
      const Vec *b = &pos_[ib], *d = &pos_[ic];
      if (a.z <= 0 || b->z <= 0 || d->z <= 0) continue;
      if (Dot(m.v[ia].n + m.v[ib].n + m.v[ic].n, eye) < -0.9f) continue;  // the far side
      auto fix = [&](float v, float o) { return (int64_t)lroundf((v - o) * ss * 16); };
      int64_t ax = fix(a.x, ox), ay = fix(a.y, oy), bx = fix(b->x, ox), by = fix(b->y, oy), dx = fix(d->x, ox), dy = fix(d->y, oy);
      int64_t area = (bx - ax) * (dy - ay) - (by - ay) * (dx - ax);
      if (!area) continue;
      if (area < 0) std::swap(b, d), std::swap(bx, dx), std::swap(by, dy), std::swap(ib, ic), area = -area;
      const int px0 = (int)std::max<int64_t>(0, (std::min({ax, bx, dx}) - 8 + 15) >> 4), px1 = (int)std::min<int64_t>(W - 1, (std::max({ax, bx, dx}) - 8) >> 4);
      const int py0 = (int)std::max<int64_t>(from, (std::min({ay, by, dy}) - 8 + 15) >> 4), py1 = (int)std::min<int64_t>(to - 1, (std::max({ay, by, dy}) - 8) >> 4);
      if (px0 > px1 || py0 > py1) continue;
      const Vertex &va = m.v[ia], &vb = m.v[ib], &vd = m.v[ic];
      const float inv = 1.f / (float)area;
      const bool plain = !skin || va.u < 0 || vb.u < 0 || vd.u < 0;
      for (int y = py0; y <= py1; y++) {
        const int64_t sy = (int64_t)y * 16 + 8, sx = (int64_t)px0 * 16 + 8;
        int64_t wa = (dx - bx) * (sy - by) - (dy - by) * (sx - bx), wb = (ax - dx) * (sy - dy) - (ay - dy) * (sx - dx), wd = (bx - ax) * (sy - ay) - (by - ay) * (sx - ax);
        const int64_t sa = -(dy - by) * 16, sb = -(ay - dy) * 16, sd = -(by - ay) * 16;
        size_t at = (size_t)y * W + px0;
        for (int x = px0; x <= px1; x++, at++, wa += sa, wb += sb, wd += sd) {
          if ((wa | wb | wd) < 0) continue;
          const float la = (float)wa * inv, lb = (float)wb * inv, ld = 1 - la - lb, z = la * a.z + lb * b->z + ld * d->z;
          if (z <= depth_[at]) continue;
          depth_[at] = z;
          uint32_t c = va.c;
          if (!plain) {
            int u = (int)((la * va.u + lb * vb.u + ld * vd.u) * skin->w), v = (int)((la * va.v + lb * vb.v + ld * vd.v) * skin->h);
            if ((unsigned)u >= (unsigned)skin->w) u = ((u % skin->w) + skin->w) % skin->w;
            if ((unsigned)v >= (unsigned)skin->h) v = ((v % skin->h) + skin->h) % skin->h;
            c = skin->px[(size_t)v * skin->w + u];
          }
          const float lit = la * lit_[ia] + lb * lit_[ib] + ld * lit_[ic], rim = la * rim_[ia] + lb * rim_[ib] + ld * rim_[ic];
          const float r = (black + 0.68f * (c & 255)) * lit + edge * rim, g = (black * 1.06f + 0.67f * ((c >> 8) & 255)) * lit + 1.1f * edge * rim, bl = (black * 1.17f + 0.66f * ((c >> 16) & 255)) * lit + 1.25f * edge * rim;
          auto calm = [](float v) { return (uint32_t)(v < 150 ? v : 150 + 80 * (v - 150) / (v - 70)); };  // no glaring white
          color_[at] = 0xFF000000u | calm(bl) << 16 | calm(g) << 8 | calm(r);
        }
      }
    }
  };
  out.px.resize((size_t)out.w * out.h);
  const int all = ss * ss;
  auto pixels = [&](int from, int to) {
    for (int y = from; y < to; y++)
      for (int x = 0; x < out.w; x++) {
        int r = 0, g = 0, b = 0, k = 0;
        for (int j = 0; j < ss; j++) {
          const uint32_t *q = &color_[(size_t)(y * ss + j) * W + x * ss];
          for (int i = 0; i < ss; i++)
            if (q[i]) r += q[i] & 255, g += (q[i] >> 8) & 255, b += (q[i] >> 16) & 255, k++;
        }
        if (!k) continue;
        if (!t.on) {
          const int gray = (r * 2 + g * 5 + b) / 8;
          r = gray * 42 / 100, g = gray * 43 / 100, b = gray * 45 / 100, k = k * 45 / 100;
        }
        out.px[(size_t)y * out.w + x] = (uint32_t)(k * 255 / all) << 24 | (uint32_t)(b / all) << 16 | (uint32_t)(g / all) << 8 | (uint32_t)(r / all);
      }
  };
  auto draw = [&](int from, int to) { triangles(from * ss, to * ss), pixels(from, to); };
  (size_t)W * H > 300000 ? Rows(out.h, draw) : draw(0, out.h);
}

// ---------------------------------------------------------------- the picture

// How large each device is drawn, in pixels. The real size close up. From far away at least t.least, a bit more for what's
// nearer than the middle, but no more than fits next to the others
std::vector<float> Picture::Sizes(const Scene &s, const Eye &e) {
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

const swr::Image &Picture::Draw(Scene &s, const Eye &e, int w, int h, float px, float corner) {
  bool turned = floor_.w != w || floor_.h != h || px != px_ || memcmp(&e, &eye_, sizeof e) || s.have_area != was_.have_area ||
                !Near(s.box.lo, was_.box.lo, 1e-4f) || !Near(s.box.hi, was_.box.hi, 1e-4f) || s.things.size() != was_.things.size();
  for (int i = 0; i < 4 && !turned; i++) turned = !Near(s.area[i], was_.area[i], 0.002f);
  for (size_t i = 0; i < s.things.size() && !turned; i++) {
    const Thing &a = s.things[i], &b = was_.things[i];
    turned = a.light != b.light || (a.light && (a.on != b.on || !Near(a.at, b.at, 0.004f) || !Near(a.R, b.R, 0.004f)));
  }
  if (turned) {
    if (floor_.w != w || floor_.h != h) floor_.Resize(w, h), img_.Resize(w, h);
    Floor(s, e, px, corner);
    eye_ = e, px_ = px, was_ = s;
  }
  bool changed = turned;
  sprites_.resize(s.things.size());
  const std::vector<float> size = Sizes(s, e);
  std::vector<float> scale(s.things.size(), 1);
  std::vector<size_t> order;  // what's drawn
  for (size_t i = 0; i < s.things.size(); i++) {
    Thing &t = s.things[i];
    Sprite &p = sprites_[i];
    t.away = e.See(t.at).z;
    t.x0 = t.x1 = t.y0 = t.y1 = 0;
    if (!t.mesh || t.away < kNear) {
      if (p.mesh) changed = true;
      p = Sprite();
      continue;
    }
    order.push_back(i);
    scale[i] = size[i] / (t.mesh->size * e.f / t.away);
    const bool same = !turned && p.mesh == t.mesh && p.on == t.on && fabsf(p.scale / scale[i] - 1) < 0.01f &&
                      Near(p.at, t.at, 0.12f * t.away / e.f) && Near(p.R, t.R, 0.006f);
    if (!same) {
      p.mesh = t.mesh, p.on = t.on, p.at = t.at, p.scale = scale[i];
      memcpy(p.R, t.R, sizeof p.R);
      Render(t, e, scale[i], p);
      changed = true;
    }
    t.x0 = (float)p.x, t.y0 = (float)p.y, t.x1 = (float)(p.x + p.w), t.y1 = (float)(p.y + p.h);
  }
  if (!changed) return img_;
  // the floor again where devices were
  if (turned) drawn_.assign(1, Area{0, 0, w, h});
  for (const Area &a : drawn_)
    for (int y = a.y0; y < a.y1; y++) memcpy(&img_.px[(size_t)y * w + a.x0], &floor_.px[(size_t)y * w + a.x0], (size_t)(a.x1 - a.x0) * 4);
  drawn_.assign(s.things.size(), Area());
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return s.things[a].away > s.things[b].away; });
  // on the floor under each: a soft shadow, and a ring that says whether it tracks
  for (size_t i : order) {
    const Thing &t = s.things[i];
    const float high = std::max(0.f, t.at.y), r = t.mesh->size * scale[i] * 0.62f + 0.10f * std::min(high, 1.5f), dark = 0.5f / (1 + 1.1f * high);
    OnFloor(img_, e, t.at, r, drawn_[i], [&](uint32_t &q, float d, float, float dither) {
      const float k = 1 - d * d / (r * r);
      Mix(q, IM_COL32(6, 7, 9, 255), dark * k * k, dither);
    });
  }
  for (size_t i : order) {
    const Thing &t = s.things[i];
    const ImU32 tone = t.on ? col::good : col::faint;
    float r = std::max(0.045f, 8.5f * px * e.See({t.at.x, 0, t.at.z}).z / e.f);
    float next = r * 3;  // where devices stand close together their rings are smaller
    for (size_t k : order)
      if (k != i) next = std::min(next, hypotf(s.things[k].at.x - t.at.x, s.things[k].at.z - t.at.z));
    r = std::clamp(next * 0.42f, r * 0.4f, r);
    const float soft = r * 0.7f;
    OnFloor(img_, e, t.at, r + soft, drawn_[i], [&](uint32_t &q, float d, float w, float dither) {
      const float half = w * 0.65f * px, line = std::clamp((half - fabsf(d - r)) / std::max(w, 1e-6f) + 0.5f, 0.f, 1.f) * 0.62f;
      const float off = (d - r) / soft, glow = off > 1 || off < -1 ? 0 : (1 - off * off) * (1 - off * off) * 0.16f;
      Mix(q, tone, std::max(line, glow), dither);
    });
  }
  for (size_t i : order) {
    const Thing &t = s.things[i];
    const Sprite &p = sprites_[i];
    Vec a = e.See(t.at), b = e.See({t.at.x, 0, t.at.z});
    if (Cut(a, b)) {
      a = e.Put(a), b = e.Put(b);
      ThinLine(img_, a, b, px, col::dim, t.on ? 0.34f : 0.2f);
      drawn_[i].Add(Area::Of(std::min(a.x, b.x) - px, std::min(a.y, b.y) - px, std::max(a.x, b.x) + px, std::max(a.y, b.y) + px, w, h));
    }
    drawn_[i].Add({p.x, p.y, p.x + p.w, p.y + p.h});
    for (int y = 0; y < p.h; y++) {
      const uint32_t *q = &p.px[(size_t)y * p.w];
      uint32_t *d = &img_.px[(size_t)(p.y + y) * w + p.x];
      for (int x = 0; x < p.w; x++) {
        const uint32_t over = q[x] >> 24;
        if (!over) continue;
        const uint32_t left = 255 - over, rb = (d[x] & 0x00FF00FFu) * left + 0x00800080u, g = ((d[x] >> 8) & 255) * left + 128;
        d[x] = (d[x] & 0xFF000000u) | ((q[x] & 0x00FFFFFFu) + (((rb + ((rb >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu) + (((g + (g >> 8)) >> 8) << 8));
      }
    }
  }
  return img_;
}

}  // namespace lhs::room
