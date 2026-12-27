// The camera level: a tilt of the reference frame fitted from the sightings.
#include "core/solve/solver.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <unordered_map>

#include "core/math/linalg.h"
#include "core/solve/body.h"
#include "core/solve/constants.h"
#include "core/solve/identity.h"
#include "core/solve/rays.h"

namespace lhsync {

// The 4-DOF fit with the stations also tilted about pivot, on the same sightings.
// Above about 5 deg of tilt the 4-DOF fit holds two stations and misses the others by more than 6 deg: a first gate of
// LEVEL_WIDE takes those in. It takes in lamps near the stations as well, so the narrow one goes first, and a tilt the
// narrow one would have found is not believed from the wide one.
bool Solver::Level(V3 pivot, LevelR &out) {
  if (LevelFrom({6.0, GATE, 0.6}, pivot, out)) return true;
  return LevelFrom({LEVEL_WIDE, 6.0, GATE, 0.6}, pivot, out) && RotDeg(out.tilt) >= LEVEL_WIDE_MIN;
}

bool Solver::LevelFrom(const std::vector<double> &gates, V3 pivot, LevelR &out) {
  if (!has_x_) return false;
  std::vector<std::string> keys;
  std::vector<V3> S0, Z0;
  Stations(keys, S0, Z0);
  if ((int)S0.size() < LEVEL_STATIONS) return false;
  const double now = seen_;
  Rays r = GetRays(std::max(now - WIN, since_));
  X4 x = x_;
  M3 L;
  std::vector<V3> S(S0.size()), Z(Z0.size());
  auto level = [&] {
    for (size_t k = 0; k < S0.size(); k++) { S[k] = pivot + L * (S0[k] - pivot); Z[k] = L * Z0[k]; }
  };
  FitR f;
  for (double gate : gates) {
    level();
    f = Fit(x, S, Z, r, now, gate, nullptr, &pivot, DimGate());
    if (!f.ok) return false;
    x = f.x;
    L = f.tilt * L;
  }
  if (!f.cond) return false;
  level();
  std::vector<int> cells;
  Support(x, S, Z, Thin(r), INLIER, cells);
  int held = 0;
  for (int c : cells) held += c >= LEVEL_CELLS;
  std::vector<V3> P, Zq;
  Predict(x, S, Z, P, Zq);
  std::vector<double> in;
  for (size_t n = 0; n < r.size(); n++) {
    int k; double a;
    Nearest(P, Zq, r.O[n], r.D[n], k, a);
    if (a < INLIER) in.push_back(a);
  }
  if (held < LEVEL_STATIONS || in.empty()) return false;
  double med = Median(in);
  if (med > LEVEL_MED) return false;
  std::vector<V3> ts;  // the tilt step of each time slice, rotation vector (rad)
  double t0 = r.T.front(), t1 = r.T.back();
  for (int q = 0; q < LEVEL_SLICES; q++) {
    double a = t0 + (t1 - t0) * q / LEVEL_SLICES, b = t0 + (t1 - t0) * (q + 1) / LEVEL_SLICES;
    Rays s;
    for (size_t n = 0; n < r.size(); n++)
      if (r.T[n] >= a && (r.T[n] < b || q == LEVEL_SLICES - 1)) {
        s.T.push_back(r.T[n]); s.G.push_back(r.G[n]); s.O.push_back(r.O[n]); s.D.push_back(r.D[n]);
        s.C.push_back(r.C[n]); s.B.push_back(r.B[n]); s.A.push_back(r.A[n]);
      }
    if (s.size() < LEVEL_SLICE_RAYS) continue;
    FitR g = Fit(x, S, Z, s, now, 0.6, nullptr, &pivot, DimGate());
    if (!g.ok) continue;
    const M3 &R = g.tilt;
    ts.push_back(V3{R.m[2][1] - R.m[1][2], R.m[0][2] - R.m[2][0], R.m[1][0] - R.m[0][1]} * 0.5);
  }
  if ((int)ts.size() < LEVEL_SLICES_MIN) return false;
  V3 m{};
  for (const V3 &t : ts) m += t;
  m = m * (1.0 / (double)ts.size());
  double v = 0;
  for (const V3 &t : ts) v += dot(t - m, t - m);
  out.x = x;
  out.tilt = L;
  out.stations = held;
  out.med = med;
  out.sd = std::sqrt(v / (double)(ts.size() - 1) / (double)ts.size());
  return true;
}

int Solver::StationsFit(double now) {
  if (!has_x_) return 0;
  std::vector<std::string> keys;
  std::vector<V3> S, Z;
  Stations(keys, S, Z);
  std::vector<int> cells;
  Support(x_, S, Z, Thin(Bright(GetRays(std::max(now - ACQ_COLD, since_)))), INLIER, cells);
  return (int)std::count_if(cells.begin(), cells.end(), [](int c) { return c >= LEVEL_CELLS; });
}

bool Solver::FindLevel(double now, V3 pivot, LevelR &out, int &support, const M3 *also) {
  std::vector<std::string> keys;
  std::vector<V3> S0, Z0;
  Stations(keys, S0, Z0);
  const size_t K = S0.size();
  if (K < (size_t)LEVEL_STATIONS) return false;
  const Rays r = Thin(Bright(GetRays(std::max(now - ACQ_COLD, since_))));
  if (r.size() < kAcqMinRays) return false;
  struct Own {  // random numbers of its own: what Acquire comes to doesn't depend on whether this ran
    std::mt19937_64 &a, &b;
    Own(std::mt19937_64 &a, std::mt19937_64 &b) : a(a), b(b) { std::swap(a, b); }
    ~Own() { std::swap(a, b); }
  } own(rng_, find_rng_);
  // Every other call starts from the level as it is, the ones between from 5 deg off it six ways, then 10 deg eight ways. After
  // one that found something, the next starts from there too.
  const int n = find_n_++;
  M3 L0;
  if (n % 2) {
    const int k = n / 2 % 14;
    const double by = (k < 6 ? 5 : 10) / kDeg, way = k < 6 ? k * kPi / 3 : (k - 6) * kPi / 4;
    L0 = Tilt(by * std::cos(way), by * std::sin(way));
  } else if (also && n % 4 == 2) {
    L0 = *also;
  }
  std::vector<V3> S(K), Z(K);
  auto level = [&](const M3 &L) {
    for (size_t k = 0; k < K; k++) { S[k] = pivot + L * (S0[k] - pivot); Z[k] = L * Z0[k]; }
  };
  level(L0);
  std::vector<X4> H;
  Hypotheses(r, S, H, 1500);
  if (H.empty()) return false;
  std::vector<int> sub(r.size()), c;
  for (size_t i = 0; i < sub.size(); i++) sub[i] = (int)i;
  std::shuffle(sub.begin(), sub.end(), rng_);
  sub.resize(std::min<size_t>(sub.size(), 250));
  BatchSupport(H, S, Z, r, sub, FIND_GATE, c);
  std::vector<std::pair<int, size_t>> by;
  for (size_t i = 0; i < H.size(); i++) by.push_back({-SecondBest(&c[i * K], K), i});
  std::sort(by.begin(), by.end());
  std::vector<X4> start;
  for (auto &b : by) {
    if (start.size() >= FIND_TRY) break;
    const X4 &x = H[b.second];
    if (std::none_of(start.begin(), start.end(), [&](const X4 &o) { return Apart(x, o, S) < kFindApart; })) start.push_back(x);
  }
  struct Found { X4 x; M3 L; int score; double med; int held; std::vector<V3> at; };
  std::vector<Found> found;
  for (X4 x : start) {
    M3 L = L0;
    FitR f;
    for (double gate : {6.0, 3.0, 1.5, 0.6}) {
      level(L);
      f = Fit(x, S, Z, r, now, gate, nullptr, &pivot, DimGate());
      if (!f.ok) break;
      x = f.x;
      L = f.tilt * L;
      if (gate == 3) {  // most of them end here
        level(L);
        Support(x, S, Z, r, 1.5, c);
        f.ok = std::count_if(c.begin(), c.end(), [](int n) { return n >= 2; }) >= LEVEL_STATIONS;
        if (!f.ok) break;
      }
    }
    if (!f.ok || !f.cond) continue;
    level(L);
    Support(x, S, Z, r, INLIER, c);
    int held = 0;
    for (int n : c) held += n >= LEVEL_CELLS;
    std::string lamp;
    if (held < LEVEL_STATIONS || MotionDenies(x) || OnLamp(x, keys, S, Z, r, lamp)) continue;
    std::vector<V3> P, Zq;
    Predict(x, S, Z, P, Zq);
    if (now < refused_until_) {
      double apart = 0;
      std::vector<V3> Pr, Zr;
      Predict(refused_x_, S0, Z0, Pr, Zr);
      for (size_t k = 0; k < K; k++) apart = std::max(apart, norm(P[k] - Pr[k]));
      if (apart < kRefuseNear) continue;
    }
    std::vector<double> in;
    for (size_t n = 0; n < r.size(); n++) {
      int k; double a;
      Nearest(P, Zq, r.O[n], r.D[n], k, a);
      if (a < INLIER) in.push_back(a);
    }
    found.push_back({x, L, Score(c), Median(in), held, P});
  }
  if (found.empty()) return false;
  auto best = std::max_element(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.score < b.score; });
  if (best->score < FIND_SCORE * (Starved(r) ? 2 : 1) || best->med > LEVEL_MED) return false;
  for (const Found &f : found) {  // another one that puts the stations elsewhere and fits half as well: not sure
    double apart = 0;
    for (size_t k = 0; k < K; k++) apart = std::max(apart, norm(f.at[k] - best->at[k]));
    if (apart > kMirrorSame && f.score * kBeat > best->score) return false;
  }
  out.x = best->x;
  out.tilt = best->L;
  out.stations = best->held;
  out.med = best->med;
  out.sd = 0;
  support = best->score;
  find_n_ = n;
  return true;
}

// Two stations: a tilt about the line through them moves neither; a tilt across it raises one and lowers the other.
bool Solver::LevelAxis(V3 pivot, V3 axis, AxisR &out) {
  if (!has_x_) return false;
  std::vector<std::string> keys;
  std::vector<V3> S0, Z0;
  Stations(keys, S0, Z0);
  if (S0.size() < 2) return false;
  const double now = seen_;
  Rays r = GetRays(std::max(now - WIN, since_));
  if (r.size() < 200) return false;
  auto fit = [&](const Rays &rr, double &th, double *med) {
    X4 x = x_;
    double t = 0;
    std::vector<V3> S(S0.size()), Z(Z0.size());
    for (double gate : {GATE, 0.6}) {
      M3 L = Tilt(t * axis.x, t * axis.z);
      for (size_t k = 0; k < S0.size(); k++) { S[k] = pivot + L * (S0[k] - pivot); Z[k] = L * Z0[k]; }
      FitR f = Fit(x, S, Z, rr, now, gate, nullptr, &pivot, DimGate(), &axis);
      if (!f.ok) return false;
      x = f.x;
      t += f.theta;
    }
    th = t;
    if (med) {  // each station seen from LEVEL_CELLS (head, direction) cells
      M3 L = Tilt(t * axis.x, t * axis.z);
      for (size_t k = 0; k < S0.size(); k++) { S[k] = pivot + L * (S0[k] - pivot); Z[k] = L * Z0[k]; }
      std::vector<int> cells;
      Support(x, S, Z, Thin(rr), INLIER, cells);
      for (int c : cells)
        if (c < LEVEL_CELLS) return false;
      std::vector<V3> P, Zq;
      Predict(x, S, Z, P, Zq);
      std::vector<double> in;
      for (size_t n = 0; n < rr.size(); n++) {
        int k;
        double a;
        Nearest(P, Zq, rr.O[n], rr.D[n], k, a);
        if (a < INLIER) in.push_back(a);
      }
      if (in.empty()) return false;
      *med = Median(in);
    }
    return true;
  };
  if (!fit(r, out.theta, &out.med) || out.med > LEVEL_MED) return false;
  std::vector<double> ts;
  double t0 = r.T.front(), t1 = r.T.back();
  for (int q = 0; q < 4; q++) {
    Rays s;
    for (size_t n = 0; n < r.size(); n++)
      if (r.T[n] >= t0 + (t1 - t0) * q / 4 && r.T[n] < t0 + (t1 - t0) * (q + 1) / 4 + (q == 3 ? 1 : 0)) {
        s.T.push_back(r.T[n]); s.G.push_back(r.G[n]); s.O.push_back(r.O[n]); s.D.push_back(r.D[n]);
        s.C.push_back(r.C[n]); s.B.push_back(r.B[n]); s.A.push_back(r.A[n]);
      }
    double th;
    if (s.size() >= 50 && fit(s, th, nullptr)) ts.push_back(th);
  }
  out.slices = (int)ts.size();
  if (ts.size() < 3) return false;
  double m = 0, v = 0;
  for (double t : ts) m += t;
  m /= ts.size();
  for (double t : ts) v += (t - m) * (t - m);
  out.sd = std::sqrt(v / (ts.size() - 1) / ts.size());
  return true;
}

void Solver::Relevel(const X4 &x) {
  for (Other &o : other_) {  // each stays where it was from x_
    const double yaw = o.x[0] - x_[0];
    o.x = Moved(x, yaw, V3{o.x[1], o.x[2], o.x[3]} - Ry(yaw) * V3{x_[1], x_[2], x_[3]});
  }
  x_ = anchor_ = x;
  has_x_ = has_anchor_ = true;
  last_.can = false;
  has_acq_x_ = false;  // the acquisition candidate belongs to the stations before the level
}

}  // namespace lhsync
