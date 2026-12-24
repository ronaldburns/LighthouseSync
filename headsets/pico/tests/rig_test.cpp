// Rig parser of this headset module: its payload fixture, a made-up headset's.
#include <string>

#include "tests/unit/core_rig/rig_checks.h"

using namespace lhsync;
using namespace lhsync::rig_checks;

TEST_CASE("pico payload") {
  CameraRig rig;
  RigTraits traits;
  std::string err, id;
  REQUIRE_MESSAGE(ParseRig(Fixture("pico"), rig, traits, &err, &id), err);
  CHECK(id == "pico");
  CHECK(rig.Count() == 4);
  CHECK(rig.cams[0].lens.model == LensModel::Omni);
  CHECK(rig.cams[0].lens.fx == 702.5);
  CHECK(rig.cams[0].lens.k[2] == 1.6);
  CHECK(rig.codename == "PICOA8110");
  CHECK(traits.grid_periods_s.empty());
  // The head is level with the cameras' middle and behind it.
  V3 mid{};
  for (int i = 0; i < 4; i++) mid += rig.cams[i].t * 0.25;
  CHECK(norm(mid - V3{0, 0, -0.06}) < 1e-6);
  CheckLhsyncRoundTrip(rig, traits);
}

TEST_CASE("omni lens: a pixel's ray lands on the pixel") {
  CameraRig rig;
  RigTraits traits;
  REQUIRE(ParseRig(Fixture("pico"), rig, traits, nullptr));
  const RigCamera &c = rig.cams[2];
  for (double x = 60; x < c.w; x += 80)
    for (double y = 40; y < c.h; y += 80) {
      V3 d;
      double px, py;
      if (!c.lens.Unproject(x, y, d)) continue;
      REQUIRE(c.lens.Project(d, px, py));
      CHECK(std::fabs(px - x) < 1e-6);
      CHECK(std::fabs(py - y) < 1e-6);
    }
}
