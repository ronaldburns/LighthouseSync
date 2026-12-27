// LighthouseSync dashboard: what the pages show (Model) and what they can ask for (Actions). Filled by the Windows
// dashboard from the driver's shared memory, SteamVR, Bluetooth, GitHub and the headset's panel (its updater, through
// src/common/lhs_panel.h). No platform headers here.
#pragma once
#include <stdint.h>

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../common/lhs_dots.h"
#include "../common/lhs_fork.h"
#include "../common/lhs_room.h"
#include "shapes.h"

namespace lhs {

enum DeviceKind { kDevHmd, kDevStation, kDevController, kDevTracker, kDevOther };

// a SteamVR device's pose (standing space, metres), for the tracking view
struct Device {
  int kind = kDevOther;
  std::string serial, model;
  std::string shape;      // its 3D model's name in SteamVR
  bool tracking = false;  // pose valid and running OK
  float p[3] = {};
  float R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};  // rotation, rows
  bool lighthouse = false;   // the lighthouse driver's (SteamVR's or openhouse), not the headset's
  std::string driver;        // Prop_DriverVersion: "openhouse 1.0.5"
  std::string role;          // "Left controller", "Waist tracker"
  std::string channel;       // a base station's
  std::string dongle;        // the receiver it talks through
  float battery = -1;        // 0..1, -1 not known
  bool charging = false;
  std::string maker, firmware, radio, hardware;  // as its driver reports them, "" when it doesn't
  bool update = false;       // its driver says there's newer firmware
};

// a lighthouse dongle plugged into this PC, from Windows' own list (usb_dongles.h)
struct UsbDongle {
  std::string serial;
  bool doorman = false;      // openhouse's firmware, else Valve's
};

// how steadily a device tracks, sampled by the dashboard while SteamVR has it connected
constexpr int kTrackKept = 300;  // seconds
struct TrackStats {
  std::deque<uint8_t> secs;   // one a second, newest last: 0 not connected, 1 tracked all of it, 2 lost for some
  double tracked = 0, total = 0;  // s since the dashboard started
  int drops = 0;              // times it was lost
  bool ok = false, here = false;  // now
  uint8_t cur = 0;            // the second under way
};

enum PowerState { kPowerUnknown = -1, kPowerSleep = 0, kPowerStarting = 1, kPowerStandby = 2, kPowerOn = 3 };
enum PowerCmd { kCmdSleep = 0, kCmdOn = 1, kCmdStandby = 2 };

// a Lighthouse 2.0 base station found over Bluetooth
struct StationPower {
  std::string name;  // "LHB-1A2B3C4D", as SteamVR's serial
  int state = kPowerUnknown;
  int rssi = 0;
  double seen = 0;   // Model::now of its last advertisement
  bool busy = false; // a command or read is under way
  std::string error;
  int raw = -1;      // the power byte it last read, -1 none
  double read = 0;   // Model::now of that read
};

enum UpdateState { kUpdIdle, kUpdChecking, kUpdCurrent, kUpdAvailable, kUpdDownloading, kUpdInstalled, kUpdFailed };

struct UpdateInfo {
  int state = kUpdIdle;
  std::string latest;      // "v1.26.2"
  std::string repo;        // the repository it's in, "owner/name"
  bool other = false;      // that isn't the one this build came from: its latest is offered whatever its number
  std::string published;   // "2026-10-23"
  std::string notes;       // the release's text
  std::string error;
  std::string checked;     // when it last checked ("14:02"), "" never
  float progress = 0;      // 0..1 while downloading
  bool dev_build = false;  // running from a build folder: updates come from git instead
};

// the headset's own updater (lhs/install-frame.sh), as its panel reports it while connected
struct PanelInfo {
  bool connected = false;
  std::string version;       // the panel's LighthouseSync version
  std::string installed;     // the release installed on the headset
  std::string staged;        // a release downloaded for the next start, "" none
  bool auto_update = false;  // its 6-hourly check is on
  bool checking = false;
  double checked = 0;        // when it last checked, Unix time, 0 never
  std::string result;        // what that check said
  std::string repo;          // the repository it updates from, "" when its panel is too old to say
};

// the dashboard's own settings (dashboard.json next to the driver's data)
struct Prefs {
  float ui_scale = 1.0f;
  bool open_window = true;   // show the desktop window when SteamVR starts
  bool developer = false;    // show the developer pages
  bool auto_check = true;    // look for updates at start and every 6 hours
  std::string repo = LHS_REPO;  // where updates come from. Saved only when it isn't this build's own
  bool wake_stations = false;  // wake base stations when SteamVR starts
  int on_quit = 0;             // when SteamVR quits: 0 leave them, 1 standby, 2 sleep
  std::vector<std::string> known_stations;  // base stations SteamVR has shown on this PC
};

// the cameras' light spots as the driver labels them (lhs_dots.h), for the Cameras page
struct CameraDots {
  bool have = false;         // the running driver sends them
  LhsDotsHead head{};
  std::deque<LhsDot> dots;   // the last kDotsKept seconds, oldest first
};
constexpr double kDotsKept = 20;

// openhouse's own details, while the Devices page is on screen (openhouse_link.h)
struct OpenhouseDevice {
  std::string serial, state;  // "tracking", "coasting", "lost", "acquiring", "disconnected", "uninitialized"
  int battery = -1;           // %
  bool charging = false, connected = false, enabled = true;
  int bases_seen = 0, sensors = 0;  // base stations it sees now, and its sensors they hit
};
struct OpenhouseLinkInfo {  // a dongle's connection to one device: a Doorman slot, or a Watchman dongle
  std::string dongle, device;
  int slot = -1;            // -1: a Watchman dongle
  bool paired = false, linked = false;
  float loss = -1;          // % of its answers lost, -1 not known
  float rate = 0;           // radio frames a second
  int rssi[2] = {};         // dBm at the dongle and at the device, 0 not known
  int firmware = 0;         // the dongle's
  uint32_t radio = 0;       // the device's radio firmware, 0 not known
  bool firmware_old = false, radio_old = false, radio_incompatible = false;
};
struct OpenhouseDongle {
  std::string serial;
  int board = -1;           // 0 Pro Micro, 1 Holyiot, 2 PCA10059, 3 Kuroshin
  bool repeater = false;
  int firmware = 0;         // a repeater's, from its main dongle; the others' are with their slots
  std::string main;         // a repeater's: the dongle it repeats for, "" when that isn't plugged in here
  bool following = false;   // ...and it hears it
  int state = -1;           // ...0 looking for a dongle, 1 standby, 2 relaying, 3 weak signal
};
struct OpenhouseInfo {
  bool connected = false;
  int mixed = -1;           // its setting for 1.0 and 2.0 base stations together: 1 on, 0 off, -1 not known
  std::string version;
  std::vector<OpenhouseDevice> devices;
  std::vector<OpenhouseLinkInfo> links;
  std::vector<OpenhouseDongle> dongles;
};

struct Model {
  double now = 0;  // seconds, monotonic; on Windows the driver's clock too (QPC)

  // driver
  bool have_status = false;  // the driver's shared memory is there
  bool stale = true;         // ...but not updating
  QlhsStatus st{};
  bool have_extra = false;   // the LighthouseSync part of it (an upstream driver hasn't got it)
  LhsExtra ex{};
  CameraDots cams;
  bool have_room = false;    // it says whose base stations it uses (lhs_room.h)
  LhsRoom room{};
  bool have_usb = false;     // the dongles plugged in are known (only while the Devices page is on screen)
  std::vector<UsbDongle> usb;

  // SteamVR
  bool vr = false;
  std::vector<Device> devices;
  std::map<std::string, TrackStats> tracks;  // by serial
  std::map<std::string, room::MeshPtr> shapes;  // SteamVR's 3D models by name, null: it has none
  OpenhouseInfo oh;
  bool have_play_area = false;
  float play_area[4][3] = {};  // corners, standing space

  // Bluetooth
  int ble = 0;  // 0 starting, 1 ready, -1 no adapter, -2 off, -3 not supported
  bool ble_scanning = false;
  std::vector<StationPower> power;

  UpdateInfo upd;
  PanelInfo panel;
  Prefs prefs;
  std::vector<std::string> log;  // tail of questlhsync.log, oldest first
  std::string data_dir;          // %LOCALAPPDATA%\QuestLHSync

  // the last setting change and the driver's answer
  std::string ack_key, ack_text;
  double ack_at = -1;
  std::vector<std::string> restart_keys;  // changed this session, applied at the next SteamVR start
};

struct Actions {
  virtual ~Actions() = default;
  virtual void Command(int cmd) = 0;                                       // QLHS_CMD_*
  virtual void SetSetting(const char *key, const std::string &value) = 0;  // driver_questlhsync.<key>
  virtual void PrefsChanged() = 0;                                         // Model::prefs changed: save
  virtual void Power(const std::string &name, int cmd) = 0;                // name "": every station found
  virtual void Scan() = 0;                                                 // look for base stations again
  virtual void CheckUpdates() = 0;
  virtual void InstallUpdate() = 0;
  virtual void HeadsetCheck() = 0;    // the headset's updater looks for a release now
  virtual void HeadsetInstall() = 0;  // ...and installs the one it downloaded, restarting the headset's SteamVR
  virtual void OpenDataFolder() = 0;
  virtual void OpenUrl(const std::string &url) = 0;
  virtual void Copy(const std::string &text) = 0;
  // VR only: the SteamVR keyboard for a text setting; the result goes to SetSetting(key)
  virtual void EditText(const char *key, const std::string &title, const std::string &value) = 0;
};

}  // namespace lhs
