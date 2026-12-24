// A recording, and the replay tool that reads it (tools/replay): what the driver writes down has to be enough to
// work out the same alignment again.
#include <windows.h>

#include <algorithm>

#include "core/engine/engine.h"
#include "core/engine/recorder.h"
#include "lhs/driver/src/old_state.h"
#include "support/room.h"
#include "support/test.h"

using room::Pose;
using test::Check;

namespace {

constexpr double kStart = 1000, kLength = 120;
constexpr double kTiming = 0.006;  // s, how far a picture's pose is from the driver's first guess: it has to be learned

struct Events : EventSink {
  void OnEvent(const Event &e) override { test::Note("live    %s", FormatEvent(e).c_str()); }
};

// Walks through a room with a tracker fixed to the headset, recording it
bool Record(const std::string &path, const room::Space &space) {
  room::Random random(7);
  Events events;
  Engine::Config config;
  config.data_dir = test::Dir();
  Engine engine(config, events);
  Recorder recorder;
  engine.SetRecorder(&recorder);
  std::string error;
  engine.SetRig(room::Calibration(), &error);
  if (!Check(recorder.Open(path, &error), "the recording can be written %s", error.c_str())) return false;
  Optics optics;
  optics.Load(room::Calibration(), &error);
  std::vector<room::Station> stations = {{"LHB-AAAA0001", {-2.1, 2.3, -1.9}, 1}, {"LHB-AAAA0002", {2.2, 2.2, 1.6}, 5}, {"LHB-AAAA0003", {1.9, 2.4, -2.0}, 9}};
  for (auto &s : stations) s.Start(random);
  StationSnapshot listed;
  for (const room::Station &s : stations) {
    StationPose at;
    at.serial = s.serial, at.p = space(s.p), at.R = space(s.R), at.generation = Generation::V2, at.channel = s.channel;
    listed.stations.push_back(at);
  }
  const room::Walk walk(random, {0, 1.6, 0}, {.9, .12, .8});
  double next_pose = kStart, next_tick = kStart, next_frame = kStart + 1, next_ping = kStart;
  unsigned number = 0;
  for (double now = kStart; now < kStart + kLength; now += 0.001) {
    if (now >= next_pose) {
      next_pose += 1 / 90.;
      const Pose head = walk.At(now);
      engine.OnHeadPose(now, ToQuat(head.R), head.p);
      engine.OnBodyPose(5, now, space(head.p + head.R * V3{.03, .14, .05}));
    }
    if (now >= next_ping) {
      next_ping += 0.25;
      engine.OnClockSample(now - 0.002, now, now - 0.001 - room::kHeadsetClock);
    }
    if (now >= next_tick) {
      next_tick += 0.05;
      engine.SetStations(listed);
      engine.Tick(now);
    }
    if (now >= next_frame) {
      next_frame += 1 / 30.;
      const double t = now - 0.004;
      for (int cam = 2; cam < 4; cam++) {
        room::Picture picture(optics, cam, walk.At(t - kTiming), random);
        for (const room::Station &s : stations)
          if (s.Lit(picture.eye(), t, 0.001)) picture.Add(s.p, 5, 200);
        CameraFrame frame;
        if (ParseFrame(picture.Line(number, t).c_str(), frame)) engine.OnCameraFrame(now, frame);
      }
      number++;
    }
  }
  engine.SetRecorder(nullptr);
  recorder.Close();
  return true;
}

// runs the replay tool, which is next to this program
int Replay(const std::string &arguments) {
  char self[MAX_PATH];
  GetModuleFileNameA(nullptr, self, MAX_PATH);
  std::string command = self;
  command = "\"" + command.substr(0, command.find_last_of('\\')) + "\\lhsync_replay.exe\" " + arguments;
  STARTUPINFOA start{sizeof start};
  PROCESS_INFORMATION process{};
  fflush(stdout);
  if (!CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process)) return -1;
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return (int)code;
}

void ReplayFindsTheSame() {
  const std::string dir = test::Dir(), recording = dir + "\\recording.lhrec", state = dir + "\\replay", found = dir + "\\found.txt";
  CreateDirectoryA(state.c_str(), nullptr);
  const room::Space space;
  if (!Record(recording, space)) return;
  const int code = Replay("\"" + recording + "\" --dir \"" + state + "\" --xf \"" + found + "\"");
  if (!Check(code == 0, "the replay tool runs (%d)", code)) return;
  FILE *f = fopen(found.c_str(), "r");
  if (!Check(f != nullptr, "it writes the alignment")) return;
  double worst = 0, first = -1;
  int n = 0;
  long long t;
  Quat q;
  V3 p;
  while (fscanf(f, "%lld %lf %lf %lf %lf %lf %lf %lf", &t, &q.w, &q.x, &q.y, &q.z, &p.x, &p.y, &p.z) == 8) {
    if (first < 0) first = t / 1e9 - kStart;
    n++;
    for (V3 at : {V3{0, 1.6, 0}, V3{1, 0, 1}, V3{-1, 0, -1}}) worst = std::max(worst, norm(ToM3(q) * space(at) + p - at));
  }
  fclose(f);
  Check(n > 200, "it was aligned %d times, first after %.1f s", n, first);
  Check(worst < 0.02, "never more than %.1f cm off, from head to floor", worst * 100);
}

// After updating from 1.28, the driver knows what that had learned about a headset
void OldHeadsets() {
  const std::string old = test::Dir() + "\\QuestLHSync\\headsets\\Steam-Frame-", data = test::Dir() + "\\LHSync";
  const std::string id = DeviceId("SERIAL1");
  auto write = [&](const std::string &headset, const char *text) {
    std::filesystem::create_directories(old + headset);
    FILE *f = fopen((old + headset + "\\state.json").c_str(), "wb");
    fputs(text, f);
    fclose(f);
  };
  write(id, "{\n \"quest_stations\": {\n  \"LHB-AAAA0001\": [1.5, -0.25, 2.0],\n  \"LHB-AAAA0002\": [0.5, 1.0, -1.0]\n },\n"
            " \"x\": [0.1, 1, 2, 3],\n \"pose_timing\": {\n  \"vrlink\": 0.00759\n },\n \"saved\": \"2026-12-22 07:47:20\"\n}\n");
  write("broken", "{\"quest_stations\": {\"LHB");
  Check(lhs::TakeOldHeadsets(data) == 1, "one headset comes along, and a broken file doesn't matter");
  HeadsetState state;
  const std::string path = HeadsetStatePath(data, HeadsetKey("Steam Frame", id));
  Check(LoadHeadsetState(path, state, nullptr) == StateLoad::Ok, "its state is where the engine looks for it");
  Check(state.pose_delay_s.size() == 1 && state.pose_delay_s["vrlink"] == 0.00759, "the camera timing learned with a streaming app");
  const V3 at = state.stations[DeviceId("LHB-AAAA0001")];
  Check(state.stations.size() == 2 && at.x == 1.5 && at.y == -0.25 && at.z == 2.0, "and where its base stations were");
  state.pose_delay_s["vrlink"] = 0.005;
  SaveHeadsetState(path, state, false);
  Check(lhs::TakeOldHeadsets(data) == 0 && LoadHeadsetState(path, state, nullptr) == StateLoad::Ok && state.pose_delay_s["vrlink"] == 0.005,
        "what's learned after that stays");
}

}  // namespace

std::vector<test::Case> test::RecordingTests() { return {{"recording/replay", ReplayFindsTheSame}, {"recording/from-1.28", OldHeadsets}}; }
