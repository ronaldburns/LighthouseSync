// A recording, and the replay tool that reads it (src/tools/replay.cpp): what the driver writes down has to be enough to
// work out the same alignment again.
#include <windows.h>

#include <algorithm>

#include "support/room.h"
#include "support/test.h"

using room::Pose;
using test::Check;

namespace {

constexpr double kStart = 1000, kLength = 120;
constexpr double kTiming = 0.006;  // s, how far a picture's pose is from the driver's first guess: it has to be learned

// Walks through a room with a tracker fixed to the headset, recording it
bool Record(const std::string &path, const room::Space &space) {
  FILE *out = fopen(path.c_str(), "w");
  if (!Check(out != nullptr, "the recording can be written")) return false;
  room::Random random(7);
  SyncConfig config;
  config.dir = test::Dir();
  Sync sync(config, [](const std::string &s) { test::Note("live    %s", s.c_str()); });
  std::string error;
  sync.SetCalibration(room::Calibration(), &error);
  Optics optics;
  optics.Load(room::Calibration(), &error);
  std::vector<room::Station> stations = {{"LHB-AAAA0001", {-2.1, 2.3, -1.9}, 1}, {"LHB-AAAA0002", {2.2, 2.2, 1.6}, 5}, {"LHB-AAAA0003", {1.9, 2.4, -2.0}, 9}};
  for (auto &s : stations) s.Start(random);
  const room::Raw raw = InSpace(stations, space);
  const room::Walk walk(random, {0, 1.6, 0}, {.9, .12, .8});
  sync.SetChannels(Channels(stations));
  sync.SetRecord(out);
  double next_pose = kStart, next_tick = kStart, next_frame = kStart + 1, next_ping = kStart;
  unsigned number = 0;
  for (double now = kStart; now < kStart + kLength; now += 0.001) {
    if (now >= next_pose) {
      next_pose += 1 / 90.;
      const Pose head = walk.At(now);
      sync.OnHmdPose(now, ToQuat(head.R), head.p);
      sync.OnBodyPose(5, now, space(head.p + head.R * V3{.03, .14, .05}));
    }
    if (now >= next_ping) {  // net.cpp's part
      next_ping += 0.5;
      const double headset = now - 0.001 - room::kHeadsetClock;
      sync.OnPing(now - 0.002, now, headset);
      sync.Rec(now, "Q %.6f %.6f %.6f", now - 0.002, now, headset);
    }
    if (now >= next_tick) {
      next_tick += 0.05;
      sync.SetStationsRaw(raw);
      sync.Tick(now);
    }
    if (now >= next_frame) {
      next_frame += 1 / 30.;
      const double t = now - 0.004;
      for (int cam = 2; cam < 4; cam++) {
        room::Picture picture(optics, cam, walk.At(t - kTiming), random);
        for (const room::Station &s : stations)
          if (s.Lit(picture.eye(), t, 0.001)) picture.Add(s.p, 5, 200);
        sync.OnLine(now, picture.Line(number, t).c_str());
      }
      number++;
    }
  }
  sync.SetRecord(nullptr);
  fclose(out);
  return true;
}

// runs the replay tool, which is next to this program
int Replay(const std::string &arguments) {
  char self[MAX_PATH];
  GetModuleFileNameA(nullptr, self, MAX_PATH);
  std::string command = self;
  command = "\"" + command.substr(0, command.find_last_of('\\')) + "\\qlhs_replay.exe\" " + arguments;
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
  const std::string dir = test::Dir(), recording = dir + "\\recording.txt", calibration = dir + "\\calibration.json",
                    state = dir + "\\replay", found = dir + "\\found.txt";
  CreateDirectoryA(state.c_str(), nullptr);
  const room::Space space;
  if (!Record(recording, space)) return;
  if (FILE *f = fopen(calibration.c_str(), "w")) fputs(room::Calibration().c_str(), f), fclose(f);
  const int code = Replay("\"" + recording + "\" --calib \"" + calibration + "\" --dir \"" + state + "\" --pings --xf \"" + found + "\"");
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

}  // namespace

std::vector<test::Case> test::RecordingTests() { return {{"recording/replay", ReplayFindsTheSame}}; }
