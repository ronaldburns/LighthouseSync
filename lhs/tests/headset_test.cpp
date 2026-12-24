// What the driver knows about each headset: its name, however it's spelled, and where its cameras look.
#include <algorithm>

#include "core/engine/engine.h"
#include "core/util/modules.h"
#include "core/util/version.h"
#include "hosts/steamvr/local_sources.h"
#include "lhs/common/lhs_fork.h"
#include "service/headset_link.h"
#include "support/room.h"
#include "support/steamvr.h"
#include "support/test.h"

using test::Check;

namespace {

// Streaming apps, SteamVR and the headsets themselves each have their own way to spell them
void Names() {
  const char *const names[][2] = {
      {"Meta Quest Pro", "Quest Pro"}, {"seacliff", "Quest Pro"}, {"Oculus Quest3", "Quest 3"}, {"eureka", "Quest 3"},
      {"Meta Quest 3S", "Quest 3S"}, {"panther", "Quest 3S"}, {"CREOLECAST-QUEST3S", "Quest 3S"}, {"Oculus Quest2", "Quest 2"},
      {"Quest 2", "Quest 2"}, {"hollywood", "Quest 2"}, {"Quest", "Quest 1"}, {"Oculus Quest", "Quest 1"}, {"monterey", "Quest 1"},
      {"PICO 4", "Pico 4"}, {"Pico 4 Pro", "Pico 4"}, {"A8110", "Pico 4"}, {"PICOA8110", "Pico 4"}, {"Phoenix_ovs", "Pico 4"},
      {"PICO 4 Ultra", "Pico 4 Ultra"}, {"PICO_4_Ultra", "Pico 4 Ultra"}, {"A9210", "Pico 4 Ultra"}, {"Galaxy XR", "Galaxy XR"},
      {"SM-I610", "Galaxy XR"}, {"Steam Frame", "Steam Frame"}, {"Deckard MP", "Steam Frame"},
      {"Index", ""}, {"Vive MV", ""}, {"Miramar", ""}, {"GENERICHMD1", ""}, {"", ""}};
  size_t count = 0;
  const HeadsetManifest *list = HeadsetManifests(&count);
  const std::vector<Module> modules = BuiltinModules(list, count, LHSYNC_VERSION);
  for (const auto &n : names) Check(ModelForHmd(modules, n[0]) == n[1], "\"%s\" is %s", n[0], *n[1] ? n[1] : "no headset we know");
}

// Where a camera really looks and sits has to survive the way its headset writes that down
void Cameras(room::Headset headset, const char *module) {
  static SteamVR steamvr;
  vr::InitServerDriverContext(&steamvr);
  Optics optics;
  std::string error;
  const std::string calibration = room::Calibration(headset);
  if (!Check(optics.Load(calibration, &error), "the calibration loads %s", error.c_str())) return;
  Check(optics.parser() == module, "it's known whose it is");
  for (int cam = 0; cam < 4; cam++) {
    const room::Camera real = room::CameraOf(headset, cam);
    M3 R;
    V3 at;
    if (!Check(optics.Pose(cam, R, at), "camera %d is there", cam)) continue;
    Check(norm(R.col(2) - room::Unit(real.look)) < 1e-6 && R.m[1][1] < 0, "...and looks the right way, the right way up");
    Check(norm(at - real.at) < 1e-6, "...from the right place (%.2f mm off)", norm(at - real.at) * 1000);
    double worst = 0;
    int seen = 0;
    for (int x = 20; x < real.w; x += 50)
      for (int y = 20; y < real.h; y += 50) {
        V3 from, to;
        double px, py;
        if (std::hypot(x - real.w / 2., y - real.h / 2.) > real.h * 0.6 || !optics.Ray(cam, x, y, from, to)) continue;
        if (!optics.Pixel(cam, T(R) * to, px, py)) continue;
        seen++;
        worst = std::max(worst, std::hypot(px - x, py - y));
      }
    Check(seen > 60 && worst < 0.01, "...and a light's place in the picture fits its direction (%d places, %.4f pixels off at most)", seen, worst);
  }
  // the Cameras page needs the pictures' sizes
  struct Quiet : EventSink {
    void OnEvent(const Event &) override {}
  } quiet;
  Engine engine(Engine::Config{}, quiet);
  engine.SetRig(calibration, &error);
  std::unique_ptr<ServiceExtension> dashboard = MakeLocalSources().extension;
  dashboard->OnStart(engine, "");
  room::Random random(1);
  for (int cam = 2; cam < 4; cam++) dashboard->OnLine(10, room::Picture(optics, cam, {}, random).Line(1, 9));
  dashboard->OnTick(11, engine, LinkStatus(), StationSnapshot(), {});
  HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, LHS_SHM_NAME);
  const LhsExtra *shared = map ? (const LhsExtra *)MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(LhsExtra)) : nullptr;
  if (!Check(shared && shared->ncam == 4, "the dashboard gets four cameras")) return;
  for (int i = 0; i < 4; i++) {
    const LhsCam &c = shared->cam[i];
    const room::Camera real = room::CameraOf(headset, c.id);
    Check(c.w == real.w && c.h == real.h && c.used == (headset != room::kSteamFrame || c.id >= 2), "camera %d is %d x %d, and %s", c.id, c.w, c.h, c.used ? "used" : "not used");
  }
}

// Something else, or half a file, mustn't take the driver down
void BrokenCalibration() {
  for (room::Headset headset : {room::kSteamFrame, room::kQuestPro, room::kPico4, room::kPico4Ultra, room::kGalaxyXR}) {
    const std::string whole = room::Calibration(headset);
    int loaded = 0;
    for (size_t n = 0; n < whole.size(); n += 7) {
      Optics optics;
      std::string error;
      loaded += optics.Load(whole.substr(0, n), &error);
    }
    Check(!loaded, "%zu cut-off calibrations of headset %d don't load", whole.size() / 7, headset);
  }
  for (const char *text : {"", "[]", "{}", "{\"kind\":\"pico\"}", "{\"kind\":\"pico\",\"cameras\":[]}", "{\"kind\":\"pico\",\"cameras\":[{}]}",
                           "{\"kind\":\"pico\",\"PicoCameraCalibration\":3}", "{\"kind\":5,\"CameraCalibration\":[]}"}) {
    Optics optics;
    std::string error;
    Check(!optics.Load(text, &error) && !error.empty(), "\"%s\" doesn't load: %s", text, error.c_str());
  }
}

}  // namespace

std::vector<test::Case> test::HeadsetTests() {
  return {{"headsets/names", Names},
          {"headsets/steam-frame", [] { Cameras(room::kSteamFrame, "frame"); }},
          {"headsets/quest-pro", [] { Cameras(room::kQuestPro, "quest"); }},
          {"headsets/quest-2", [] { Cameras(room::kQuest2, "quest"); }},
          {"headsets/pico-4", [] { Cameras(room::kPico4, "pico"); }},
          {"headsets/pico-4-ultra", [] { Cameras(room::kPico4Ultra, "pico_ultra"); }},
          {"headsets/galaxy-xr", [] { Cameras(room::kGalaxyXR, "galaxy_xr"); }},
          {"headsets/broken-calibration", BrokenCalibration}};
}
