// LighthouseSync: the light spots the headset's tracking cameras see, each with what the driver takes it for, for the
// dashboard's camera view. A third shared memory, "Local\LighthouseSyncDots", so a dashboard and a driver from before it
// still read each other's others. Positions and sizes only: the camera images never leave the headset.
// The driver writes head under a seqlock (seq odd while writing) and the spots into a ring: ring[i % LHS_DOTS_RING] is
// spot number i, and n, how many there have been, goes up after it's written.
#pragma once
#include <stdint.h>

#define LHS_DOTS_NAME L"Local\\LighthouseSyncDots"
#define LHS_DOTS_MAGIC 0x53544F44u  // "DOTS"
#define LHS_DOTS_VERSION 1
#define LHS_DOTS_RING 8192
#define LHS_DOTS_STATIONS 8
#define LHS_DOTS_CAMS 8
#define LHS_DOTS_EDGE 48

enum LhsDotKind {
  LHS_DOT_STATION = 0,  // a base station's flash: where the alignment has one, and no bigger than its laser makes it
  LHS_DOT_LIGHT = 1,    // bright, but no base station is there: a small lamp, a reflection
  LHS_DOT_DIM = 2,      // dimmer than a base station's flash mostly is, and none is there
  LHS_DOT_LAMP = 3,     // too big for a laser dot: a lamp or a window
  LHS_DOT_STEADY = 4,   // lit frame after frame, as no 2.0 base station is: a lamp, its glint, a controller's LEDs
};

#pragma pack(push, 8)
// directions are in the headset's own room space, degrees: azimuth 0 along -Z and up to the right, elevation 0 level
struct LhsDot {
  double t;           // PC clock (QPC s) its frame came in
  int16_t x10, y10;   // pixels * 10, as lhsight sends them
  int16_t npx, peak;  // size in pixels, brightness (0-255)
  int8_t cam, kind, station, aimed;  // station: in head.serial, -1 none; aimed: az and el are known
  float az, el;       // where it is from the camera
  float dx, dy;       // a station's: how far right of and above it (degrees)
};

// where a camera should see a base station
struct LhsAim {
  int32_t in_view;  // 1: x, y is the pixel; 0: the way to it from the image's middle, length 1
  float x, y;
};

struct LhsCamView {
  int32_t id, nedge;
  double t;                      // its newest frame, as LhsDot::t
  float edge[LHS_DOTS_EDGE][2];  // the image's outline: azimuth, elevation
  LhsAim st[LHS_DOTS_STATIONS];
};

struct LhsDotsHead {
  uint32_t magic, version;
  volatile int32_t seq;
  int32_t aligned;  // 1: the stations' places are known, st_* and LhsCamView::st hold
  int32_t nst, ncam;
  char serial[LHS_DOTS_STATIONS][32];
  float st_az[LHS_DOTS_STATIONS], st_el[LHS_DOTS_STATIONS];  // from the head
  float head_az, head_el;                                    // where the headset faces
  LhsCamView cam[LHS_DOTS_CAMS];
};

struct LhsDots {
  LhsDotsHead head;
  volatile int64_t n;
  LhsDot ring[LHS_DOTS_RING];
};
#pragma pack(pop)
