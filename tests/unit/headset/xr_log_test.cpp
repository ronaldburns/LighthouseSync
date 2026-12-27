// headsets/frame/device/xr_log.h on file names and lines of a Steam Frame's XRService.
#include <string>

#include "headsets/frame/device/xr_log.h"
#include "third_party/doctest/doctest.h"

TEST_CASE("xr log: XRService's log among its open files") {
  CHECK(xl_is_log("/home/steamos/.local/share/Steam/logs/XRService-2026.12.22/XRService-01-43-04.log"));
  CHECK_FALSE(xl_is_log("/home/steamos/.local/share/Steam/logs/vrserver.txt"));
  CHECK_FALSE(xl_is_log("/opt/steamvr/bin/linuxarm64/XRService"));
  CHECK_FALSE(xl_is_log("/dev/video9"));
  CHECK_FALSE(xl_is_log("socket:[41523]"));
}

TEST_CASE("xr log: a removed or renamed log") {
  CHECK(xl_is_log("/home/steamos/.local/share/Steam/logs/XRService-2026.12.22/XRService-01-43-04.log (deleted)"));
  CHECK(xl_is_log("/home/steamos/.local/share/Steam/logs/XRService-2026.12.22/XRService-01-43-04.log.1"));
}

TEST_CASE("xr log: the video node of a camera") {
  int cam = -1;
  char dev[64] = "";
  REQUIRE(xl_camera("Tue Dec 22 2026 02:18:03.830662 INFO: TrackingCameraInit: index: 2. video device: /dev/video13. "
                    "v4l subdevice: /dev/v4l-subdev32\n", &cam, dev));
  CHECK(cam == 2);
  CHECK(std::string(dev) == "/dev/video13");
  REQUIRE(xl_camera("TrackingCameraInit: index: 0. video device: /dev/video9\n", &cam, dev));
  CHECK(cam == 0);
  CHECK(std::string(dev) == "/dev/video9");
}

TEST_CASE("xr log: other lines name no camera") {
  int cam = -1;
  char dev[64] = "";
  const char *const lines[] = {"", "\n", "TrackingCameraInit: index: ", "TrackingCameraInit: index: 1. video device: ",
                               "TrackingCameraInit: index: x. video device: /dev/video6",
                               "INFO: [DeckardCaptureSource] Tracking cameras streaming paused",
                               "INFO: DeckardCaptureSource: Found camera 'passthrough_left': v4l_subdev=/dev/v4l-subdev29"};
  for (const char *line : lines) {
    CAPTURE(line);
    CHECK_FALSE(xl_camera(line, &cam, dev));
  }
}
