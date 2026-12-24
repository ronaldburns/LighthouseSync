// The camera readers of the Quests and the Pico 4 (lhsight.c in headsets/quest/device and headsets/pico/device), on
// made-up pictures. A headset takes long and short exposures in turns, and base stations only show well in one kind. The reader has to find each new picture in the
// cameras' memory, tell which kind it is, and find the spots in it.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "service/reader_watch.h"
#include "support/reader.h"
#include "support/room.h"
#include "support/test.h"

using test::Check;

namespace {

// One picture of the headset's cycle: ms until the next one, its mean brightness (0-255), its exposure as the sensor
// gives it, and whether it's one to look for spots in
struct Shot { double ms; int mean, exposure; bool wanted; };

struct Setup {
  const char *name;
  std::vector<Shot> cycle;
  int buffers = 10;     // each camera's pictures go round in this many
  int bytes = 1;        // a pixel
  bool header = false;  // a row of sensor data comes before each picture (Quest 1)
  double arrives = 0;   // ms it takes a picture to come in, bit by bit
  bool either = false;  // both kinds look alike: every other one will do
};

const Setup kSetups[] = {
    // long, short, long, and a gap
    {"quest-pro", {{20, 60, 0, false}, {21, 25, 0, true}, {39, 60, 0, false}}},
    // a bright room: the long ones get shorter than the short one
    {"quest-pro-lit", {{20, 104, 0, false}, {21, 138, 0, true}, {39, 104, 0, false}}},
    // newer software: one long, one short, hardly darker
    {"quest-pro-60", {{13, 100, 0, false}, {20, 92, 0, true}}},
    // the brightness doesn't tell, the sensor's own exposure does
    {"quest-1", {{16.7, 38, 4000, false}, {16.7, 40, 300, true}}, 8, 1, true},
    // the Pico's short exposure is too short for a base station's sweep, so the bright one counts
    {"pico-4", {{16.7, 70, 0, true}, {16.7, 12, 0, false}}, 8, 2, false, 10},
    // its controllers are asleep: one exposure
    {"pico-4-idle", {{16.7, 50, 0, true}, {16.7, 50, 0, false}}, 8, 2, false, 10, true},
};

constexpr int kWidth = 640, kHeight = 480, kFirstCamera = 2, kCameras = 2;
constexpr double kLength = 40, kWarmUp = 12;  // s

// A camera's memory, and what was put there
struct Camera {
  struct Taken { double t; bool wanted; int x, y; };
  std::vector<std::vector<uint8_t>> ring;
  std::vector<Taken> taken;
  size_t at = 0;        // the cycle's next picture
  double next = 0;      // s
  int half = -1;        // the buffer whose picture has only come in halfway,
  double rest = 0;      // ... until then
  std::vector<uint8_t> coming;
};

class ReaderTest {
 public:
  explicit ReaderTest(const Setup &setup) : setup_(setup), random_(1) {}

  void Run() {
    const reader &reader = setup_.bytes == 2 ? pico_reader : quest_reader;
    Check(reader.state_size <= 16384, "its state fits what lhsight.js sets aside (%u bytes)", reader.state_size);
    std::vector<uint8_t> scratch(kWidth * kHeight * 2);
    std::vector<uint16_t> cells(kWidth / 16 * kHeight / 16);
    std::vector<int> labels(cells.size());
    std::vector<char> out(1 << 20);
    reader.set_bufs(scratch.data(), cells.data(), labels.data(), out.data(), 64);
    reader.set_header(setup_.header);
    reader.reset_slots();
    Camera cameras[kCameras];
    for (int c = 0; c < kCameras; c++) {
      cameras[c].ring.assign(setup_.buffers, std::vector<uint8_t>(Header() + kWidth * kHeight * setup_.bytes));
      cameras[c].next = c * 0.0003;
      for (auto &buffer : cameras[c].ring) reader.add_slot(buffer.data() + Header(), kWidth, kHeight, kFirstCamera + c, setup_.bytes);
    }
    reader.prime();
    const uint64_t start = reader_clock;
    std::string text;
    std::vector<char> some(1 << 16);
    for (double now; (now = (reader_clock - start) / 1e9) < kLength;) {
      for (Camera &c : cameras) Take(c, now);
      reader.poll();
      for (int n; (n = reader.drain(some.data(), (int)some.size())) > 0;) text.append(some.data(), n);
      // as lhsight.js waits; a real one also comes back late now and then
      reader_clock += (uint64_t)(std::max(1000, reader.idle_us()) + random_(0, 400)) * 1000;
    }
    for (int c = 0; c < kCameras; c++) Compare(cameras[c], kFirstCamera + c, text, start / 1e9);
  }

 private:
  int Header() const { return setup_.header ? kWidth : 0; }

  void Take(Camera &c, double now) {
    if (c.half >= 0 && now >= c.rest) {
      c.ring[c.half] = c.coming;
      c.half = -1;
    }
    while (now >= c.next) {
      const Shot &shot = setup_.cycle[c.at % setup_.cycle.size()];
      const int x = (int)random_(40, 600), y = (int)random_(40, 440);
      Draw(c.coming, shot, x, y);
      const int buffer = (int)(c.taken.size() % c.ring.size());
      if (setup_.arrives) {
        std::copy_n(c.coming.begin(), c.coming.size() / 2, c.ring[buffer].begin());
        c.half = buffer;
        c.rest = c.next + setup_.arrives / 1000;
      } else {
        c.ring[buffer] = c.coming;
      }
      c.taken.push_back({c.next, shot.wanted, x, y});
      c.at++;
      c.next += shot.ms / 1000 + random_(-.0002, .0002);
    }
  }

  // noise around the mean, and a base station's flash: 3 x 3 pixels
  void Draw(std::vector<uint8_t> &to, const Shot &shot, int x, int y) {
    to.resize(Header() + kWidth * kHeight * setup_.bytes);
    if (setup_.header) to[6] = (uint8_t)(shot.exposure >> 8), to[7] = (uint8_t)shot.exposure;
    uint8_t *pixels = to.data() + Header();
    uint32_t noise = (uint32_t)random_(1, 4e9);
    const auto value = [&] { return shot.mean - 2 + (int)((noise = noise * 1664525u + 1013904223u) >> 30); };
    const auto lit = [&](int i) { return shot.wanted || setup_.either ? std::abs(i % kWidth - x) < 2 && std::abs(i / kWidth - y) < 2 : false; };
    if (setup_.bytes == 1)
      for (int i = 0; i < kWidth * kHeight; i++) pixels[i] = (uint8_t)(lit(i) ? 255 : value());
    else
      for (int i = 0; i < kWidth * kHeight; i++) ((uint16_t *)pixels)[i] = (uint16_t)(lit(i) ? 1023 : value() * 4);
  }

  void Compare(const Camera &c, int id, const std::string &text, double start) {
    int counted = 0, right = 0, wanted = 0, wrong = 0, others = 0, spots = 0, late = 0;
    std::vector<int> times(c.taken.size());
    for (size_t from = 0, to; (to = text.find('\n', from)) != std::string::npos; from = to + 1) {
      int cam, mean, blobs, x = 0, y = 0;
      unsigned k;
      long long us;
      const std::string line = text.substr(from, to - from);
      if (sscanf(line.c_str(), "F %d %u %lld %d %d %d %d", &cam, &k, &us, &mean, &blobs, &x, &y) < 5 || cam != id) continue;
      const double t = us / 1e6 - start;
      // the picture it means: the last one that had started to come in by then
      size_t i = std::upper_bound(c.taken.begin(), c.taken.end(), t + 1e-5, [](double at, const Camera::Taken &p) { return at < p.t; }) - c.taken.begin();
      if (!i--) continue;
      times[i]++;
      if (t < kWarmUp) continue;
      counted++;
      late += t - c.taken[i].t > 0.006;
      if (blobs < 0) continue;
      if (c.taken[i].wanted || setup_.either) right++;
      else wrong++;
      // the middle of a pixel is at .5; tenths of a pixel
      spots += blobs == 1 && std::abs(x - (c.taken[i].x * 10 + 5)) <= 5 && std::abs(y - (c.taken[i].y * 10 + 5)) <= 5;
    }
    int once = 0, all = 0;
    for (size_t i = 0; i < c.taken.size(); i++) {
      if (c.taken[i].t < kWarmUp || c.taken[i].t > kLength - 0.2) continue;
      all++;
      once += times[i] == 1;
      (c.taken[i].wanted ? wanted : others)++;
    }
    Check(once >= all * 0.98, "camera %d: %d of %d pictures are counted once", id, once, all);
    Check(late <= counted * 0.02, "...%d of them over 6 ms late", late);
    Check(right >= wanted * 0.95 && right <= wanted * 1.05, "...%d of the %d worth a look are searched", right, wanted);
    Check(wrong <= others * 0.02, "...and %d of the %d others", wrong, others);
    Check(spots >= right * 0.98, "...the flash is found in %d, in the right place", spots);
  }

  const Setup &setup_;
  room::Random random_;
};

// Four cameras at 30 frames/s for so many seconds; camera 2 goes silent when, and is back after the reader is started
// again if that helps. Gives how often it was
int Restarts(double seconds, double silent_from, bool others_too, bool helps, double *first) {
  lhsync::ReaderWatch watch;
  int restarts = 0;
  bool silent = false;
  for (double t = 100; t < 100 + seconds; t += 1 / 30.0) {
    if (t - 100 > silent_from && !restarts) silent = true;
    for (int cam = 0; cam < 4; cam++)
      if (!silent || (cam != 2 && !others_too)) watch.Frame(cam, t);
    if (int cam = watch.Stuck(t); cam >= 0) {
      Check(cam == 2, "it's camera %d", cam);
      if (!restarts++) *first = t - 100;
      if (helps) silent = false;
    }
  }
  return restarts;
}

void WatchTest() {
  double at = 0;
  Check(Restarts(300, 1e9, false, false, &at) == 0, "cameras that all send are left alone");
  Check(Restarts(300, 100, false, true, &at) == 1 && at > 109 && at < 112, "one that goes silent: the reader starts again after %.0f s", at - 100);
  Check(Restarts(300, 100, true, false, &at) == 0, "a headset that's asleep is left alone");
  Check(Restarts(1200, 100, false, false, &at) <= lhsync::ReaderWatch::kResets, "a camera that stays silent doesn't keep the others from working");
  Check(Restarts(300, 20, false, false, &at) == 0, "a camera that only sent at the start doesn't count");
}

}  // namespace

std::vector<test::Case> test::ReaderTests() {
  std::vector<Case> cases{{"reader/stuck-camera", WatchTest}};
  for (const Setup &setup : kSetups) cases.push_back({std::string("reader/") + setup.name, [&setup] { ReaderTest(setup).Run(); }});
  return cases;
}
