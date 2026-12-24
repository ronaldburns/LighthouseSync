// LighthouseSync: this fork's name, version and repository, and what its driver shares with its dashboard on top of
// qlhs_status.h. A second shared memory "Local\LighthouseSyncExtra", so upstream's QlhsStatus stays as it is.
// The driver publishes under a seqlock (seq odd while writing); the dashboard asks for a setting change by writing
// req_key/req_value and then incrementing req_seq, and the driver answers in ack_seq/ack.
#pragma once
#include <stdint.h>

#include "qlhs_status.h"

// lhs/stamp.py writes lhs_build.h for releases (version, repository, commit). Without it: a local build
#if defined(__has_include)
#if __has_include("lhs_build.h")
#include "lhs_build.h"
#endif
#endif

#define LHS_NAME "LighthouseSync"
#ifndef LHS_VERSION
#define LHS_VERSION QLHS_RELEASE "-dev"
#endif
// where updates come from (owner/name on GitHub): a fork's own releases build in its own
#ifndef LHS_REPO
#define LHS_REPO "ronaldburns/LighthouseSync"
#endif
#ifndef LHS_COMMIT
#define LHS_COMMIT ""
#endif

// the headsets there's a headset part for, as the dashboard and the logs name them
#define QLHS_HEADSETS "a Quest, Pico 4, Galaxy XR or Steam Frame"

#define LHS_W_(s) L##s
#define LHS_W(s) LHS_W_(s)

#define LHS_SHM_NAME L"Local\\LighthouseSyncExtra"
#define LHS_MAGIC 0x53484C4Cu  // "LLHS"
#define LHS_SHM_VERSION 2
#define LHS_MAX_CAM 8
#define LHS_MAX_BLOBS 48
#define LHS_CAM_COPY 16
#define LHS_MAX_CANDIDATES 6

#pragma pack(push, 8)
struct LhsBlob {
  int16_t x10, y10;  // pixels * 10, as lhsight sends them
  int16_t npx, peak;
};

struct LhsCam {
  int32_t id;         // lhsight's camera number
  int32_t w, h;       // image size from the calibration, 0: not known yet
  int32_t used;       // 1: its sightings count for the alignment, 0: left out (the Frame's lower pair), -1: not known,
                      // LHS_CAM_COPY + n: left out, it sends camera n's picture
  double last;        // driver clock (s) of its newest frame line
  double fps;         // frame lines/s
  double blob_rate;   // bright spots/s
  int32_t mean;       // the newest frame's mean brightness (0-255)
  int32_t nblobs;     // bright spots in it; b holds the first LHS_MAX_BLOBS
  int32_t nb, pad;
  LhsBlob b[LHS_MAX_BLOBS];
};

// a headset that answered the last search
struct LhsCandidate {
  char id[16], model[32], address[48];
};

enum LhsRelay {  // the headset's side of the controller relay
  LHS_RELAY_NONE = 0,     // its software takes no controllers
  LHS_RELAY_NO_KEY = 1,   // it has no key from any PC yet
  LHS_RELAY_REFUSED = 2,  // it has another PC's
  LHS_RELAY_READY = 3,
};

struct LhsExtra {
  uint32_t magic, version;
  volatile int32_t seq;
  int32_t pad0;
  double updated;            // driver clock (s)
  char driver_version[32];   // the running driver's LHS_VERSION
  char repo[64];             // LHS_REPO it was built with
  char module_version[32];   // the headset's lhsyncd, from its hello ("v1.26", "dev"); "" before one
  double connected_for;      // s since the headset's stream started, < 0: no stream
  double lines_per_s;        // lines from the headset per second
  double heartbeat_age;      // s since lhsight's last heartbeat (T line), < 0: none yet
  char heartbeat[128];       // that heartbeat, as sent
  char camera_info[256];     // lhsight's camera line ("0 /dev/video2 640x480 ...")
  // the cameras' bright spots since the driver started, and what became of them (Sync::Spots)
  int64_t spot_frames, spot_seen, spot_used, spot_still, spot_fast, spot_big, spot_other, spot_dim;
  int32_t ncam, pad1;
  LhsCam cam[LHS_MAX_CAM];
  // the settings as the driver has them (settings.json in LHSync's data folder)
  int32_t enabled, gravity, record, hide;
  int32_t relay, relay_part;    // the controller relay is on; LhsRelay
  char relay_error[96];
  char host[256];               // the address it asks directly, "" none
  char choice[16];              // the headset chosen, "" automatic
  int32_t ncand, pad2;
  LhsCandidate cand[LHS_MAX_CANDIDATES];
  // the headset's software: the version this build comes with, and its own updater
  char ships[32];
  int32_t updatable, level;     // level: 0 nothing levels the room, 1 the cameras, 2 the trackers' accelerometers
  char update[128];
  double tilt_deg, level_sd_deg;
  char warnings[256];           // codes, one space between: "restart_steamvr space_calibrator_loaded"
  char fault[160];              // why the headset's software can't read its cameras, "" when it can
  // dashboard -> driver: a setting to change
  char req_key[32];
  char req_value[256];
  volatile int32_t req_seq;
  volatile int32_t ack_seq;  // the req_seq the driver last handled
  char ack[160];             // what it did ("saved", "saved: restart SteamVR to apply", or why not)
};
#pragma pack(pop)
