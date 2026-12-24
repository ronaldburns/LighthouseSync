// The driver's parts together, from the headset's lines to the shared memory the dashboard reads (lhs/driver): with SteamVR's own
// base stations, with OpenHouse's, and with 1.0 and 2.0 base stations in one room.
#include <algorithm>
#include <map>
#include <memory>

#include "core/engine/engine.h"
#include "core/engine/headset_state.h"
#include "core/util/device_id.h"
#include "hosts/steamvr/local_sources.h"
#include "service/headset_link.h"
#include "service/stations/station_source.h"
#include "third_party/openhouse/room_shm.h"
#include "support/room.h"
#include "support/steamvr.h"
#include "support/test.h"

using room::Pose;
using room::Station;
using test::Check;

namespace {

enum Openhouse {
  kNone,       // SteamVR's own lighthouse driver
  kSettles,    // it knows the base stations' places from an earlier session
  kLevels,     // a new room: it finds out which way is level after a minute, and turns everything
  kNeverSure,  // it never says the room is settled
};

struct Setup {
  const char *name;
  Openhouse openhouse = kNone;
  double tilt = 0;        // deg, the lighthouse space against the headset's
  int count = 3, v1 = 0;  // base stations, and how many of them are 1.0 ones
  double length = 150;    // s
  bool moved = false;     // the headset's space isn't where it was in the session before: the saved alignment is wrong
};

const Setup kSetups[] = {
    {"steamvr"},
    {"openhouse", kSettles},
    {"openhouse-new-room", kLevels, 4, 3, 0, 230},
    {"openhouse-never-sure", kNeverSure, 0, 3, 0, 260},
    {"openhouse-space-moved", kNeverSure, 0, 3, 0, 150, true},
    {"mixed-one-1.0", kSettles, 0, 3, 1, 240},
    {"mixed-two-1.0", kSettles, 0, 3, 2, 240},
    {"mixed-seven", kSettles, 0, 7, 3, 140},
};

constexpr double kStart = 1000;
const V3 kPlaces[7] = {{-2.1, 2.3, -1.9}, {2.2, 2.2, 1.6}, {1.9, 2.4, -2.0}, {-2.0, 2.2, 1.8}, {0.2, 2.5, -2.3}, {-2.5, 2.0, 0.1}, {2.6, 2.3, -0.2}};

// a view of another part's shared memory
template <class T>
const T *View(const wchar_t *name) {
  HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
  return map ? (const T *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(T)) : nullptr;
}

// OpenHouse, as far as LighthouseSync can tell: the room it publishes. SteamVR's own idea of the base stations is half a
// metre off meanwhile, so using that by mistake shows
class FakeOpenhouse {
 public:
  explicit FakeOpenhouse(Openhouse kind) : kind_(kind) {
    HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof *room_, (std::string("Local\\") + test::RoomName()).c_str());
    room_ = (openhouse_room *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof *room_);
    memset(room_, 0, sizeof *room_);
    room_->magic = OPENHOUSE_ROOM_MAGIC;
    room_->version = OPENHOUSE_ROOM_VERSION;
    room_->pid = (int)GetCurrentProcessId();
    SetRoom("room-1");
  }
  void SetRoom(const char *id) { strcpy_s(room_->room, id); }

  // when it says that the room has settled (s), and by when there has to be an alignment. A new room is tilted until then, by
  // more than the cameras can overlook
  double settles() const { return kind_ == kNeverSure ? 1e9 : kind_ == kLevels ? 71 : 9; }
  double due() const { return kind_ == kLevels ? 80 : 60; }

  // the first base station is placed at once, the second after 6 s, and the third isn't sure of its place for 12 s
  void Publish(const room::Raw &raw, double now) {
    const double s = now - kStart;
    room_->seq++;
    room_->beat = now;
    room_->epoch = 1;
    room_->settled = s > settles();
    room_->count = 0;
    for (const auto &station : raw) {
      const int i = room_->count++;
      const bool unsure = i == 2 && s < 12;
      openhouse_room_base &b = room_->bases[i];
      memset(&b, 0, sizeof b);
      strcpy_s(b.serial, station.first.c_str());
      b.visible = 1;
      b.placed = i == 0 || i == 2 || s > 6;
      b.origin = i == 0;
      b.sigma = unsure ? 0.08f : 0.003f;
      const V3 p = station.second.first + V3{unsure ? 0.3 : 0, 0, 0};
      const Quat q = ToQuat(station.second.second);
      for (int k = 0; k < 3; k++) b.p[k] = p[k];
      b.q[0] = q.w, b.q[1] = q.x, b.q[2] = q.y, b.q[3] = q.z;
    }
    room_->seq++;
  }

 private:
  Openhouse kind_;
  openhouse_room *room_ = nullptr;
};

// What a spot in a picture really was
struct Truth { int kind, station, x10, y10; };

class DriverTest : EventSink {
 public:
  explicit DriverTest(const Setup &setup)
      : setup_(setup), random_(1), walk_(random_, {0, 1.6, 0}, {.9, .12, .8}), engine_(Config(setup), *this) {
    vr::InitServerDriverContext(&steamvr_);
    dashboard_ = MakeLocalSources().extension;
    dashboard_->OnStart(engine_, test::Dir());
    room_ = MakeOpenHouseRoomSource(test::RoomName());
    if (setup.openhouse) openhouse_ = std::make_unique<FakeOpenhouse>(setup.openhouse);
    const int channels[7] = {1, 5, 9, 13, 2, 3, 4};
    for (int i = 0; i < setup.count; i++) {
      Station s{Serial(i), kPlaces[i], i < setup.count - setup.v1 ? channels[i] : 0};
      s.Start(random_);
      stations_.push_back(s);
    }
    level_ = InSpace(stations_, room::Space());
  }

  void Run() {
    std::string error;
    if (!Check(engine_.SetRig(room::Calibration(), &error), "the calibration loads %s", error.c_str())) return;
    optics_.Load(room::Calibration(), &error);
    dots_ = View<LhsDots>(LHS_DOTS_NAME);
    state_ = View<LhsRoom>(LHS_ROOM_NAME);
    if (!Check(dots_ && dots_->head.magic == LHS_DOTS_MAGIC && !dots_->n, "the camera view's shared memory is there, and empty")) return;
    if (!Check(state_ && state_->magic == LHS_ROOM_MAGIC, "the base stations' shared memory is there")) return;
    const double end = kStart + setup_.length;
    double next_pose = kStart, next_tick = kStart, next_frame = kStart + 1;
    for (double now = kStart; now < end; now += 0.001) {
      if (now >= next_pose) {
        next_pose += 1 / 90.;
        const Pose head = walk_.At(now);
        engine_.OnHeadPose(now, ToQuat(head.R), head.p);
        // a tracker on a foot: where that ends up tells two ways the room could fit apart
        engine_.OnBodyPose(3, now, room::Rx(Tilt(now)) * room::Space()(head.p + head.R * V3{0.05, -1.45, 0.1}));
      }
      if (now >= next_tick) {
        next_tick += 0.05;
        Tick(now);
      }
      if (now >= next_frame) {
        next_frame += 1 / 30.;
        TakePictures(now);
      }
    }
    CheckRoom();
    CheckSpots();
    CheckDirections(end);
    if (setup_.openhouse == kSettles && !setup_.v1) CheckOpenhouseChanges(end);
  }

 private:
  void OnEvent(const Event &e) override { test::Note("%6.1f  %s", e.t - kStart, FormatEvent(e).c_str()); }
  static std::string Serial(int i) { return "LHB-AAAA000" + std::to_string(i + 1); }
  static Engine::Config Config(const Setup &setup) {
    if (setup.moved) {  // by 10 degrees and 80 cm
      HeadsetState last;
      for (int i = 0; i < setup.count; i++) last.stations[DeviceId(Serial(i))] = Ry(10 / kDeg) * kPlaces[i] + V3{0.7, 0.4, 0};
      SaveHeadsetState(test::Dir() + "\\state.json", last, false);
    }
    Engine::Config c;
    c.data_dir = test::Dir();
    c.per_headset_state = false;
    return c;
  }

  // how far the lighthouse space is off level at that moment
  double Tilt(double now) const {
    double tilt = setup_.tilt;
    if (setup_.openhouse == kLevels) tilt = std::clamp(tilt - (now - kStart - 60) * 0.5, 0., tilt);  // half a degree a second
    return tilt / kDeg;
  }

  // the base stations as the driver gets them at that moment
  room::Raw Stations(double now) const {
    room::Raw raw = level_;
    const M3 tilted = room::Rx(Tilt(now));
    for (auto &s : raw) s.second = {tilted * s.second.first, tilted * s.second.second};
    if (bumped_) raw[stations_[1].serial].first.z += 0.04;
    return raw;
  }

  void UpdateStations(double now) {
    room::Raw raw = Stations(now);
    if (openhouse_) {
      openhouse_->Publish(raw, now);
      for (auto &s : raw) s.second.first.x += 0.5;
    }
    UseStations(raw, now);
  }

  // as the service does: OpenHouse's room if there is one, else SteamVR's own list; the engine knows them by an id
  void UseStations(const room::Raw &raw, double now) {
    StationSnapshot used;
    if (!room_->Read(now, used)) {
      used = StationSnapshot();
      for (auto &s : raw) {
        StationPose at;
        at.serial = s.first, at.p = s.second.first, at.R = s.second.second;
        used.stations.push_back(at);
      }
    }
    const auto channels = Channels(stations_);
    serials_.clear();
    for (StationPose &s : used.stations) {
      s.channel = channels.at(s.serial);
      s.generation = s.channel ? Generation::V2 : Generation::V1;
      const std::string id = DeviceId(s.serial);
      serials_[id] = s.serial;
      s.serial = id;
    }
    engine_.SetStations(used);
    used_ = used;
  }
  void Dashboard(double now) { dashboard_->OnTick(now, engine_, link_, used_, serials_); }

  void Tick(double now) {
    UpdateStations(now);
    const double s = now - kStart;
    if (used_at_first_ < 0 && s > 4) used_at_first_ = Used();
    engine_.OnClockSample(now - 0.002, now, now - 0.001 - room::kHeadsetClock);
    if (const Transform x = engine_.Tick(now); x.active) {  // what the trackers get: right from the first moment
      const M3 R = ToM3(x.q);
      double off = 0;
      for (const auto &s : used_.stations)
        for (const Station &real : stations_)
          if (DeviceId(real.serial) == s.serial) off = std::max(off, norm(R * s.p + x.t - real.p));
      shown_++;
      if (off > 0.2) wrong_until_ = s;
      else shown_off_ = std::max(shown_off_, off);
    }
    Dashboard(now);
    if (aligned_at_ < 0 && dots_->head.aligned) aligned_at_ = now;
    if (openhouse_ && dots_->head.aligned && !state_->settled) waiting_shown_++;
  }

  int Used() const {
    int used = 0;
    for (int i = 0; i < state_->nst; i++) used += state_->st[i].used;
    return used;
  }

  void TakePictures(double now) {
    const double t = now - 0.004;  // each comes in 4 ms after it was taken
    const Pose head = walk_.At(t - kExpoDefault);
    for (int cam = 0; cam < 4; cam++) {
      room::Picture picture(optics_, cam, head, random_);
      std::vector<Truth> truth;
      const auto add = [&](V3 at, int kind, int station, int pixels, int brightness) {
        if (picture.Add(at, pixels, brightness)) truth.push_back({kind, station, picture.last_x10(), picture.last_y10()});
      };
      for (int i = 0; i < (int)stations_.size(); i++)
        if (stations_[i].Lit(picture.eye(), t, 0.001) && random_.Chance(.9)) add(stations_[i].p, LHS_DOT_STATION, i, 5, i == 1 ? 180 : 255);
      add({0.4, 2.6, -2.4}, LHS_DOT_LAMP, -1, 600, 255);
      if (random_.Chance(.5)) add({-2.4, 1.9, 0.7}, LHS_DOT_LIGHT, -1, 8, 255);
      if (random_.Chance(.5)) add({0.3, 2.5, 2.4}, LHS_DOT_DIM, -1, 6, 120);
      const std::string line = picture.Line(number_, t);
      dashboard_->OnLine(now, line);
      CameraFrame frame;
      if (ParseFrame(line.c_str(), frame)) engine_.OnCameraFrame(now, frame);
      ReadSpots(now, cam, truth);
    }
    number_++;
  }

  // the spots that just came in, as the dashboard reads them
  void ReadSpots(double now, int cam, const std::vector<Truth> &truth) {
    for (; read_ < dots_->n; read_++) {
      const LhsDot &dot = dots_->ring[read_ % LHS_DOTS_RING];
      lower_ += dot.cam < 2;
      stray_ += dot.cam != cam || std::fabs(dot.t - now) > 1e-6;
      if (aligned_at_ < 0 || now < aligned_at_ + 30) continue;
      for (const Truth &real : truth) {
        if (real.x10 != dot.x10 || real.y10 != dot.y10) continue;
        total_[real.kind]++;
        right_[real.kind] += dot.kind == real.kind;
        if (real.kind != LHS_DOT_STATION) continue;
        if (dot.kind == LHS_DOT_STATION) wrong_station_ += dot.station != real.station;
        for (int i = 0; i < dots_->head.ncam; i++) {  // the ring the view draws where the base station should be
          const LhsCamView &view = dots_->head.cam[i];
          if (view.id != dot.cam || view.t != dot.t) continue;
          const LhsAim &aim = view.st[real.station];
          rings_++;
          if (!aim.in_view) rings_missing_++;
          else ring_off_ = std::max(ring_off_, std::hypot(aim.x - real.x10 / 10., aim.y - real.y10 / 10.));
        }
      }
    }
  }

  void CheckRoom() {
    const int n = (int)stations_.size();
    Check(!(state_->seq & 1) && state_->source == (openhouse_ ? LHS_ROOM_OPENHOUSE : LHS_ROOM_STEAMVR), "the dashboard is told whose base stations they are");
    Check(state_->nst == n && Used() == n && state_->settled, "every base station is used in the end");
    if (!openhouse_) return;
    Check(!strcmp(state_->room, "room-1"), "...and which room");
    Check(used_at_first_ == 1, "after 4 s, only the base station with a sure place is used");
    Check(aligned_at_ > 0 && aligned_at_ - kStart < openhouse_->due(), "aligned after %.0f s, whatever OpenHouse says about the room", aligned_at_ - kStart);
    // a wrong saved alignment is where it starts, until the cameras have seen enough to tell
    Check(wrong_until_ < (setup_.moved ? 25 : 0.1), "the trackers are shown in a wrong place until %.0f s", wrong_until_);
    // (it is a step, 1 s, behind; and a saved alignment is shown before the room is known)
    if (!setup_.moved) Check(waiting_shown_ <= 25, "the dashboard doesn't say it's waiting for OpenHouse once it's aligned (%ld times)", waiting_shown_);
    Check(shown_ > 1000, "...and in the right one after that (a base station is %.1f cm off at most)", shown_off_ * 100);
  }

  void CheckSpots() {
    Check(aligned_at_ > 0, "aligned after %.1f s", aligned_at_ - kStart);
    Check(!lower_ && !stray_, "spots come from the upper cameras, each with its picture");
    const char *names[4] = {"base station", "small light", "dim light", "lamp"};
    for (int kind = 0; kind < 4; kind++)
      Check(total_[kind] > 100 && right_[kind] >= total_[kind] * 0.97, "%ld of %ld %s spots are labelled so", right_[kind], total_[kind], names[kind]);
    Check(!wrong_station_, "each flash goes to its own base station");
    Check(rings_ > 100 && ring_off_ < 3 && rings_missing_ <= rings_ * 0.02, "the rings are where the flashes are (%.1f pixels off at most)", ring_off_);
  }

  void CheckDirections(double now) {
    const LhsDotsHead &head = dots_->head;
    Check(!(head.seq & 1) && head.nst == (int)stations_.size() && head.ncam == 2, "the view has every base station and both upper cameras");
    Check(head.cam[0].nedge == LHS_DOTS_EDGE, "the view has the pictures' outline");
    const V3 to = stations_[0].p - walk_.At(now).p;
    const double off = Wrap(head.st_az[0] / kDeg - std::atan2(to.x, -to.z)) * kDeg;
    Check(std::fabs(off) < 3, "the direction to a base station is %.1f degrees off", std::fabs(off));
  }

  void CheckOpenhouseChanges(double now) {
    const auto pass = [&](double secs) {
      for (const double end = now + secs; now < end; now += 0.05) {
        UpdateStations(now);
        engine_.Tick(now);
        Dashboard(now);
      }
    };
    bumped_ = true;
    pass(1);
    Check(state_->moves == 1 && !state_->settled, "a base station is bumped: what the cameras see waits");
    pass(5);
    Check(state_->settled && state_->nst == (int)stations_.size(), "...and counts again once it holds still");
    openhouse_->SetRoom("room-2");
    pass(1);
    Check(!strcmp(state_->room, "room-2") && !engine_.GetStatus(now).locked, "in another room, the alignment starts over");
    UseStations(Stations(now), now + 12);
    Dashboard(now + 12);
    Check(state_->source == LHS_ROOM_STEAMVR && state_->settled, "OpenHouse is gone: back to SteamVR's base stations");
  }

  const Setup &setup_;
  SteamVR steamvr_;
  room::Random random_;
  room::Walk walk_;
  Engine engine_;
  std::unique_ptr<ServiceExtension> dashboard_;
  std::unique_ptr<StationSource> room_;
  LinkStatus link_;
  StationSnapshot used_;
  std::map<std::string, std::string> serials_;
  Optics optics_;
  std::unique_ptr<FakeOpenhouse> openhouse_;
  std::vector<Station> stations_;
  room::Raw level_;
  const LhsDots *dots_ = nullptr;
  const LhsRoom *state_ = nullptr;
  bool bumped_ = false;
  double aligned_at_ = -1, shown_off_ = 0, wrong_until_ = 0, ring_off_ = 0;
  int used_at_first_ = -1;
  unsigned number_ = 0;
  int64_t read_ = 0;
  long shown_ = 0, waiting_shown_ = 0, lower_ = 0, stray_ = 0, wrong_station_ = 0, rings_ = 0, rings_missing_ = 0;
  long right_[4] = {}, total_[4] = {};
};

}  // namespace

std::vector<test::Case> test::DriverTests() {
  std::vector<Case> cases;
  for (const Setup &setup : kSetups)
    cases.push_back({std::string("driver/") + setup.name, [&setup] { std::make_unique<DriverTest>(setup)->Run(); }});
  return cases;
}
