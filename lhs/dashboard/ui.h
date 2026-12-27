// LighthouseSync dashboard: the pages, drawn with Dear ImGui from a Model. One View per place the page shows
// (the desktop window, the SteamVR overlay, the headset's panel), each with its own page and edits.
#pragma once
#include "model.h"
#include "room3d.h"
#include "theme.h"

namespace lhs::ui {

enum Page { kOverview, kStations, kDevices, kTracking, kSettings, kUpdates, kCameras, kDiagnostics, kLog, kPageCount };

struct View {
  int page = kOverview;
  bool vr = false;            // text settings go through the SteamVR keyboard
  Field host, repo;
  std::string repo_error;
  double confirm_until = -1;  // Recalibrate waits for a second press until then (Model::now)
  int track_view = 0;         // 0 in 3D, 1 from above and from the front
  room::Turn turn, turn_to;   // the 3D room as it is now, and as it will be in a moment
  room::Box shown, shown_to;  // the part of the room it shows
  float too_big = 0;          // seconds
  bool tapped = false;        // the last press on it was let go without having moved
  room::Fit fit;
  float fit_w = 0, fit_h = 0;
  room::Picture picture;
  int cam_view = 0;           // 0 each camera, 1 around the headset
  float around = 0;           // the azimuth in the middle of that view
};

// The seconds from one drawing of a page to the next. Two of them show something moving. used: its window is the one in
// use, not one next to a game
inline double Every(int page, bool used) {
  if (page == kTracking) return used ? 1 / 30. : 1 / 10.;
  return page == kCameras ? 1 / 30. : 0.2;
}

// the frame's whole window, filling the display
void Draw(Model &m, View &v, Actions &a);

// "owner/name", as GitHub allows them
bool ValidRepo(const char *s);
bool SameRepo(const std::string &a, const std::string &b);  // GitHub's names ignore case

// openhouse is SteamVR's lighthouse driver now
bool Openhouse(const Model &m);

// its model in SteamVR, for a headset without one SteamVR's own headset, else a plain one of its kind
const room::Mesh *ShapeOf(const Model &m, const Device &d);

// Prop_ControllerType ("vive_tracker_left_foot") as a name ("Left foot tracker")
std::string TrackerRole(const std::string &type);
// a firmware version as people compare it: Valve's are the second they were built ("2018-11-09"), others a number. From
// the driver's text ("1541806442 RUNNER-WATCHMAN$... FPGA 531...") when it gives no number. "" when there's none
std::string FirmwareText(uint64_t version, const std::string &text);
std::string HardwareText(const std::string &revision);  // "product 129 rev 1.5.9 lot 2000/0/0 0": "1.5.9"

}  // namespace lhs::ui
