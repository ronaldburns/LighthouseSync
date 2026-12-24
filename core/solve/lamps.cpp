#include "core/solve/lamps.h"

#include <algorithm>
#include <cmath>

namespace lhsync {

void Lamps::Frame(int cam, double t, const std::vector<V3> &O, const std::vector<V3> &D,
                  const std::vector<SightingKey> &key, std::vector<char> &lamp, std::vector<SightingKey> &late) {
  Cam &c = cams_[cam];
  c.f++;
  lamp.assign(D.size(), 0);
  c.l.erase(std::remove_if(c.l.begin(), c.l.end(), [&](const Light &l) { return t - l.t > kGap || t < l.t; }), c.l.end());
  // Each spot to the light it is nearest to, the nearest pairs first.
  struct Pair { double a; size_t i, l; };
  std::vector<Pair> pr;
  for (size_t k = 0; k < c.l.size(); k++) {
    const Light &l = c.l[k];
    const double dt = t - l.t, walk = O.empty() ? 0 : std::atan(norm(O[0] - l.O) / 1.5) * kDeg;
    V3 d = l.D + l.turn * std::min(dt, 0.1);
    d = d * (1 / norm(d));
    for (size_t i = 0; i < D.size(); i++) {
      const double a = std::acos(std::max(-1.0, std::min(1.0, dot(d, D[i])))) * kDeg;
      if (a < kNear + walk) pr.push_back({a, i, k});
    }
  }
  std::sort(pr.begin(), pr.end(), [](const Pair &a, const Pair &b) { return a.a < b.a; });
  std::vector<int> of(D.size(), -1);
  std::vector<char> taken(c.l.size(), 0);
  for (const Pair &p : pr)
    if (of[p.i] < 0 && !taken[p.l]) {
      of[p.i] = (int)p.l;
      taken[p.l] = 1;
    }
  for (size_t i = 0; i < D.size(); i++) {
    if (of[i] < 0) {
      of[i] = (int)c.l.size();
      c.l.push_back({});
      c.l.back().D = D[i];
      c.l.back().t = t;
    }
    Light &l = c.l[of[i]];
    const double dt = t - l.t;
    if (dt > 0 && dt < 0.12) l.turn = l.turn * 0.5 + (D[i] - l.D) * (0.5 / dt);
    else if (dt > 0) l.turn = V3{};
    l.O = O[i];
    l.D = D[i];
    l.t = t;
    l.hits.push_back({t, c.f, key[i]});
    while (t - l.hits.front().t > kSpan) l.hits.pop_front();
    const long n = l.hits.back().f - l.hits.front().f + 1;
    if (!l.lamp && n >= kFrames && l.hits.size() >= kShare * n) {
      l.lamp = true;
      for (const Hit &h : l.hits) late.push_back(h.key);
    }
    lamp[i] = l.lamp;
  }
}

}  // namespace lhsync
