// The driver whole, in real time: a headset, three base stations and a tracker on a foot report where they are, and the
// tracker has to come out where the foot really is. As in SteamVR, one thread reports the poses; what the cameras see
// comes over a real connection, from a stand-in for the headset on this PC.
#include <timeapi.h>

#include <atomic>
#include <thread>

#include "hosts/steamvr/devices.h"
#include "hosts/steamvr/local_sources.h"
#include "hosts/steamvr/steamvr_host.h"
#include "platform/clock.h"
#include "service/service.h"
#include "tools/fake_headset/fake_headset.h"

#include "support/room.h"
#include "support/steamvr.h"
#include "support/test.h"

using room::Pose;
using test::Check;

namespace {

enum { kHeadset, kStation1, kStation2, kStation3, kTracker };

// What happens, and when: in seconds since the tracker is in its place
struct Plan {
  double length;
  std::vector<double> turns;  // SteamVR turns its lighthouse space, by 1.8 degrees there and back
  double jump = 1e9;          // the headset's own space moves, by 6 degrees and 12 cm
  double size = 1;            // or so much of that
};

double QpcNow() { return platform::MonotonicSeconds(); }

// SteamVR's side of the driver, without starting the dashboard
struct Host : SteamVrHost {
  using SteamVrHost::SteamVrHost;
  void StartApp() override { started++; }
  std::atomic<int> started{0};
};

class PoseTest : public EventSink {
 public:
  // headset_system: "" for SteamVR without a headset. walk: which part of the walk it is, so it's the same one every time
  explicit PoseTest(const char *headset_system, double walk = 0) : from_(walk - QpcNow()), random_(1), walk_(random_, {0, 1.6, 0}, {.9, .12, .8}) {
    timeBeginPeriod(1);
    SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);  // ahead of the tests that needn't keep time
    const V3 places[3] = {{-2.1, 2.3, -1.9}, {2.2, 2.2, 1.6}, {1.9, 2.4, -2.0}};
    const int channels[3] = {1, 5, 9};
    for (int i = 0; i < 3; i++) {
      stations_.push_back({"LHB-AAAA000" + std::to_string(i + 1), places[i], channels[i]});
      stations_[i].Start(random_);
    }
    steamvr_.devices.resize(5);
    const bool wired = !strcmp(headset_system, "lighthouse");
    if (*headset_system) Describe(kHeadset, headset_system, wired ? "Index" : "Steam Frame", "TEST-HEADSET", vr::TrackedDeviceClass_HMD);
    for (int i = 0; i < 3; i++) {
      Describe(kStation1 + i, "lighthouse", "Valve SR", stations_[i].serial.c_str(), vr::TrackedDeviceClass_TrackingReference);
      steamvr_.devices[kStation1 + i].text[vr::Prop_ModeLabel_String] = std::to_string(channels[i]);
    }
    Describe(kTracker, "lighthouse", "Tracker", "LHR-AAAA0001", vr::TrackedDeviceClass_GenericTracker);
    steamvr_.switches = {{"activateMultipleDrivers", true}};
    steamvr_.on_pose = [this](uint32_t device, const vr::DriverPose_t &pose) { Received(device, pose); };
  }

  bool Start() {
    std::string error;
    fakeheadset::FakeHeadsetConfig headset;
    headset.model = "Steam_Frame";
    headset.payload = room::Calibration();
    headset_.SetClock([](double pc) { return (int64_t)((pc - room::kHeadsetClock) * 1e9); });
    if (!Check(headset_.Start(headset, &error), "the headset is there %s", error.c_str())) return false;
    vr::InitServerDriverContext(&steamvr_);
    dashboard_ = MakeLocalSources().extension;
    host_ = std::make_unique<Host>(devices_, runtime_, this);
    host_->Init();
    ServiceOptions o;  // as driver_main.cpp, but only this PC is searched, and none of the lighthouse dongles is opened
    o.data_dir = test::Dir();
    o.endpoint_name = "lighthousesync-test-" + std::to_string(GetCurrentProcessId());
    o.discovery_targets = {"127.0.0.1:" + std::to_string(headset_.udp_port())};
    o.openhouse_room = o.builtin_imu = false;
    service_ = std::make_unique<Service>(*host_, o);
    service_->SetExtension(dashboard_.get());
    return Check(service_->Start(&error), "the driver starts %s", error.c_str()) && optics_.Load(room::Calibration(), &error);
  }
  int DashboardStarts() const { return host_->started; }
  void Stop() {
    service_->Stop();
    host_->Stop();
    headset_.Stop();
  }

  // placed: whether to wait until the driver has put the tracker somewhere. It's hidden until then, and has to be right
  // from the first moment
  bool Run(const Plan &plan, bool placed = true) {
    size_ = plan.size;
    std::atomic<bool> stop{false};
    std::thread cameras([&] {
      room::Random random(2);
      for (unsigned number = 0; !stop; number++, Sleep(33)) TakePictures(QpcNow(), number, random);
    });
    const double start = QpcNow();
    double next_pose = start, next_stations = start, next_run = start, since = placed ? 0 : start;
    size_t turned = 0;
    for (double now; (now = QpcNow()) < (since ? since + plan.length : start + 120); Sleep(1)) {
      if (since && turned < plan.turns.size() && now >= since + plan.turns[turned]) {
        space_.Turn(room::Rx((turned % 2 ? -1.8 : 1.8) / kDeg), space_(stations_[0].p));
        turned++;
        turned_at_.push_back(now);
        ReportStations();
      }
      if (since && !jumped_at_ && now >= since + plan.jump) jumped_at_ = now;
      if (now >= next_stations) next_stations = now + 1, ReportStations();
      if (now >= next_run) next_run = now + 1 / 90., devices_.Frame();
      if (now >= next_pose) {
        next_pose = now + 1 / 170.;
        const Pose head = walk_.At(from_ + now), foot = {head.R, head.p + head.R * V3{0.05, -1.45, 0.1}};
        wanted_ = jumped_at_ ? Jumped(foot).p : foot.p;
        Report(kHeadset, jumped_at_ ? Jumped(head) : head);
        Report(kTracker, {space_(foot.R), sent_ = space_(foot.p)});
      }
      if (const size_t n = got_.size(); !since && n && now > start + 1 && got_[n - 1].t - (n > 1 ? got_[n - 2].t : start) > 1) {
        since = now;
        test::Note("the tracker is placed after %.0f s", since - start);
      }
    }
    stop = true;
    cameras.join();
    return Check(since > 0, "the driver finds a place for the tracker") && Check(!placed || Worst(since, since + 1) < 0.02, "...the right one (%.1f cm off at most)", Worst(since, since + 1) * 100);
  }

  // after each time SteamVR turned its space, the tracker is back within `most` s
  void CheckTurns(double most) const {
    for (double at : turned_at_) {
      const double before = Worst(at - 1, at), peak = Worst(at, at + 2), later = Worst(at + 1, at + 2);
      double back = 0;
      for (const Got &g : got_)
        if (g.t >= at && g.t < at + 2 && g.off > before + 0.01) back = g.t - at;
      Check(before < 0.02, "the tracker is %.1f cm off at most", before * 100);
      Check(back < most, "...then SteamVR turns its space: up to %.1f cm, for %.0f ms", peak * 100, back * 1000);
      Check(later < 0.02, "...and %.1f cm a second later", later * 100);
    }
  }

  void CheckJump(double wait, double most) const {
    const double before = Worst(jumped_at_ - 1, jumped_at_), at = Worst(jumped_at_, jumped_at_ + wait), later = Worst(jumped_at_ + wait, jumped_at_ + 8);
    Check(before < 0.02, "before the jump, the tracker is %.2f cm off at most", before * 100);
    Check(later < before + most, "then %.2f cm, and %.2f cm from %.1f s after it", at * 100, later * 100, wait);
  }

  void CheckUntouched() const {
    Check(got_.size() > 100, "SteamVR got %zu of the tracker's poses", got_.size());
    Check(changed_ == 0, "every one just as it was sent");
  }

 private:
  void OnEvent(const Event &e) override { test::Note("%s", FormatEvent(e).c_str()); }

  struct Got { double t, off; };

  void Describe(int device, const char *system, const char *model, const char *serial, int kind) {
    SteamVR::Device &d = steamvr_.devices[device];
    d.text = {{vr::Prop_TrackingSystemName_String, system}, {vr::Prop_ModelNumber_String, model}, {vr::Prop_SerialNumber_String, serial}};
    d.number = {{vr::Prop_DeviceClass_Int32, kind}};
  }

  Pose Jumped(const Pose &p) const { return {Ry(size_ * 6 / kDeg) * p.R, Ry(size_ * 6 / kDeg) * p.p + V3{0.1, 0.03, -0.05} * size_}; }

  void Report(uint32_t device, const Pose &at) {
    const Quat q = ToQuat(at.R);
    vr::DriverPose_t p{};
    p.poseIsValid = p.deviceIsConnected = true;
    p.result = vr::TrackingResult_Running_OK;
    p.qWorldFromDriverRotation.w = p.qDriverFromHeadRotation.w = 1;
    p.qRotation = {q.w, q.x, q.y, q.z};
    for (int i = 0; i < 3; i++) p.vecPosition[i] = at.p[i];
    steamvr_.Report(device, p);
  }
  void ReportStations() {
    for (int i = 0; i < 3; i++) Report(kStation1 + i, {space_(stations_[i].R), space_(stations_[i].p)});
  }

  void Received(uint32_t device, const vr::DriverPose_t &pose) {
    if (device != kTracker || !pose.poseIsValid) return;
    V3 at;
    Quat q;
    RawPose(pose, &at, &q);
    changed_ += norm(at - sent_) > 1e-9;
    got_.push_back({QpcNow(), norm(at - wanted_)});
  }
  double Worst(double from, double to) const {
    double worst = 0;
    for (const Got &g : got_)
      if (g.t >= from && g.t < to) worst = std::max(worst, g.off);
    return worst;
  }

  void TakePictures(double now, unsigned number, room::Random &random) {
    const double t = now - 0.004;
    const Pose head = walk_.At(from_ + t - kExpoDefault);
    for (int cam = 2; cam < 4; cam++) {
      room::Picture picture(optics_, cam, head, random);
      for (const room::Station &s : stations_)
        if (random.Chance(.3)) picture.Add(s.p, 5, 255);
      headset_.Send(picture.Line(number, t));
    }
  }

  const double from_;
  SteamVR steamvr_;
  room::Random random_;
  room::Walk walk_;
  room::Space space_;
  Optics optics_;
  std::vector<room::Station> stations_;
  fakeheadset::FakeHeadset headset_;
  OpenVrDeviceProps props_;
  OpenVrRuntime runtime_;
  Devices devices_{props_};
  std::unique_ptr<ServiceExtension> dashboard_;
  std::unique_ptr<Host> host_;
  std::unique_ptr<Service> service_;
  double jumped_at_ = 0, size_ = 1;
  std::vector<double> turned_at_;
  V3 sent_, wanted_;
  std::vector<Got> got_;
  long changed_ = 0;
};

// (each on a part of the walk that came out wrong once, by a meter or more)
// SteamVR works its base stations' places out again now and then, and everything it tracks jumps along
void SpaceTurns() {
  static PoseTest t("vrlink", 1943);
  if (!t.Start()) return;
  if (t.Run({14, {1.31, 4.77, 8.12, 11.45}})) t.CheckTurns(0.1);
  t.Stop();
}

// The headset loses its place, or is recentered
void HeadsetJumps() {
  static PoseTest t("vrlink", 248);
  if (!t.Start()) return;
  if (t.Run({20, {}, 10})) t.CheckJump(1, 0.02);
  t.Stop();
}

// It corrects its own tracking by a centimeter or two, which you feel as a small tug
void HeadsetNudges() {
  static PoseTest t("vrlink", 618);
  if (!t.Start()) return;
  if (t.Run({14, {}, 4, 0.12})) t.CheckJump(0.2, 0.003);
  t.Stop();
}

// An Index or a Vive is tracked by the base stations itself: nothing may be moved
void WiredHeadset() {
  static PoseTest t("lighthouse");
  if (!t.Start()) return;
  if (t.Run({5}, false)) t.CheckUntouched();
  Check(t.DashboardStarts() == 0, "the dashboard isn't started");
  t.Stop();
}

// SteamVR is on, and the headset still off: the dashboard is what wakes the base stations
void NoHeadset() {
  static PoseTest t("");
  if (!t.Start()) return;
  Sleep(4000);
  Check(t.DashboardStarts() == 1, "the dashboard is started with SteamVR (%d times)", t.DashboardStarts());
  t.Stop();
}

}  // namespace

std::vector<test::Case> test::PoseTests() {
  return {{"poses/steamvr-turns-its-space", SpaceTurns}, {"poses/headset-jumps", HeadsetJumps}, {"poses/headset-nudges", HeadsetNudges}, {"poses/wired-headset", WiredHeadset}, {"poses/no-headset", NoHeadset}};
}
