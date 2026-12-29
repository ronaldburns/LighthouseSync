// Acquisition: hypotheses from ray pairs, their support, thinning, bright rays, lamps.
#include "core/solve/solver.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numeric>
#include <random>
#include <unordered_map>

#include "core/math/linalg.h"
#include "core/solve/body.h"
#include "core/solve/constants.h"
#include "core/solve/identity.h"
#include "core/solve/rays.h"

namespace lhsync {

// Hypotheses from ray pairs: one ray per station, both through their stations (2-ray minimal solver).
void Solver::Hypotheses(const Rays &r, const std::vector<V3> &S, std::vector<X4> &H, int M) {
  H.clear();
  size_t N = r.size(), K = S.size();
  if (N < 2 || K < 2) return;
  // Each ray pair is tried on every ordered pair of stations. With more than four stations fewer ray pairs are drawn,
  // so the number of hypotheses stays near that of four.
  if (K > 4) M = std::max(400, (int)(M * 12 / (K * (K - 1))));
  std::uniform_int_distribution<size_t> U(0, N - 1);
  const double c10 = std::cos(10 / kDeg);
  std::vector<std::pair<size_t, size_t>> pr;
  for (int t = 0; t < M; t++) {
    size_t i = U(rng_), j = U(rng_);
    if (dot(r.D[i], r.D[j]) < c10) pr.push_back({i, j});
  }
  for (size_t ka = 0; ka < K; ka++)
    for (size_t kb = 0; kb < K; kb++) {
      if (ka == kb) continue;
      V3 Dv = S[ka] - S[kb];  // R Dv = (oi + l di) - (oj + m dj)
      for (auto &ij : pr) {
        V3 oi = r.O[ij.first], di = r.D[ij.first], oj = r.O[ij.second], dj = r.D[ij.second];
        V3 e = oi - oj;
        double a = di.y, b = -dj.y, c = Dv.y - e.y, n2 = a * a + b * b;
        if (!(n2 > 1e-6)) continue;
        double l0 = c * a / n2, m0 = c * b / n2, dl = -b, dm = a;
        double Ax = e.x + l0 * di.x - m0 * dj.x, Az = e.z + l0 * di.z - m0 * dj.z;
        double Bx = dl * di.x - dm * dj.x, Bz = dl * di.z - dm * dj.z;
        double qa = Bx * Bx + Bz * Bz, qb = 2 * (Ax * Bx + Az * Bz), qc = Ax * Ax + Az * Az - Dv.x * Dv.x - Dv.z * Dv.z;
        double disc = qb * qb - 4 * qa * qc;
        if (!(disc >= 0) || !(qa > 1e-9)) continue;
        double sq = std::sqrt(disc);
        for (int sg = -1; sg <= 1; sg += 2) {
          double s = (-qb + sg * sq) / (2 * qa);
          double lam = l0 + s * dl, mu = m0 + s * dm;
          if (!(lam > 0.3 && mu > 0.3 && lam < 15 && mu < 15)) continue;
          V3 v = e + di * lam - dj * mu;
          double yaw = std::atan2(v.x, v.z) - std::atan2(Dv.x, Dv.z);
          double cy = std::cos(yaw), sy = std::sin(yaw);
          V3 t = oi + di * lam - RyMul(cy, sy, S[ka]);
          H.push_back({yaw, t.x, t.y, t.z});
        }
      }
    }
}

// Support counts per (hypothesis, station); a ray counts for the station it is most in front of and nearest to.
void Solver::BatchSupport(const std::vector<X4> &H, const std::vector<V3> &S, const std::vector<V3> &Z, const Rays &r,
                          const std::vector<int> &idx, double gate, std::vector<int> &out) const {
  size_t K = S.size();
  out.assign(H.size() * K, 0);
  double cg = std::cos(gate / kDeg);
  std::vector<V3> P(K), Zq(K);
  std::vector<double> cs(K);
  std::vector<char> fr(K);
  for (size_t h = 0; h < H.size(); h++) {
    double c = std::cos(H[h][0]), s = std::sin(H[h][0]);
    V3 t{H[h][1], H[h][2], H[h][3]};
    for (size_t k = 0; k < K; k++) { P[k] = RyMul(c, s, S[k]) + t; Zq[k] = RyMul(c, s, Z[k]); }
    int *o = &out[h * K];
    for (int n : idx) {
      int best = 0;
      double bv = -kInf;
      for (size_t k = 0; k < K; k++) {
        V3 U = P[k] - r.O[n];
        double nn = norm(U);
        cs[k] = dot(U, r.D[n]) / nn;
        fr[k] = dot(U, Zq[k]) > 0.2 * nn;
        double v = fr[k] ? cs[k] : -2;
        if (v > bv) { bv = v; best = (int)k; }
      }
      if (cs[best] > cg && fr[best] && (r.A.empty() || FromStation(r.A[n], P[best], r.O[n], dot_))) o[best]++;
    }
  }
}

bool Solver::Starved(const Rays &r) const {
  if (dim_dots_) return !r.B.empty();
  size_t nb = 0;
  for (char b : r.B) nb += b != 0;
  return !r.B.empty() && r.size() >= kStarvedMin && nb * kStarvedRatio < r.size();
}

Rays Solver::Bright(const Rays &r) const {
  size_t nb = 0;
  for (char b : r.B) nb += b != 0;
  if (r.B.empty() || nb == r.size() || Starved(r)) return r;
  Rays o;
  for (size_t n = 0; n < r.size(); n++) {
    if (!r.B[n]) continue;
    o.T.push_back(r.T[n]); o.G.push_back(r.G[n]); o.O.push_back(r.O[n]); o.D.push_back(r.D[n]);
    o.C.push_back(r.C[n]); o.B.push_back(1); o.A.push_back(r.A[n]);
  }
  return o;
}

// One ray per cell (head 5 cm, direction about 2 deg): a lamp seen from a still head gives few rays; consensus counts
// parallax.
Rays Solver::Thin(const Rays &r) {
  std::unordered_map<CellKey, size_t, CellHash> first;
  std::vector<size_t> keep;
  for (size_t n = 0; n < r.size(); n++)
    if (first.emplace(KeyOf(r.O[n], r.D[n]), n).second) keep.push_back(n);
  Rays o;
  for (size_t n : keep) {
    o.T.push_back(r.T[n]); o.O.push_back(r.O[n]); o.D.push_back(r.D[n]);
    if (!r.B.empty()) o.B.push_back(r.B[n]);
    if (!r.A.empty()) o.A.push_back(r.A[n]);
  }
  return o;
}

int SecondBest(const int *c, size_t K) {
  if (K < 2) return 0;
  int best = 0, sum = 0;
  for (size_t k = 0; k < K; k++) { sum += c[k]; best = std::max(best, c[k]); }
  return sum - best;
}

// The n hypotheses with the most support: without the best station within 1.5 deg (wide) and within INLIER, and at all
// stations within INLIER (near: per station).
static std::vector<X4> Best(const std::vector<X4> &H, const std::vector<int> &wide, const std::vector<int> &near, size_t K,
                            size_t n) {
  std::vector<std::pair<int, size_t>> by;
  for (size_t i = 0; i < H.size(); i++) {
    const int *c = &near[i * K];
    by.push_back({-(wide[i] + SecondBest(c, K) + std::accumulate(c, c + K, 0)), i});
  }
  n = std::min(n, by.size());
  std::partial_sort(by.begin(), by.begin() + n, by.end());
  std::vector<X4> best;
  for (size_t i = 0; i < n; i++) best.push_back(H[by[i].second]);
  return best;
}

// The best hypothesis on the last ACQ_WIN s (ACQ_COLD s before the first alignment): bs thinned support, tight its
// sightings within TIGHT_DEG.
bool Solver::Acquire(double now, X4 &best, int &bs, int &tight) {
  std::vector<std::string> keys;
  std::vector<V3> S, Z;
  Stations(keys, S, Z);
  refused_sa_ = refused_tight_ = -1;
  Rays all = GetRays(std::max(now - (has_x_ ? ACQ_WIN : ACQ_COLD), AcqSince())), r = Bright(all);
  acq_dim_ = r.size() == all.size() && std::count(all.B.begin(), all.B.end(), 0) > 0;
  if (S.size() < 2 || r.size() < kAcqMinRays) return false;
  Rays t = Thin(r);
  std::vector<X4> H;
  Hypotheses(t, S, H);
  std::vector<X4> cand;
  if (has_acq_x_) cand.push_back(acq_x_);
  size_t K = S.size();
  if (!H.empty()) {
    std::vector<int> sub(t.size());
    for (size_t i = 0; i < sub.size(); i++) sub[i] = (int)i;
    size_t ns = std::min<size_t>(t.size(), 400);
    for (size_t i = 0; i < ns; i++) {  // partial Fisher-Yates: a random subset without replacement
      std::uniform_int_distribution<size_t> u(i, sub.size() - 1);
      std::swap(sub[i], sub[u(rng_)]);
    }
    sub.resize(ns);
    std::vector<int> c1;
    BatchSupport(H, S, Z, t, sub, 1.5, c1);
    // Within 1.5 deg, far more than 40 wrong hypotheses can have as much support as the right ones. So those near the
    // most are told apart by what they explain within INLIER too.
    int most = 0;
    for (size_t i = 0; i < H.size(); i++) most = std::max(most, SecondBest(&c1[i * K], K));
    std::vector<X4> close;
    std::vector<int> wide;
    for (size_t i = 0; i < H.size(); i++)
      if (int n = SecondBest(&c1[i * K], K); n >= kAcqClose * most) { close.push_back(H[i]); wide.push_back(n); }
    BatchSupport(close, S, Z, t, sub, INLIER, c1);
    std::vector<X4> top = Best(close, wide, c1, K, 40);
    std::vector<int> every(t.size()), c2;
    for (size_t i = 0; i < every.size(); i++) every[i] = (int)i;
    BatchSupport(top, S, Z, t, every, 1.5, c2);
    wide.clear();
    for (size_t i = 0; i < top.size(); i++) wide.push_back(SecondBest(&c2[i * K], K));
    BatchSupport(top, S, Z, t, every, INLIER, c2);
    for (const X4 &x : Best(top, wide, c2, K, 5)) cand.push_back(x);
  }
  bs = -1;
  int best_tight = -1;  // the best one's sightings within TIGHT_DEG at all stations together
  bool have = false;
  bool refusing = now < refused_until_;
  for (X4 x : cand) {
    for (double gate : {1.5, 0.6}) {
      FitR f = Fit(x, S, Z, r, now, gate, nullptr);
      if (!f.ok) break;
      x = f.x;
    }
    std::vector<int> c, ct;
    Support(x, S, Z, t, INLIER, c);
    Support(x, S, Z, t, TIGHT_DEG, ct);
    int sc = Score(c), all_tight = 0;
    for (int n : ct) all_tight += n;
    if (refusing && Apart(x, refused_x_, S) < kRefuseNear) {  // Realign: the best candidate outside the refused one
      if (sc > refused_sa_) {
        refused_sa_ = sc;
        refused_tight_ = Score(ct);
        refused_best_ = x;
      }
      continue;
    }
    if (sc > bs || (sc == bs && all_tight > kAcqTieTight * best_tight)) {
      best = x;
      bs = sc;
      best_tight = all_tight;
      have = true;
    }
  }
  if (!have || (refusing && refused_sa_ > bs)) return false;  // Realign: another candidate needs the refused one's support
  CheckMirror(best, bs, S, Z, r, t, now);
  if (acq_wait_) return false;
  if (!has_x_ && bs >= TIGHT_N && OneStation(best, S, Z, t)) return false;
  acq_x_ = best; has_acq_x_ = true;
  std::vector<int> c;
  Support(best, S, Z, t, TIGHT_DEG, c);
  tight = Score(c);
  return true;
}

bool Solver::OneStation(const X4 &x, const std::vector<V3> &S, const std::vector<V3> &Z, const Rays &t) {
  Rays r;  // those near a station of x: a lamp elsewhere is one place too, and says nothing about x
  std::vector<V3> P, Zq;
  Predict(x, S, Z, P, Zq);
  for (size_t i = 0; i < t.size(); i++) {
    int k;
    double off;
    Nearest(P, Zq, t.O[i], t.D[i], k, off);
    if (off > GATE || (!t.A.empty() && !FromStation(t.A[i], P[k], t.O[i], dot_))) continue;
    r.T.push_back(t.T[i]); r.O.push_back(t.O[i]); r.D.push_back(t.D[i]);
    if (!t.A.empty()) r.A.push_back(t.A[i]);
  }
  if (r.size() < 2) return false;
  const auto sum = [&](double gate) {
    std::vector<int> c;
    Support(x, S, Z, r, gate, c);
    return std::accumulate(c.begin(), c.end(), 0);
  };
  const int all = sum(INLIER), all_tight = sum(TIGHT_DEG);
  const auto through = [&](V3 p, double gate) {
    const double cg = std::cos(gate / kDeg);
    int n = 0;
    for (size_t i = 0; i < r.size(); i++) n += dot(p - r.O[i], r.D[i]) > cg * norm(p - r.O[i]);
    return n;
  };
  std::mt19937 rng(1);
  std::uniform_int_distribution<size_t> U(0, r.size() - 1);
  for (int k = 0; k < kOneTries; k++) {  // the place where two of the sightings meet
    const size_t i = U(rng), j = U(rng);
    const V3 w = r.O[i] - r.O[j];
    const double b = dot(r.D[i], r.D[j]), d = dot(r.D[i], w), e = dot(r.D[j], w), q = 1 - b * b;
    if (q < kOneAngle) continue;
    const double l = (b * e - d) / q, m = (e - b * d) / q;
    if (!(l > 0.3 && m > 0.3 && l < 15 && m < 15)) continue;
    const V3 p = (r.O[i] + r.D[i] * l + r.O[j] + r.D[j] * m) * 0.5;
    if (through(p, INLIER) >= all && through(p, TIGHT_DEG) > kAcqTieTight * all_tight) {
      if (now_one_) return true;
      now_one_ = true;
      emit_("align.one_station", {FNum("yaw_deg", x[0] * kDeg, 1), FInt("sightings", all), FInt("tight", all_tight),
                                  FInt("one_sightings", through(p, INLIER)), FInt("one_tight", through(p, TIGHT_DEG))});
      return true;
    }
  }
  now_one_ = false;
  return false;
}

bool Solver::OnLamp(const X4 &x, const Rays &r, std::string &which) const {
  std::vector<std::string> keys;
  std::vector<V3> S, Z;
  Stations(keys, S, Z);
  return OnLamp(x, keys, S, Z, r, which);
}

bool Solver::OnLamp(const X4 &x, const std::vector<std::string> &keys, const std::vector<V3> &S, const std::vector<V3> &Z, const Rays &r,
                    std::string &which) const {
  std::vector<V3> P, Zq;
  Predict(x, S, Z, P, Zq);
  std::vector<int> fit(S.size(), 0), big(S.size(), 0);
  for (size_t n = 0; n < r.size(); n++) {
    int k;
    double a;
    Nearest(P, Zq, r.O[n], r.D[n], k, a);
    if (a < INLIER) (FromStation(r.A[n], P[k], r.O[n], dot_) ? fit : big)[k]++;
  }
  for (size_t k = 0; k < S.size(); k++)
    if (big[k] > kLampBeat * fit[k] + kLampBeatMargin) { which = keys[k]; return true; }
  return false;
}

int Solver::ThinnedScore(const X4 &x, double now) {
  std::vector<std::string> keys;
  std::vector<V3> S, Z;
  Stations(keys, S, Z);
  Rays t = Thin(Bright(GetRays(std::max(now - ACQ_WIN, AcqSince()))));
  if (!t.size()) return 0;
  std::vector<int> c;
  Support(x, S, Z, t, INLIER, c);
  return Score(c);
}

}  // namespace lhsync
