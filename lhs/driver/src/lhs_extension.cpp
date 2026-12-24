// LighthouseSync's side of the SteamVR driver: what LHSync's service sees, for the dashboard (lhs/dashboard), and what
// the dashboard asks for. LHSync builds it in with -DLHSYNC_LOCAL_DIR=<root>/lhs/driver (hosts/steamvr/local_sources.h).
//
// The dashboard reads four shared memories, each under a seqlock (seq odd while writing): qlhs_status.h, lhs_fork.h,
// lhs_dots.h and lhs_room.h.
#include "hosts/steamvr/local_sources.h"

#ifdef _WIN32
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/link/protocol.h"
#include "core/rig/rig.h"
#include "core/solve/solver.h"
#include "lhs/common/lhs_dots.h"
#include "lhs/common/lhs_fork.h"
#include "lhs/common/lhs_room.h"
#include "hosts/steamvr/openvr_sdk.h"
#include "lhs/common/qlhs_status.h"
#include "lhs/driver/src/old_state.h"
#include "platform/paths.h"
#include "platform/shared_memory.h"
#include "service/headset_link.h"
#include "service/stations/openhouse_room.h"
#include "service/status_message.h"

#ifndef LHS_OPENHOUSE_ROOM  // the tests have one of their own
#define LHS_OPENHOUSE_ROOM platform::OpenHouseRoomMappingName()
#endif

namespace lhsync {
namespace {

constexpr double kPublishEvery = 0.25;  // s

template <size_t N>
void Copy(char (&dst)[N], const std::string &s) {
  const size_t n = std::min(N - 1, s.size());
  std::memcpy(dst, s.data(), n);
  std::memset(dst + n, 0, N - n);
}

// A struct in shared memory with a seqlock. The mapping stays until SteamVR ends, as the dashboard may have it open.
template <class T>
class Shared {
 public:
  explicit Shared(const wchar_t *name) {
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(T), name);
    if (h) p_ = (T *)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(T));
    if (p_) std::memset((void *)p_, 0, sizeof(T));
  }
  explicit operator bool() const { return p_ != nullptr; }
  T *operator->() const { return p_; }
  static void Begin(volatile int32_t &seq) {
    InterlockedIncrement((volatile LONG *)&seq);
    MemoryBarrier();
  }
  static void End(volatile int32_t &seq) {
    MemoryBarrier();
    InterlockedIncrement((volatile LONG *)&seq);
  }

 private:
  T *p_ = nullptr;
};

void Direction(V3 d, float &az, float &el) {
  az = (float)(std::atan2(d.x, -d.z) * kDeg);
  el = (float)(std::atan2(d.y, std::hypot(d.x, d.z)) * kDeg);
}

// the image's outline, clockwise from its top left corner: directions from the head
std::vector<V3> Outline(const CameraRig &rig, int cam) {
  std::vector<V3> e;
  const double w = rig.cams[cam].w, h = rig.cams[cam].h;
  const int side = LHS_DOTS_EDGE / 4;
  const double cx[5] = {0, w - 1, w - 1, 0, 0}, cy[5] = {0, 0, h - 1, h - 1, 0};
  for (int i = 0; i < side * 4; i++) {
    const int k = i / side;
    const double f = (double)(i % side) / side;
    V3 at, d;
    if (rig.Ray(cam, cx[k] + (cx[k + 1] - cx[k]) * f, cy[k] + (cy[k + 1] - cy[k]) * f, at, d)) e.push_back(d);
  }
  return e;
}

// "10.0.0.5, 10.0.0.6" to its parts
std::vector<std::string> Split(const std::string &s) {
  std::vector<std::string> out;
  std::string one;
  for (char c : s + ",") {
    if (c == ',' || c == ';' || c == ' ') {
      if (!one.empty()) out.push_back(one);
      one.clear();
    } else {
      one += c;
    }
  }
  return out;
}

int State(const std::string &s) {
  static const struct { const char *name; int state; } kStates[] = {
      {"no_hmd", QLHS_NO_HMD},           {"lighthouse_hmd", QLHS_WIRED}, {"disabled", QLHS_DISABLED},
      {"searching", QLHS_SEARCHING},     {"connecting", QLHS_CONNECTING}, {"part_error", QLHS_NO_CAMERAS},
      {"no_cameras", QLHS_NO_CAMERAS},   {"no_stations", QLHS_NO_STATIONS}, {"settling", QLHS_ACQUIRING},
      {"acquiring", QLHS_ACQUIRING},     {"aligned", QLHS_LOCKED}};
  for (auto &e : kStates)
    if (s == e.name) return e.state;
  return QLHS_STARTING;
}

class Dashboard : public ServiceExtension {
 public:
  Dashboard() {
    if (status_) {
      status_->version = QLHS_VERSION;
      status_->magic = QLHS_MAGIC;
    }
    if (extra_) {
      extra_->version = LHS_SHM_VERSION;
      Copy(extra_->driver_version, LHS_VERSION);
      Copy(extra_->repo, LHS_REPO);
      extra_->connected_for = extra_->heartbeat_age = -1;
      extra_->magic = LHS_MAGIC;
    }
    if (room_) {
      room_->version = LHS_ROOM_VERSION;
      room_->magic = LHS_ROOM_MAGIC;
    }
    if (dots_) {
      head_.magic = LHS_DOTS_MAGIC;
      head_.version = LHS_DOTS_VERSION;
      PublishDots();
    }
    RemoveOldFiles();
    TakeOldSettings();
  }

  void OnStart(Engine &engine, const std::string &data_dir) override {
    lhs::TakeOldHeadsets(data_dir);  // the engine reads them once it knows the headset
    if (dots_) engine.SetOnDots([this](const DotFrame &f) { OnDots(f); });
  }

  // The dashboard wakes the base stations and offers updates, headset or not
  bool AppWithHost() const override { return true; }

  // ---- the headset's lines (link thread)
  void OnLine(double now, const std::string &line) override {
    std::lock_guard<std::mutex> g(line_m_);
    lines_++;
    if (line.size() < 2 || line[1] != ' ') return;
    if (line[0] == 'F') {
      CameraFrame f;
      if (!ParseFrame(line.c_str(), f) || f.cam < 0 || f.cam >= kMaxCam) return;
      Camera &c = cams_[f.cam];
      c.last = now;
      c.frames++;
      c.mean = f.mean10;
      c.nblobs = f.nblobs;
      c.spots += std::max(0, f.nblobs);
      c.b.clear();
      for (const Spot &s : f.spots) {
        if (c.b.size() == LHS_MAX_BLOBS) break;
        c.b.push_back({Clamp16(s.x10), Clamp16(s.y10), Clamp16(s.npx), Clamp16(s.peak)});
      }
    } else if (line[0] == 'T') {
      heartbeat_ = line.substr(2);
      heartbeat_t_ = now;
    } else if (line[0] == 'H') {  // a new stream, maybe another headset
      cams_.clear();
      heartbeat_.clear();
      heartbeat_t_ = -1;
      std::lock_guard<std::mutex> d(dots_m_);
      outline_.clear();
      head_.ncam = 0;
    } else if (line[0] == 'C') {
      std::lock_guard<std::mutex> d(dots_m_);
      outline_.clear();
    }
  }

  void OnEvent(double, const std::string &text) override {
    std::lock_guard<std::mutex> g(log_m_);
    log_[log_n_++ % 8] = text;
  }

  // ---- 20 times a second (worker thread)
  void OnTick(double now, Engine &engine, const LinkStatus &link, const StationSnapshot &stations,
              const std::map<std::string, std::string> &serial_of) override {
    if (dots_) PlaceStations(engine, serial_of);
    if (now - published_ < kPublishEvery) return;
    published_ = now;
    if (room_) PublishRoom(now, engine, link, stations, serial_of);
    if (extra_) PublishExtra(now, engine, link);
  }

  // ---- 4 times a second (worker thread)
  void OnStatus(double now, const StatusInput &in) override {
    in_ = Kept{in.settings, in.ships, in.warnings, in.relay_error, in.engine.level_source, in.engine.tilt_deg,
               in.engine.level_sd_deg};
    if (!status_) return;
    const EngineStatus &e = in.engine;
    QlhsStatus o{};
    o.state = e.paused && in.state == "paused" ? (e.locked ? QLHS_LOCKED : QLHS_ACQUIRING) : State(in.state);
    o.updated = now;
    Copy(o.hmd, in.hmd.model);
    Copy(o.hmd_system, in.hmd.streamer);
    const bool connected = in.link.state == LinkState::Connected || in.link.state == LinkState::Connecting;
    if (connected) {
      Copy(o.headset, in.link.model);
      Copy(o.headset_addr, in.link.address);
      Copy(o.headset_fw, in.link.firmware);
    }
    o.cam_fps = e.camera_fps;
    o.sight_rate = e.sightings_per_s;
    o.spot_rate = e.spots_per_s;
    o.head_still = e.head == HeadMotion::Frozen ? 2 : e.head == HeadMotion::Still ? 1 : 0;
    o.rtt_ms = e.rtt_ms;
    o.expo_ms = e.pose_delay_ms;
    o.expo_learned = e.delay_learned;
    for (const StationStatus &s : e.stations) {
      if (o.nst == (int)std::size(o.st)) break;
      QlhsStation &t = o.st[o.nst++];
      auto it = in.serial_of.find(s.serial);
      Copy(t.serial, it == in.serial_of.end() ? s.serial : it->second);
      t.support = s.support;
      t.anchor = s.anchor;
      t.measured = s.measured;
      t.last_seen = s.seen_s;
      t.dist = s.distance_m;
    }
    o.locked = e.locked;
    o.cond = e.locked;
    o.yaw_deg = e.yaw_deg;
    o.t[0] = e.t.x, o.t[1] = e.t.y, o.t[2] = e.t.z;
    o.med_deg = e.median_deg;
    o.nfit = e.sightings;
    o.paused = e.paused;
    o.locked_for = e.locked ? e.since_s : -1;
    o.lag_cm = e.settling_cm;
    o.recording = in.recording;
    {
      std::lock_guard<std::mutex> g(log_m_);
      o.nlog = log_n_;
      for (int i = 0; i < 8; i++) Copy(o.log[i], log_[i]);
    }
    const size_t from = offsetof(QlhsStatus, state), to = offsetof(QlhsStatus, cmd_seq);
    Shared<QlhsStatus>::Begin(status_->seq);
    std::memcpy((char *)&*status_.operator->() + from, (const char *)&o + from, to - from);
    Shared<QlhsStatus>::End(status_->seq);
  }

  // ---- what the dashboard asks for (worker thread)
  bool TakeCommand(JVal &command) override {
    if (!first_.empty()) {
      asked_ = false;
      command = first_.front();
      first_.pop_front();
      return true;
    }
    if (status_ && status_->cmd_seq != cmd_seen_) {
      cmd_seen_ = status_->cmd_seq;
      const char *text = nullptr;
      switch (status_->cmd) {
        case QLHS_CMD_PAUSE: text = R"({"cmd":"pause","on":true})"; break;
        case QLHS_CMD_RESUME: text = R"({"cmd":"pause","on":false})"; break;
        case QLHS_CMD_RECORD_ON: text = R"({"cmd":"record","on":true})"; break;
        case QLHS_CMD_RECORD_OFF: text = R"({"cmd":"record","on":false})"; break;
        case QLHS_CMD_RECALIBRATE: text = R"({"cmd":"reset_room"})"; break;
      }
      asked_ = false;
      if (text && JParse(text, command)) return true;
    }
    if (!extra_ || extra_->req_seq == extra_->ack_seq) return false;
    seq_ = extra_->req_seq;
    MemoryBarrier();
    const std::string key(extra_->req_key, strnlen(extra_->req_key, sizeof extra_->req_key));
    const std::string value(extra_->req_value, strnlen(extra_->req_value, sizeof extra_->req_value));
    JsonWriter w;
    const bool on = value == "1" || value == "true";
    static const std::map<std::string, const char *> kSwitches = {{"enabled", "enabled"},
                                                                  {"gravity", "level_with_imu"},
                                                                  {"hide", "hide_unplaced"},
                                                                  {"record", "record_sessions"},
                                                                  {"relay", "controller_relay"}};
    if (auto s = kSwitches.find(key); s != kSwitches.end()) {
      w.BeginObject().Key("cmd").Str("set").Key("key").Str(s->second).Key("value").Bool(on).EndObject();
    } else if (key == "host") {
      w.BeginObject().Key("cmd").Str("set").Key("key").Str("hosts").Key("value").BeginArray();
      for (const std::string &h : Split(value)) w.Str(h);
      w.EndArray().EndObject();
    } else if (key == "headset") {
      w.BeginObject().Key("cmd").Str("choose_headset").Key("headset").Str(value.empty() ? "auto" : value).EndObject();
    } else if (key == "headset_update") {
      w.BeginObject().Key("cmd").Str("update_headset").EndObject();
    } else {
      asked_ = true;
      OnReply(false, "unknown setting " + key);
      return false;
    }
    asked_ = JParse(w.str(), command);
    return asked_;
  }

  void OnReply(bool ok, const std::string &error) override {
    if (!asked_ || !extra_) return;
    asked_ = false;
    Copy(extra_->ack, ok ? "Saved" : "It wasn't saved: " + error);
    MemoryBarrier();
    extra_->ack_seq = seq_;
  }

 private:
  static int16_t Clamp16(int v) { return (int16_t)std::clamp(v, 0, 32767); }

  // An update from the dashboard renames the files SteamVR has open aside (*.lhs-old), as they can't be replaced while
  // in use. Nothing has them open any more
  static void RemoveOldFiles() {
    std::error_code ec;
    for (auto &f : std::filesystem::directory_iterator(std::filesystem::u8path(platform::ModuleDir()), ec))
      if (f.path().extension().wstring().rfind(L".lhs-old", 0) == 0) std::filesystem::remove(f.path(), ec);
  }

  // Up to 1.28 the settings were SteamVR's (steamvr.vrsettings, driver_questlhsync). They come along once, before the
  // service has settings of its own
  void TakeOldSettings() {
    std::error_code ec;
    if (std::filesystem::exists(std::filesystem::u8path(platform::DataDir() + "\\settings.json"), ec)) return;
    auto *s = vr::VRSettings();
    if (!s) return;
    const char *section = "driver_questlhsync";
    auto set = [&](const char *key, auto value) {
      JsonWriter w;
      w.BeginObject().Key("cmd").Str("set").Key("key").Str(key).Key("value");
      value(w);
      w.EndObject();
      JVal v;
      if (JParse(w.str(), v)) first_.push_back(v);
    };
    char host[512] = "";
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    s->GetString(section, "host", host, sizeof host, &e);
    if (e == vr::VRSettingsError_None && host[0])
      set("hosts", [&](JsonWriter &w) {
        w.BeginArray();
        for (const std::string &h : Split(host)) w.Str(h);
        w.EndArray();
      });
    for (auto [old, key] : {std::pair("gravity", "level_with_imu"), std::pair("record", "record_sessions")}) {
      const bool on = s->GetBool(section, old, &e);
      if (e == vr::VRSettingsError_None) set(key, [&](JsonWriter &w) { w.Bool(on); });
    }
  }

  void PublishDots() {
    head_.seq = InterlockedIncrement((volatile LONG *)&dots_->head.seq);  // odd: writing
    MemoryBarrier();
    std::memcpy((void *)&dots_->head, &head_, sizeof head_);
    MemoryBarrier();
    InterlockedIncrement((volatile LONG *)&dots_->head.seq);
  }

  LhsCamView *View(int cam) {
    for (int i = 0; i < head_.ncam; i++)
      if (head_.cam[i].id == cam) return &head_.cam[i];
    if (head_.ncam == LHS_DOTS_CAMS) return nullptr;
    LhsCamView &v = head_.cam[head_.ncam++];
    v = LhsCamView{};
    v.id = cam;
    return &v;
  }

  // A camera frame's spots, each with what it's taken for. Link thread, under the engine's lock: it calls nothing of
  // the engine, and nothing that holds dots_m_ does
  void OnDots(const DotFrame &f) {
    std::lock_guard<std::mutex> g(dots_m_);
    M3 Rc;
    V3 tc;
    if (!f.rig->Pose(f.cam, Rc, tc)) return;
    LhsCamView *v = View(f.cam);
    if (!v) return;
    const M3 back = T(f.R * Rc);  // camera <- headset space
    const V3 eye = f.p + f.R * tc;
    v->t = f.pc;
    auto out = outline_.find(f.cam);
    if (out == outline_.end()) out = outline_.emplace(f.cam, Outline(*f.rig, f.cam)).first;
    v->nedge = (int)out->second.size();
    for (int i = 0; i < v->nedge; i++) Direction(f.R * out->second[i], v->edge[i][0], v->edge[i][1]);
    Direction(f.R * V3{0, 0, -1}, head_.head_az, head_.head_el);
    for (size_t i = 0; i < placed_.size(); i++) {
      Direction(placed_[i] - f.p, head_.st_az[i], head_.st_el[i]);
      V3 c = back * (placed_[i] - eye);
      c = c * (1 / norm(c));
      const double n = std::hypot(c.x, c.y);
      double x = 0, y = 0;
      LhsAim &a = v->st[i];
      a.in_view = f.rig->Pixel(f.cam, c, x, y);
      a.x = (float)(a.in_view ? x + 0.5 : n > 0 ? c.x / n : 0);  // the headset's pixels have their centres at .5
      a.y = (float)(a.in_view ? y + 0.5 : n > 0 ? c.y / n : -1);
    }
    int64_t n = dots_->n;
    for (size_t i = 0; i < f.spots->size(); i++) {
      const Spot &b = (*f.spots)[i];
      const bool lamp = b.npx > f.blob_px_max || (f.lamp && i < f.lamp->size() && (*f.lamp)[i]);
      LhsDot o{};
      o.t = f.pc;
      o.x10 = Clamp16(b.x10);
      o.y10 = Clamp16(b.y10);
      o.npx = Clamp16(b.npx);
      o.peak = Clamp16(b.peak);
      o.cam = (int8_t)f.cam;
      o.station = -1;
      o.kind = (int8_t)(lamp ? LHS_DOT_LAMP : b.peak >= kBright ? LHS_DOT_LIGHT : LHS_DOT_DIM);
      // the same rays, gate and size check as the solver's (EngineCore::Use, Solver::Support)
      V3 at, d, at1, d1, at2, d2;
      const double x = b.x10 / 10.0 - 0.5, y = b.y10 / 10.0 - 0.5;
      if (f.rig->Ray(f.cam, x, y, at, d)) {
        const V3 D = f.R * d;
        o.aimed = 1;
        Direction(D, o.az, o.el);
        double sr = 0, off = 1e9;
        int k = 0;
        if (f.rig->Ray(f.cam, x + 1, y, at1, d1) && f.rig->Ray(f.cam, x, y + 1, at2, d2))
          sr = b.npx * norm(cross(d1 - d, d2 - d));
        if (!placed_.empty()) Solver::Nearest(placed_, facing_, eye, D, k, off);
        if (!lamp && off < INLIER && FromStation(sr, placed_[k], eye, f.dot_size)) {
          o.kind = LHS_DOT_STATION;
          o.station = (int8_t)k;
          V3 to = placed_[k] - eye;
          to = to * (1 / norm(to));
          V3 right = cross(to, V3{0, 1, 0});
          const double rn = norm(right);
          right = rn > 1e-6 ? right * (1 / rn) : V3{1, 0, 0};
          o.dx = (float)(dot(D, right) * kDeg);  // under INLIER the angle is its sine
          o.dy = (float)(dot(D, cross(right, to)) * kDeg);
        }
      }
      dots_->ring[n % LHS_DOTS_RING] = o;
      MemoryBarrier();
      dots_->n = ++n;
    }
    PublishDots();
  }

  // where the stations are now, for OnDots
  void PlaceStations(const Engine &engine, const std::map<std::string, std::string> &serial_of) {
    std::vector<std::string> keys;
    std::vector<V3> P, Z;
    engine.PlacedStations(keys, P, Z);
    std::lock_guard<std::mutex> g(dots_m_);
    const size_t n = std::min<size_t>(keys.size(), LHS_DOTS_STATIONS);
    head_.nst = (int)n;
    for (size_t i = 0; i < LHS_DOTS_STATIONS; i++) {
      auto it = i < n ? serial_of.find(keys[i]) : serial_of.end();
      Copy(head_.serial[i], i >= n ? "" : it == serial_of.end() ? keys[i] : it->second);
    }
    P.resize(std::min(P.size(), n));
    Z.resize(P.size());
    head_.aligned = !P.empty();
    placed_ = std::move(P);
    facing_ = std::move(Z);
  }

  // whose base stations these are, and what becomes of each
  void PublishRoom(double now, Engine &engine, const LinkStatus &link, const StationSnapshot &stations,
                   const std::map<std::string, std::string> &serial_of) {
    LhsRoom o{};
    std::map<std::string, bool> used;
    for (const StationPose &s : stations.stations) {
      auto it = serial_of.find(s.serial);
      used[it == serial_of.end() ? s.serial : it->second] = true;
    }
    o.updated = now;
    o.settled = engine.GetStatus(now).settled;  // or used all the same: the engine doesn't always wait for OpenHouse
    o.spot_unsettled = engine.Spots().unsettled;
    Copy(o.headset_fw, link.firmware);
    if (stations.epoch != epoch_ || stations.room != room_id_) {
      if (stations.room == room_id_) moves_++;
      epoch_ = stations.epoch;
      room_id_ = stations.room;
      moved_ = now;
    }
    openhouse_room r{};
    const std::string name = LHS_OPENHOUSE_ROOM;
    if (stations.origin == StationOrigin::OpenHouse && (openhouse_.is_open() || openhouse_.Open(name)) &&
        ReadRoomSeqlock(openhouse_.data(), openhouse_.size(), &r)) {
      o.source = LHS_ROOM_OPENHOUSE;
      Copy(o.room, stations.room);
      o.levelled = r.settled != 0;
      o.still_for = now - moved_;
      o.moves = moves_;
      for (int i = 0; i < r.count && i < OPENHOUSE_ROOM_MAX_BASES && o.nst < LHS_ROOM_STATIONS; i++) {
        const openhouse_room_base &b = r.bases[i];
        LhsRoomStation &t = o.st[o.nst++];
        const std::string serial(b.serial, strnlen(b.serial, sizeof b.serial));
        Copy(t.serial, serial);
        t.visible = b.visible != 0;
        t.placed = b.placed != 0;
        t.used = used.count(serial) != 0;
        t.origin = b.origin != 0;
        t.sigma = b.placed ? b.sigma : -1;
      }
    } else {
      openhouse_.Close();
      o.source = LHS_ROOM_STEAMVR;
      for (auto &kv : used) {
        if (o.nst == LHS_ROOM_STATIONS) break;
        LhsRoomStation &t = o.st[o.nst++];
        Copy(t.serial, kv.first);
        t.visible = t.placed = t.used = 1;
        t.sigma = -1;
      }
    }
    const size_t from = offsetof(LhsRoom, source);
    Shared<LhsRoom>::Begin(room_->seq);
    std::memcpy((char *)room_.operator->() + from, (const char *)&o + from, sizeof o - from);
    Shared<LhsRoom>::End(room_->seq);
  }

  void PublishExtra(double now, Engine &engine, const LinkStatus &link) {
    CameraRig rig;
    const bool have_rig = engine.Rig(rig);
    const SpotCounts sp = engine.Spots();
    const bool connected = link.state == LinkState::Connected && link.hello;
    std::lock_guard<std::mutex> g(line_m_);
    if (now - rate_t_ >= 1) {
      const double dt = rate_t_ > 0 ? now - rate_t_ : 0;
      for (auto &kv : cams_) {
        Camera &c = kv.second;
        c.fps = dt > 0 ? (c.frames - c.frames_at) / dt : 0;
        c.spot_rate = dt > 0 ? (c.spots - c.spots_at) / dt : 0;
        c.frames_at = c.frames;
        c.spots_at = c.spots;
      }
      line_rate_ = dt > 0 ? (lines_ - lines_at_) / dt : 0;
      lines_at_ = lines_;
      rate_t_ = now;
    }
    LhsExtra *x = extra_.operator->();
    Shared<LhsExtra>::Begin(x->seq);
    x->updated = now;
    Copy(x->module_version, !connected ? "" : link.part.empty() ? link.module : link.part);
    x->connected_for = connected && link.connected_at > 0 ? now - link.connected_at : -1;
    x->lines_per_s = connected ? line_rate_ : 0;
    x->heartbeat_age = heartbeat_t_ >= 0 ? now - heartbeat_t_ : -1;
    Copy(x->heartbeat, heartbeat_);
    x->spot_frames = sp.frames;
    x->spot_seen = sp.seen;
    x->spot_used = sp.used;
    x->spot_still = sp.still;
    x->spot_fast = sp.fast;
    x->spot_big = sp.big;
    x->spot_other = sp.other;
    x->spot_dim = sp.dim;
    int n = 0;
    for (int id = 0; id < kMaxCam && n < LHS_MAX_CAM; id++) {
      auto it = cams_.find(id);
      const bool known = have_rig && rig.cams[id].valid;
      if (it == cams_.end() && !known) continue;
      const Camera c = it == cams_.end() ? Camera() : it->second;
      LhsCam &o = x->cam[n++];
      o.id = id;
      o.w = known ? rig.cams[id].w : 0;
      o.h = known ? rig.cams[id].h : 0;
      o.used = have_rig ? rig.Used(id) : -1;
      o.last = c.last;
      o.fps = c.fps;
      o.blob_rate = c.spot_rate;
      o.mean = c.mean;
      o.nblobs = c.nblobs;
      o.nb = (int)c.b.size();
      if (o.nb) std::memcpy(o.b, c.b.data(), o.nb * sizeof(LhsBlob));
    }
    x->ncam = n;
    const Settings &s = in_.settings;
    x->enabled = s.enabled;
    x->gravity = s.level_with_imu;
    x->record = s.record_sessions;
    x->hide = s.hide_unplaced;
    x->relay = s.controller_relay;
    x->relay_part = !connected ? LHS_RELAY_NONE
                    : link.relay == LinkRelay::NoKey ? LHS_RELAY_NO_KEY
                    : link.relay == LinkRelay::Refused ? LHS_RELAY_REFUSED
                    : link.relay == LinkRelay::None ? LHS_RELAY_NONE : LHS_RELAY_READY;
    Copy(x->relay_error, in_.relay_error);
    std::string hosts;
    for (const std::string &h : s.hosts) hosts += (hosts.empty() ? "" : ", ") + h;
    Copy(x->host, hosts);
    Copy(x->choice, link.choice);
    x->ncand = (int)std::min<size_t>(link.candidates.size(), LHS_MAX_CANDIDATES);
    for (int i = 0; i < x->ncand; i++) {
      Copy(x->cand[i].id, link.candidates[i].id);
      Copy(x->cand[i].model, link.candidates[i].model);
      Copy(x->cand[i].address, link.candidates[i].address);
    }
    Copy(x->ships, in_.ships);
    x->updatable = link.can_update;
    Copy(x->update, link.update);
    x->level = in_.level == LevelSource::Imu ? 2 : in_.level == LevelSource::Cameras ? 1 : 0;
    x->tilt_deg = in_.tilt;
    x->level_sd_deg = in_.level_sd;
    std::string warnings;
    for (const std::string &w : in_.warnings) warnings += (warnings.empty() ? "" : " ") + w;
    Copy(x->warnings, warnings);
    Copy(x->fault, link.error_code.empty() ? "" : link.error_text.empty() ? link.error_code : link.error_text);
    Shared<LhsExtra>::End(x->seq);
  }

  Shared<QlhsStatus> status_{QLHS_SHM_NAME};
  Shared<LhsExtra> extra_{LHS_SHM_NAME};
  Shared<LhsRoom> room_{LHS_ROOM_NAME};
  Shared<LhsDots> dots_{LHS_DOTS_NAME};

  // from the headset's lines, under line_m_
  struct Camera {
    double last = 0, fps = 0, spot_rate = 0;
    int mean = 0, nblobs = 0;
    std::vector<LhsBlob> b;
    long frames = 0, spots = 0, frames_at = 0, spots_at = 0;  // so far, and at the last rate
  };
  std::mutex line_m_;
  std::map<int, Camera> cams_;
  std::string heartbeat_;
  double heartbeat_t_ = -1, rate_t_ = 0, line_rate_ = 0;
  long lines_ = 0, lines_at_ = 0;

  // the camera view, under dots_m_ (taken after line_m_)
  std::mutex dots_m_;
  LhsDotsHead head_{};
  std::vector<V3> placed_, facing_;       // the stations in head_.serial, headset space; empty: not aligned
  std::map<int, std::vector<V3>> outline_;  // each camera's image outline, directions from the head

  std::mutex log_m_;
  std::string log_[8];
  uint32_t log_n_ = 0;

  // worker thread
  struct Kept {  // of the last status, for PublishExtra
    Settings settings;
    std::string ships;
    std::vector<std::string> warnings;
    std::string relay_error;
    LevelSource level = LevelSource::None;
    double tilt = 0, level_sd = 0;
  } in_;
  std::deque<JVal> first_;  // the settings of a version up to 1.28, still to be taken over
  double published_ = 0;
  int cmd_seen_ = 0, seq_ = 0;
  bool asked_ = false;  // the command under way is a setting: the dashboard waits for its answer
  platform::SharedMemoryReader openhouse_;
  std::string room_id_;
  uint64_t epoch_ = 0;
  int64_t moves_ = 0;
  double moved_ = 0;
};

}  // namespace

LocalSources MakeLocalSources() {
  LocalSources s;
  s.extension = std::make_unique<Dashboard>();
  return s;
}

}  // namespace lhsync
#else
namespace lhsync {
LocalSources MakeLocalSources() { return {}; }  // the dashboard is for Windows
}  // namespace lhsync
#endif
