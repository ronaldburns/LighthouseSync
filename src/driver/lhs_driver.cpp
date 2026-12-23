// LighthouseSync's additions to the driver (lhs_driver.h).
#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../common/lhs_dots.h"
#include "../common/lhs_fork.h"
#include "../common/lhs_room.h"
#include "json.h"
#include "lhs_driver.h"
#include "net.h"
#include "openvr_driver.h"
#include "sync.h"

namespace lhs {
namespace {

const char *kSection = "driver_questlhsync";

LogFn g_log;
HANDLE g_map;
LhsExtra *g_x;
LhsRoom *g_r;  // the base stations' source (lhs_room.h)

// from the headset link's thread, under g_m
std::mutex g_m;
struct Cam {
  int w = 0, h = 0, used = -1;
  double last = 0;
  int mean = 0, nblobs = 0;
  std::vector<LhsBlob> b;
  long frames = 0, blobs = 0;            // so far
  long frames_at = 0, blobs_at = 0;      // at the last rate update
  double fps = 0, blob_rate = 0;
};
std::map<int, Cam> g_cams;
std::string g_module, g_fw, g_heartbeat, g_caminfo;
double g_heartbeat_t = -1;
long g_lines = 0, g_lines_at = 0;
double g_lps = 0, g_rate_t = 0;

// the camera view (lhs_dots.h), under g_dm. Sync calls OnDots with its own lock held: nothing under g_dm calls Sync
HANDLE g_dmap;
LhsDots *g_d;
std::mutex g_dm;
LhsDotsHead g_dh;                          // what g_d->head holds
std::vector<V3> g_placed, g_facing;        // the base stations in g_dh.serial, headset space; empty: not aligned
std::map<int, std::vector<V3>> g_outline;  // each camera's image outline, directions from the head

void Copy(char *dst, size_t n, const std::string &s) {
  strncpy(dst, s.c_str(), n - 1);
  dst[n - 1] = 0;
}

void Log(const std::string &s) {
  if (g_log) g_log(s);
}

// a field of the headset's hello: "module" in "H QuestLHSync 1 serial=... module=v1.26"
std::string Field(const std::string &h, const char *k) {
  size_t i = h.find(std::string(" ") + k + "=");
  if (i == std::string::npos) return "";
  i += strlen(k) + 2;
  size_t j = h.find(' ', i);
  return h.substr(i, j == std::string::npos ? std::string::npos : j - i);
}

// "F cam seq t_us mean nblobs [x10 y10 npx peak]..." (nblobs -1: a frame without spots, the Quest's long ones)
void OnFrame(double now, const std::string &line) {
  int cam, mean, nb, off = 0;
  unsigned seq;
  long long tus;
  if (sscanf(line.c_str(), "F %d %u %lld %d %d%n", &cam, &seq, &tus, &mean, &nb, &off) < 5) return;
  if (cam < 0 || cam >= 64) return;
  Cam &c = g_cams[cam];
  c.last = now;
  c.mean = mean;
  c.nblobs = nb;
  c.b.clear();
  c.frames++;
  if (nb <= 0) return;
  c.blobs += nb;
  const char *s = line.c_str() + off;
  for (int i = 0; i < nb && (int)c.b.size() < LHS_MAX_BLOBS; i++) {
    int x, y, npx, peak, used = 0;
    if (sscanf(s, " %d %d %d %d%n", &x, &y, &npx, &peak, &used) < 4) break;
    s += used;
    c.b.push_back({(int16_t)std::clamp(x, 0, 32767), (int16_t)std::clamp(y, 0, 32767),
                   (int16_t)std::clamp(npx, 0, 32767), (int16_t)std::clamp(peak, 0, 32767)});
  }
}

// lhsight's start message on the Frame: "I lhsight: XRService 1234, cameras 0 /dev/video2 640x480 bpl 640 ..., 1 ..."
void OnInfo(const std::string &line) {
  size_t k = line.find("lhsight: XRService");
  size_t c = k == std::string::npos ? k : line.find("cameras ", k);
  if (c == std::string::npos) return;
  g_caminfo = line.substr(c + 8);
  size_t a = 0;
  while (a < g_caminfo.size()) {
    size_t b = g_caminfo.find(", ", a);
    std::string one = g_caminfo.substr(a, b == std::string::npos ? std::string::npos : b - a);
    int id, w, h;
    char dev[64];
    if (sscanf(one.c_str(), "%d %63s %dx%d", &id, dev, &w, &h) == 4 && id >= 0 && id < 64 && w > 0 && h > 0) {
      g_cams[id].w = w;
      g_cams[id].h = h;
    }
    if (b == std::string::npos) break;
    a = b + 2;
  }
}

// ---------------------------------------------------------------- the camera view

void Direction(V3 d, float &az, float &el) {
  az = (float)(std::atan2(d.x, -d.z) * kDeg);
  el = (float)(std::atan2(d.y, std::hypot(d.x, d.z)) * kDeg);
}

// the image's outline, clockwise from its top left corner
std::vector<V3> Outline(const Optics &o, int cam) {
  std::vector<V3> e;
  int w, h;
  if (!o.Size(cam, w, h)) return e;
  const int side = LHS_DOTS_EDGE / 4;
  const double cx[5] = {0, w - 1., w - 1., 0, 0}, cy[5] = {0, 0, h - 1., h - 1., 0};
  for (int i = 0; i < side * 4; i++) {
    int k = i / side;
    double f = (double)(i % side) / side;
    V3 at, d;
    if (o.Ray(cam, cx[k] + (cx[k + 1] - cx[k]) * f, cy[k] + (cy[k + 1] - cy[k]) * f, at, d)) e.push_back(d);
  }
  return e;
}

LhsCamView *View(int cam) {
  for (int i = 0; i < g_dh.ncam; i++)
    if (g_dh.cam[i].id == cam) return &g_dh.cam[i];
  if (g_dh.ncam == LHS_DOTS_CAMS) return nullptr;
  LhsCamView &v = g_dh.cam[g_dh.ncam++];
  v = LhsCamView{};
  v.id = cam;
  return &v;
}

void PublishDots() {
  g_dh.seq = InterlockedIncrement((volatile LONG *)&g_d->head.seq);  // odd: writing
  MemoryBarrier();
  memcpy((void *)&g_d->head, &g_dh, sizeof g_dh);
  MemoryBarrier();
  InterlockedIncrement((volatile LONG *)&g_d->head.seq);
}

void OnDots(const Sync::DotFrame &f) {
  std::lock_guard<std::mutex> g(g_dm);
  if (f.cam > INT8_MAX) return;
  LhsCamView *v = View(f.cam);
  M3 Rc;
  V3 tc;
  if (!v || !f.optics->Pose(f.cam, Rc, tc)) return;
  const M3 back = T(f.R * Rc);      // camera <- headset space
  const V3 eye = f.p + f.R * tc;
  v->t = f.pc;
  auto out = g_outline.find(f.cam);
  if (out == g_outline.end()) out = g_outline.emplace(f.cam, Outline(*f.optics, f.cam)).first;
  v->nedge = (int)out->second.size();
  for (int i = 0; i < v->nedge; i++) Direction(f.R * out->second[i], v->edge[i][0], v->edge[i][1]);
  Direction(f.R * V3{0, 0, -1}, g_dh.head_az, g_dh.head_el);
  for (size_t i = 0; i < g_placed.size(); i++) {
    Direction(g_placed[i] - f.p, g_dh.st_az[i], g_dh.st_el[i]);
    V3 c = back * (g_placed[i] - eye);
    LhsAim &a = v->st[i];
    double x, y, n = std::hypot(c.x, c.y);
    a.in_view = f.optics->Pixel(f.cam, c, x, y);
    a.x = (float)(a.in_view ? x + 0.5 : n > 0 ? c.x / n : 0);  // lhsight's pixels have their centres at .5
    a.y = (float)(a.in_view ? y + 0.5 : n > 0 ? c.y / n : -1);
  }
  int64_t n = g_d->n;
  for (size_t di = 0; di < f.dots.size(); di++) {
    const auto &b = f.dots[di];
    const bool lamp = di < f.lamp.size() && f.lamp[di];
    LhsDot &o = g_d->ring[n % LHS_DOTS_RING];
    const int npx = b[2], peak = b[3];
    auto s16 = [](int q) { return (int16_t)std::clamp(q, 0, 32767); };
    o = LhsDot{};
    o.t = f.pc;
    o.x10 = s16(b[0]);
    o.y10 = s16(b[1]);
    o.npx = s16(npx);
    o.peak = s16(peak);
    o.cam = (int8_t)f.cam;
    o.station = -1;
    o.kind = npx > kMaxPx || lamp ? LHS_DOT_LAMP : peak >= kBright ? LHS_DOT_LIGHT : LHS_DOT_DIM;
    // the same rays, gate and size check as the solver's (Sync::Use, Solver::Support)
    V3 at, d, at1, d1, at2, d2;
    const double x = b[0] / 10.0 - 0.5, y = b[1] / 10.0 - 0.5;
    if (f.optics->Ray(f.cam, x, y, at, d)) {
      const V3 D = f.R * d;
      o.aimed = 1;
      Direction(D, o.az, o.el);
      double sr = 0, off = 1e9;
      if (f.optics->Ray(f.cam, x + 1, y, at1, d1) && f.optics->Ray(f.cam, x, y + 1, at2, d2)) sr = npx * norm(cross(d1 - d, d2 - d));
      int k = 0;
      if (!g_placed.empty()) Solver::Nearest(g_placed, g_facing, eye, D, k, off);
      if (npx <= kMaxPx && !lamp && off < Solver::INLIER && FromStation(sr, g_placed[k], eye, f.dot_size)) {
        o.kind = LHS_DOT_STATION;
        o.station = (int8_t)k;
        V3 to = g_placed[k] - eye;
        to = to * (1 / norm(to));
        V3 right = cross(to, V3{0, 1, 0});
        double rn = norm(right);
        right = rn > 1e-6 ? right * (1 / rn) : V3{1, 0, 0};
        o.dx = (float)(dot(D, right) * kDeg);  // under INLIER: the angle is its sine
        o.dy = (float)(dot(D, cross(right, to)) * kDeg);
      }
    }
    MemoryBarrier();
    g_d->n = ++n;
  }
  PublishDots();
}

// where the stations are now, for OnDots. From Tick: the solver's alignment is that thread's
void PlaceStations(const Sync &sync) {
  std::vector<std::string> keys;
  std::vector<V3> P, Z;
  sync.PlacedStations(keys, P, Z);
  std::lock_guard<std::mutex> g(g_dm);
  size_t n = std::min<size_t>(keys.size(), LHS_DOTS_STATIONS);
  g_dh.nst = (int)n;
  for (size_t i = 0; i < LHS_DOTS_STATIONS; i++) Copy(g_dh.serial[i], sizeof g_dh.serial[i], i < n ? keys[i] : "");
  P.resize(std::min(P.size(), n));
  Z.resize(P.size());
  g_dh.aligned = !P.empty();
  g_placed = std::move(P);
  g_facing = std::move(Z);
}

// ---------------------------------------------------------------- settings

struct Settings {
  bool any_hmd = false, gravity = true, steady = true, record = false;
  std::string host, headset;
};

// as the driver's ReadSettings takes them: gravity and steadyStations are on when unset
Settings ReadSettings() {
  Settings r;
  auto *s = vr::VRSettings();
  if (!s) return r;
  vr::EVRSettingsError e = vr::VRSettingsError_None;
  bool v = s->GetBool(kSection, "anyHmd", &e);
  r.any_hmd = e == vr::VRSettingsError_None && v;
  v = s->GetBool(kSection, "gravity", &e);
  r.gravity = e != vr::VRSettingsError_None || v;
  v = s->GetBool(kSection, "steadyStations", &e);
  r.steady = e != vr::VRSettingsError_None || v;
  v = s->GetBool(kSection, "record", &e);
  r.record = e == vr::VRSettingsError_None && v;
  char b[512] = "";
  s->GetString(kSection, "host", b, sizeof b, &e);
  if (e == vr::VRSettingsError_None) r.host = b;
  b[0] = 0;
  s->GetString(kSection, "headset", b, sizeof b, &e);
  if (e == vr::VRSettingsError_None) r.headset = b;
  return r;
}

// a setting the dashboard changed: saved to steamvr.vrsettings, and applied now where the driver can
void HandleRequest(const std::function<void()> &reload) {
  int seq = g_x->req_seq;
  if (seq == g_x->ack_seq) return;
  MemoryBarrier();
  char key[sizeof g_x->req_key], value[sizeof g_x->req_value];
  memcpy(key, g_x->req_key, sizeof key);
  memcpy(value, g_x->req_value, sizeof value);
  key[sizeof key - 1] = 0;
  value[sizeof value - 1] = 0;
  // live: what ReadSettings applies while running. anyHmd is read when SteamVR's headset turns up, and steadyStations
  // hooks SteamVR's lighthouse driver at start
  static const struct { const char *key; bool is_bool, live; } kKeys[] = {
      {"host", false, true},  {"headset", false, true},       {"gravity", true, true},
      {"record", true, true}, {"steadyStations", true, false}, {"anyHmd", true, false}};
  std::string ack;
  auto *s = vr::VRSettings();
  const auto *k = std::find_if(std::begin(kKeys), std::end(kKeys), [&](const auto &e) { return !strcmp(e.key, key); });
  if (k == std::end(kKeys)) {
    ack = std::string("Unknown setting ") + key;
  } else if (!s) {
    ack = "SteamVR's settings aren't available";
  } else {
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    if (k->is_bool) s->SetBool(kSection, key, !strcmp(value, "1") || !strcmp(value, "true"), &e);
    else s->SetString(kSection, key, value, &e);
    if (e != vr::VRSettingsError_None) {
      ack = "SteamVR didn't save it (" + std::string(s->GetSettingsErrorNameFromEnum(e)) + ")";
    } else {
      if (k->live) reload();
      ack = k->live ? "Saved" : "Saved. Restart SteamVR to apply it";
      Log(std::string("setting ") + key + " = \"" + value + "\" (from the dashboard)");
    }
  }
  Copy(g_x->ack, sizeof g_x->ack, ack);
  MemoryBarrier();
  g_x->ack_seq = seq;
}

}  // namespace

void Init(LogFn log) {
  g_log = std::move(log);
  g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(LhsExtra), LHS_SHM_NAME);
  if (g_map) g_x = (LhsExtra *)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LhsExtra));
  if (g_x) {
    memset((void *)g_x, 0, sizeof(LhsExtra));
    g_x->magic = LHS_MAGIC;
    g_x->version = LHS_SHM_VERSION;
    Copy(g_x->driver_version, sizeof g_x->driver_version, LHS_VERSION);
    Copy(g_x->repo, sizeof g_x->repo, LHS_REPO);
    g_x->connected_for = g_x->heartbeat_age = -1;
  }
  static HANDLE rmap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(LhsRoom), LHS_ROOM_NAME);
  if (rmap) g_r = (LhsRoom *)MapViewOfFile(rmap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LhsRoom));
  if (g_r) {
    memset((void *)g_r, 0, sizeof(LhsRoom));
    g_r->magic = LHS_ROOM_MAGIC;
    g_r->version = LHS_ROOM_VERSION;
  }
  g_dmap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(LhsDots), LHS_DOTS_NAME);
  if (g_dmap) g_d = (LhsDots *)MapViewOfFile(g_dmap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(LhsDots));
  if (g_d) {
    memset((void *)g_d, 0, sizeof(LhsDots));
    g_dh.magic = LHS_DOTS_MAGIC;
    g_dh.version = LHS_DOTS_VERSION;
    PublishDots();
  }
  // An update from the dashboard renames the files SteamVR has open aside (*.lhs-old), as they can't be replaced
  // while in use. Nothing has them open any more
  HMODULE mod = nullptr;
  wchar_t path[MAX_PATH];
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCWSTR)&Init, &mod) &&
      GetModuleFileNameW(mod, path, MAX_PATH)) {
    std::error_code ec;
    for (auto &f : std::filesystem::directory_iterator(std::filesystem::path(path).parent_path(), ec))
      if (f.path().extension().wstring().rfind(L".lhs-old", 0) == 0) std::filesystem::remove(f.path(), ec);  // and .lhs-old2...
  }
  Log(std::string(LHS_NAME " ") + LHS_VERSION + " (updates from github.com/" + LHS_REPO + ")");
}

void Watch(Sync &sync) {
  if (g_d) sync.on_dots = OnDots;
}

void OnRoom(double now, const OpenhouseRoom::State &s, Sync &sync) {
  static double last = -1;
  if (!g_r || (last >= 0 && now - last < 0.25)) return;
  last = now;
  LhsRoom o{};
  o.source = s.room ? LHS_ROOM_OPENHOUSE : LHS_ROOM_STEAMVR;
  o.updated = now;
  o.settled = s.settled;
  o.levelled = s.levelled;
  o.still_for = s.still_for;
  o.moves = (int64_t)s.moves;
  o.spot_unsettled = sync.spots().unsettled;
  {
    std::lock_guard<std::mutex> g(g_m);
    Copy(o.headset_fw, sizeof o.headset_fw, g_fw);
  }
  if (s.room) {
    Copy(o.room, sizeof o.room, std::string(s.room->room, strnlen(s.room->room, sizeof s.room->room)));
    for (int i = 0; i < s.room->count && i < OPENHOUSE_ROOM_MAX_BASES && o.nst < LHS_ROOM_STATIONS; i++) {
      const openhouse_room_base &b = s.room->bases[i];
      const std::string serial(b.serial, strnlen(b.serial, sizeof b.serial));
      LhsRoomStation &t = o.st[o.nst++];
      Copy(t.serial, sizeof t.serial, serial);
      t.visible = b.visible != 0;
      t.placed = b.placed != 0;
      t.used = s.used->count(serial) != 0;
      t.origin = b.origin != 0;
      t.sigma = b.placed ? b.sigma : -1;
    }
  } else {
    for (auto &kv : *s.used) {
      if (o.nst == LHS_ROOM_STATIONS) break;
      LhsRoomStation &t = o.st[o.nst++];
      Copy(t.serial, sizeof t.serial, kv.first);
      t.visible = t.placed = t.used = 1;
      t.sigma = -1;
    }
  }
  InterlockedIncrement((volatile LONG *)&g_r->seq);  // odd: writing
  MemoryBarrier();
  const size_t from = offsetof(LhsRoom, source);
  memcpy((char *)g_r + from, (const char *)&o + from, sizeof o - from);
  MemoryBarrier();
  InterlockedIncrement((volatile LONG *)&g_r->seq);
}

void OnLine(double now, const std::string &line) {
  if (line.size() < 2 || line[1] != ' ') return;
  std::lock_guard<std::mutex> g(g_m);
  g_lines++;
  switch (line[0]) {
    case 'F': OnFrame(now, line); break;
    case 'T':
      g_heartbeat = line.substr(2);
      g_heartbeat_t = now;
      break;
    case 'I': OnInfo(line); break;
    case 'H':  // a new stream, maybe another headset
      g_module = Field(line, "module");
      g_fw = Field(line, "fw");
      std::replace(g_fw.begin(), g_fw.end(), '_', ' ');
      g_cams.clear();
      g_heartbeat.clear();
      g_caminfo.clear();
      g_heartbeat_t = -1;
      break;
  }
}

void OnCalibration(const std::string &json) {
  JVal root;
  if (!JParse(json, root)) return;
  Optics optics;
  bool have = optics.Load(json, nullptr);
  {  // maybe another headset's cameras
    std::lock_guard<std::mutex> g(g_dm);
    g_outline.clear();
    g_dh.ncam = 0;
  }
  std::lock_guard<std::mutex> g(g_m);
  auto size = [&](int id, int w, int h) {
    if (id < 0 || id >= kMaxCam || w <= 0 || h <= 0) return;
    g_cams[id].w = w;
    g_cams[id].h = h;
    if (have) g_cams[id].used = optics.Used(id) ? 1 : 0;
  };
  // the Steam Frame's: xrservice.json's cameras, in camera order
  const JVal *xr = root.get("xrservice"), *cams = xr ? xr->get("cameras") : nullptr;
  if (cams && cams->t == JVal::Arr)
    for (size_t i = 0; i < cams->a.size(); i++) {
      const JVal *w = cams->a[i].get("width"), *h = cams->a[i].get("height");
      if (w && h) size((int)i, (int)w->num(), (int)h->num());
    }
  // a rooted Pico 4's: "cameras", each with an id, w and h
  if (const JVal *list = root.get("cameras"); list && list->t == JVal::Arr)
    for (auto &c : list->a) {
      const JVal *id = c.get("id"), *w = c.get("w"), *h = c.get("h");
      if (id && w && h) size((int)id->num(-1), (int)w->num(), (int)h->num());
    }
  // Meta's, the Galaxy XR's and the Pico 4 Ultra's: CameraCalibration entries with an Id and an ImageSize
  for (const char *key : {"CameraCalibration", "GxrCameraCalibration", "PicoCameraCalibration"}) {
    const JVal *list = root.get(key);
    if (!list || list->t != JVal::Arr) continue;
    for (auto &c : list->a) {
      const JVal *id = c.get("Id"), *sz = c.get("ImageSize");
      if (!id || !sz) continue;
      auto v = sz->nums();
      if (v.size() >= 2) size(id->t == JVal::Str ? atoi(id->s.c_str()) : (int)id->num(-1), (int)v[0], (int)v[1]);
    }
  }
}

void Tick(double now, Sync &sync, const HeadsetLink &link, const std::function<void()> &reload) {
  if (!g_x) return;
  HandleRequest(reload);
  if (g_d) PlaceStations(sync);
  static double last_pub = 0, last_read = -10;
  static Settings settings;
  if (now - last_pub < 0.25) return;
  last_pub = now;
  if (now - last_read >= 1) {  // also picks up edits to steamvr.vrsettings while SteamVR runs
    last_read = now;
    settings = ReadSettings();
  }
  Sync::Spots sp = sync.spots();
  bool connected = link.state() == HeadsetLink::kConnected;
  double since = link.connected_at();

  std::lock_guard<std::mutex> g(g_m);
  if (now - g_rate_t >= 1) {
    double dt = g_rate_t > 0 ? now - g_rate_t : 0;
    for (auto &kv : g_cams) {
      Cam &c = kv.second;
      c.fps = dt > 0 ? (c.frames - c.frames_at) / dt : 0;
      c.blob_rate = dt > 0 ? (c.blobs - c.blobs_at) / dt : 0;
      c.frames_at = c.frames;
      c.blobs_at = c.blobs;
    }
    g_lps = dt > 0 ? (g_lines - g_lines_at) / dt : 0;
    g_lines_at = g_lines;
    g_rate_t = now;
  }
  LhsExtra *x = g_x;
  InterlockedIncrement((volatile LONG *)&x->seq);  // odd: writing
  MemoryBarrier();
  x->updated = now;
  Copy(x->module_version, sizeof x->module_version, g_module);
  x->connected_for = connected && since > 0 ? now - since : -1;
  x->lines_per_s = connected ? g_lps : 0;
  x->heartbeat_age = g_heartbeat_t >= 0 ? now - g_heartbeat_t : -1;
  Copy(x->heartbeat, sizeof x->heartbeat, g_heartbeat);
  Copy(x->camera_info, sizeof x->camera_info, g_caminfo);
  x->spot_frames = sp.frames;
  x->spot_seen = sp.seen;
  x->spot_used = sp.used;
  x->spot_still = sp.still;
  x->spot_fast = sp.fast;
  x->spot_big = sp.big;
  x->spot_other = sp.other;
  x->spot_dim = sp.dim;
  int n = 0;
  for (auto &kv : g_cams) {
    if (n == LHS_MAX_CAM) break;
    const Cam &c = kv.second;
    LhsCam &o = x->cam[n++];
    o.id = kv.first;
    o.w = c.w;
    o.h = c.h;
    const int copy = sync.CopyOf(kv.first);
    o.used = copy >= 0 ? LHS_CAM_COPY + copy : c.used;
    o.last = c.last;
    o.fps = c.fps;
    o.blob_rate = c.blob_rate;
    o.mean = c.mean;
    o.nblobs = c.nblobs;
    o.nb = (int)c.b.size();
    if (o.nb) memcpy(o.b, c.b.data(), o.nb * sizeof(LhsBlob));
  }
  x->ncam = n;
  x->any_hmd = settings.any_hmd;
  x->gravity = settings.gravity;
  x->steady = settings.steady;
  x->record = settings.record;
  Copy(x->host, sizeof x->host, settings.host);
  Copy(x->headset_pref, sizeof x->headset_pref, settings.headset);
  MemoryBarrier();
  InterlockedIncrement((volatile LONG *)&x->seq);
}

}  // namespace lhs
