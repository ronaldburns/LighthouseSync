// LighthouseSync dashboard: --preview renders every page from sample data into PNG files, without SteamVR or the
// driver (for working on the pages, and for screenshots).
#include "preview.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>

#include "gpu.h"
#include "imgui.h"
#include "model_files.h"
#include "openhouse_link.h"
#include "theme.h"
#include "ui.h"

namespace lhs {
namespace {

void Put(char *dst, size_t n, const char *s) { snprintf(dst, n, "%s", s); }

// a Doorman dongle's slots from n on, with nothing paired
static std::string EmptySlots(const char *dongle, int n) {
  std::string s;
  for (; n < 10; n++)
    s += (s.empty() ? "" : ",") + ui::F("{\"serial\":\"%s/%d\",\"connected\":\"\",\"kind\":\"openhouse\",\"slot\":%d,\"paired\":false,\"linked\":false,\"firmware\":50}", dongle, n, n);
  return s;
}

Model Sample(const char *kind) {
  Model m;
  m.now = 1000;
  m.have_status = true;
  m.stale = false;
  QlhsStatus &s = m.st;
  s.magic = QLHS_MAGIC;
  s.version = QLHS_VERSION;
  Put(s.hmd, sizeof s.hmd, "Steam Frame");
  Put(s.hmd_system, sizeof s.hmd_system, "steamlink");
  Put(s.headset, sizeof s.headset, "Steam Frame");
  Put(s.headset_addr, sizeof s.headset_addr, "192.168.1.50:47280");
  Put(s.headset_fw, sizeof s.headset_fw, "SteamOS 3.8");
  s.cam_fps = 60;
  s.spot_rate = 41;
  s.sight_rate = 38;
  s.rtt_ms = 4.2;
  s.expo_ms = 15.3;
  s.expo_learned = 1;
  s.nst = 2;
  Put(s.st[0].serial, sizeof s.st[0].serial, "LHB-1A2B3C4D");
  s.st[0].anchor = 1; s.st[0].support = 432; s.st[0].last_seen = 0.4; s.st[0].dist = 3.4;
  Put(s.st[1].serial, sizeof s.st[1].serial, "LHB-5E6F7A8B");
  s.st[1].measured = 1; s.st[1].support = 337; s.st[1].last_seen = 6.2; s.st[1].dist = 2.1;
  s.state = QLHS_LOCKED;
  s.locked = 1; s.cond = 1;
  s.yaw_deg = -5.76; s.t[0] = -1.071; s.t[1] = 2.124; s.t[2] = 2.432;
  s.med_deg = 0.14; s.nfit = 788; s.locked_for = 754; s.lag_cm = 0.3;
  const char *logs[] = {"21:53:10  seeded from saved stations: yaw -5.765 t [-1.0713, 2.1258, 2.4309] miss 0.0 cm",
                        "21:53:12  Steam Frame at 192.168.1.50: connected",
                        "21:53:12  camera calibration: xrservice",
                        "21:53:41  timing for steamlink: 15.3 ms (best fit 15.3 ms on 212 fast-head sightings)",
                        "21:55:02  lighthouse frame: SteamVR's is 0.75 deg from the reference"};
  for (auto l : logs) { Put(s.log[s.nlog % 8], 120, l); s.nlog++; }

  m.have_extra = true;
  LhsExtra &x = m.ex;
  Put(x.driver_version, sizeof x.driver_version, LHS_VERSION);
  Put(x.repo, sizeof x.repo, LHS_REPO);
  Put(x.module_version, sizeof x.module_version, "v" LHS_VERSION);
  x.updated = 500;
  x.connected_for = 2280;
  x.lines_per_s = 248;
  x.heartbeat_age = 0.6;
  Put(x.heartbeat, sizeof x.heartbeat, "T 1729713242 cams 4 fps 60.0 60.0 60.0 60.0 drop 0");
  x.spot_frames = 548120; x.spot_seen = 92311; x.spot_used = 80544; x.spot_still = 6120; x.spot_fast = 2210;
  x.spot_big = 1508; x.spot_other = 1650; x.spot_dim = 279;
  x.ncam = 4;
  for (int i = 0; i < 4; i++) {
    LhsCam &c = x.cam[i];
    c.id = i; c.mean = 14 + i;
    if (i < 2) { c.w = 1056; c.h = 1024; c.used = 0; continue; }  // the Frame's lower pair isn't read
    c.w = 640; c.h = 480; c.used = 1; c.last = 499.98; c.fps = 30; c.blob_rate = 41 + i * 3;
  }
  // the labelled spots: the head turning slowly under two stations, a lamp, a small bulb and a dim reflection
  LhsDotsHead &h = m.cams.head;
  m.cams.have = true;
  h.aligned = 1; h.nst = 2; h.ncam = 2;
  Put(h.serial[0], sizeof h.serial[0], "LHB-1A2B3C4D");
  Put(h.serial[1], sizeof h.serial[1], "LHB-5E6F7A8B");
  struct Light { float az, el; int kind, station, npx, peak, every; };
  const Light lights[] = {{-38, 22, LHS_DOT_STATION, 0, 9, 255, 2}, {84, 27, LHS_DOT_STATION, 1, 7, 214, 3},
                          {-12, 44, LHS_DOT_LAMP, -1, 620, 255, 1}, {28, 12, LHS_DOT_LIGHT, -1, 14, 255, 1},
                          {-70, 35, LHS_DOT_DIM, -1, 6, 96, 2},     {47, 50, LHS_DOT_DIM, -1, 5, 70, 3}};
  h.st_az[0] = -38; h.st_el[0] = 22; h.st_az[1] = 84; h.st_el[1] = 27;
  // a camera of 250 px/rad looking 35 degrees to its side and 30 up, as an angle from its middle
  auto pixel = [](int cam, float head, float az, float el, float &px, float &py) {
    const float mid = head + (cam == 2 ? -35.f : 35.f), r = 3.14159265f / 180.f;
    float a = (az - mid) * r, e = el * r, e0 = 30 * r;
    float vx = cosf(e) * sinf(a), vy = sinf(e) * cosf(e0) - cosf(e) * cosf(a) * sinf(e0),
          vz = sinf(e) * sinf(e0) + cosf(e) * cosf(a) * cosf(e0);
    float rr = sqrtf(vx * vx + vy * vy), th = atan2f(rr, vz);
    float ux = rr > 0 ? vx / rr : 0, uy = rr > 0 ? -vy / rr : -1;
    px = 320 + ux * th * 250; py = 240 + uy * th * 250;
    if (px >= 0 && py >= 0 && px < 640 && py < 480) return true;
    px = ux; py = uy;
    return false;
  };
  const int kShots = 600;  // 20 s at 30 a second
  uint32_t rnd = 7;
  auto noise = [&] { rnd = rnd * 1664525u + 1013904223u; return (float)((rnd >> 16) % 2001) / 1000.f - 1.f; };
  auto spread = [&] { return (noise() + noise() + noise()) * 0.6f; };  // most of it near 0
  for (int f = 0; f <= kShots; f++) {
    const double t = m.now - 0.01 - (kShots - f) / 30.0;
    const float head = 6 - (kShots - f) * 0.35f;
    for (int cam = 2; cam < 4; cam++)
      for (int k = 0; k < 6; k++) {
        const Light &l = lights[k];
        float px, py;
        if ((f + k) % l.every || !pixel(cam, head, l.az, l.el, px, py)) continue;
        LhsDot o{};
        o.t = t; o.cam = (int8_t)cam; o.kind = (int8_t)l.kind; o.station = (int8_t)l.station; o.aimed = 1;
        o.x10 = (int16_t)((px + noise() * 0.6f) * 10); o.y10 = (int16_t)((py + noise() * 0.6f) * 10);
        o.npx = (int16_t)(l.npx + (int)(noise() * 2)); o.peak = (int16_t)l.peak;
        o.dx = l.station < 0 ? 0 : 0.04f + spread() * 0.14f; o.dy = l.station < 0 ? 0 : -0.03f + spread() * 0.12f;
        o.az = l.az + noise() * 0.2f; o.el = l.el + noise() * 0.2f;
        m.cams.dots.push_back(o);
        if (f == kShots) {
          LhsCam &c = x.cam[cam];
          c.b[c.nb] = LhsBlob{o.x10, o.y10, o.npx, o.peak};
          c.nblobs = ++c.nb;
        }
      }
  }
  h.head_az = 6; h.head_el = 4;
  for (int i = 0; i < 2; i++) {
    LhsCamView &c = h.cam[i];
    c.id = 2 + i; c.t = m.now - 0.01; c.nedge = LHS_DOTS_EDGE;
    for (int k = 0; k < 2; k++) c.st[k].in_view = pixel(c.id, 6, h.st_az[k], h.st_el[k], c.st[k].x, c.st[k].y);
    for (int k = 0; k < LHS_DOTS_EDGE; k++) {
      const int side = LHS_DOTS_EDGE / 4, s4 = k / side;
      const float g = (float)(k % side) / side, r = 3.14159265f / 180.f;
      const float cx[5] = {-320, 320, 320, -320, -320}, cy[5] = {-240, -240, 240, 240, -240};
      float ex = cx[s4] + (cx[s4 + 1] - cx[s4]) * g, ey = cy[s4] + (cy[s4 + 1] - cy[s4]) * g;
      float th = sqrtf(ex * ex + ey * ey), a = th / 250, vx = ex / th * sinf(a), vy = -ey / th * sinf(a), vz = cosf(a);
      float e0 = 30 * r, y = vy * cosf(e0) + vz * sinf(e0), z = vz * cosf(e0) - vy * sinf(e0);
      c.edge[k][0] = 6 + (i ? 35.f : -35.f) + atan2f(vx, z) / r;
      c.edge[k][1] = atan2f(y, sqrtf(vx * vx + z * z)) / r;
    }
  }
  x.enabled = x.gravity = x.hide = 1; x.relay_part = LHS_RELAY_READY; x.level = 2;

  m.vr = true;
  auto dev = [&](int kind, const char *serial, const char *model, float px, float py, float pz, float yaw_deg, bool trk) {
    Device d;
    d.kind = kind; d.serial = serial; d.model = model; d.tracking = trk;
    d.p[0] = px; d.p[1] = py; d.p[2] = pz;
    float y = yaw_deg * 3.14159265f / 180.f, c = cosf(y), sn = sinf(y);
    float R[9] = {c, 0, sn, 0, 1, 0, -sn, 0, c};
    memcpy(d.R, R, sizeof R);
    d.lighthouse = kind != kDevHmd;
    m.devices.push_back(d);
  };
  auto shape = [&](const char *name, float tilt) {  // how its last device looks, and how far it looks down
    Device &d = m.devices.back();
    d.shape = name;
    const float c = cosf(tilt * 3.14159265f / 180), sn = sinf(tilt * 3.14159265f / 180);
    for (int r = 0; r < 9; r += 3) {
      const float y = d.R[r + 1], z = d.R[r + 2];
      d.R[r + 1] = y * c - z * sn, d.R[r + 2] = y * sn + z * c;
    }
    static std::map<std::string, room::MeshPtr> read;
    if (!read.count(name)) read[name] = LoadModelFiles(name);
    m.shapes[name] = read[name];
  };
  dev(kDevHmd, "", "Steam Frame", 0.2f, 1.65f, 0.1f, 20, true);
  shape("generic_hmd", 8);
  dev(kDevStation, "LHB-1A2B3C4D", "Valve SR Imp", -1.9f, 2.2f, -1.7f, -135, true);
  shape("lh_basestation_valve_gen2", 28);
  dev(kDevStation, "LHB-5E6F7A8B", "Valve SR Imp", 1.8f, 2.1f, 1.6f, 45, true);
  shape("lh_basestation_valve_gen2", 28);
  dev(kDevTracker, "LHR-2B7D4E90", "VIVE Tracker Pro MV", 0.1f, 1.0f, 0.15f, 0, true);
  shape("{htc}vr_tracker_vive_1_0", 0);
  dev(kDevTracker, "LHR-0F31A2B4", "VIVE Tracker Pro MV", 0.3f, 0.1f, 0.3f, 0, true);
  shape("{htc}vr_tracker_vive_1_0", -50);
  dev(kDevTracker, "LHR-77D0E911", "VIVE Tracker 3.0 MV", 0.05f, 0.1f, 0.2f, 0, false);
  shape("{htc}vr_tracker_vive_3_0", -50);
  dev(kDevController, "LHR-C04E8A35", "Knuckles Right", 0.6f, 1.1f, 0.0f, 0, true);
  shape("{indexcontroller}valve_controller_knu_1_0_right", 25);
  // the devices' details, and five minutes of tracking with a few losses
  m.have_room = true;
  LhsRoom &rm = m.room;
  rm.magic = LHS_ROOM_MAGIC; rm.version = LHS_ROOM_VERSION; rm.settled = rm.levelled = 1;
  auto rst = [&](const char *serial, int visible, int placed, int used, double sigma) {
    LhsRoomStation &t = rm.st[rm.nst++];
    Put(t.serial, sizeof t.serial, serial);
    t.visible = visible; t.placed = placed; t.used = used; t.sigma = sigma;
  };
  rst("LHB-1A2B3C4D", 1, 1, 1, -1);
  rst("LHB-5E6F7A8B", 1, 1, 1, -1);
  const char *roles[] = {"", "", "", "Waist tracker", "Left foot tracker", "Right foot tracker", "Right controller"};
  const char *rx[] = {"", "", "", "5D20B7E148", "9B02C41D77", "1F6A90E3C5", "3C81D5520E"};
  const float bat[] = {-1, -1, -1, 0.82f, 0.61f, 0.11f, 0.95f};
  for (size_t i = 0; i < m.devices.size(); i++) {
    Device &d = m.devices[i];
    if (d.kind == kDevStation) d.channel = i == 1 ? "1" : "3", d.maker = "Valve", d.firmware = "3009";
    if (i < 3) continue;
    d.role = roles[i]; d.dongle = rx[i]; d.battery = bat[i]; d.charging = i == 6;
    d.maker = i == 6 ? "Valve" : "HTC";
    d.firmware = ui::FirmwareText(0, i == 6 ? "1632527133 watchman 2021-09-24 FPGA 538(2.26/10/2)" : i == 5 ? "1667498453 watchman" : "1541806442 watchman");
    d.radio = ui::FirmwareText(i == 6 ? 1632527279 : i == 5 ? 1636591117 : 1541801793, "");
    d.hardware = ui::HardwareText(i == 6 ? "product 129 rev 21.11.9 lot 2019/6/28 0" : i == 5 ? "product 137 rev 1.2.5 lot 2021/1/1 0" : "product 128 rev 2.1.6 lot 2018/1/1 0");
    d.update = i == 4;
    TrackStats &t = m.tracks[d.serial];
    for (int k = 0; k < (i == 6 ? 170 : kTrackKept); k++)
      t.secs.push_back(i == 5 ? (k > 270 || k % 61 < 4 ? 2 : 1) : i == 4 && k == 120 ? 2 : 1);
    t.total = 1260; t.tracked = i == 5 ? 1130 : i == 4 ? 1259 : 1260; t.drops = i == 5 ? 7 : i == 4 ? 1 : 0;
    t.ok = d.tracking; t.here = true;
  }
  // the four dongles in use, and one plugged in that nothing uses
  m.have_usb = true;
  for (int i : {3, 4, 5, 6}) m.usb.push_back({rx[i], false});
  m.usb.push_back({"A71C0F3E62", false});
  m.have_play_area = true;
  float pa[4][3] = {{-1.5f, 0, -1.2f}, {1.5f, 0, -1.2f}, {1.5f, 0, 1.2f}, {-1.5f, 0, 1.2f}};
  memcpy(m.play_area, pa, sizeof pa);

  m.ble = 1;
  StationPower p1;
  p1.name = "LHB-1A2B3C4D"; p1.state = kPowerOn; p1.rssi = -58; p1.seen = 999; p1.raw = 0x0b; p1.read = 980;
  StationPower p2 = p1;
  p2.name = "LHB-5E6F7A8B"; p2.rssi = -71;
  StationPower p3 = p1;
  p3.name = "LHB-90AB12CD"; p3.state = kPowerSleep; p3.rssi = -84; p3.raw = 0x00;
  m.power = {p1, p2, p3};

  m.upd.state = kUpdAvailable;
  m.upd.latest = "v1.99.1";
  m.upd.published = "2026-12-30";
  m.upd.checked = "21:40";
  m.upd.notes =
      "## TLDR\n\n- **The Tracking view** keeps base stations SteamVR lost for a moment.\n- Settings changed in VR save right away.\n"
      "- [QuestLHSync 1.99](https://example.com/releases): faster first lock on the Steam Frame.\n\n## In detail\n\n### Not shown\n";
  m.prefs.developer = true;
  m.data_dir = "C:\\Users\\you\\AppData\\Local\\LHSync";
  for (int i = 0; i < 60; i++)
    m.log.push_back(ui::F("2026-10-23 21:%02d:%02d  sample log line %d: lighthouse frame, sightings, timing", 10 + i * 7 / 60, i * 7 % 60, i));

  if (!strcmp(kind, "acquiring")) {
    s.state = QLHS_ACQUIRING; s.locked = 0; s.med_deg = -1; s.nfit = 0; s.yaw_deg = 0; s.locked_for = -1;
    s.st[1].last_seen = -1; s.st[1].support = 0; s.expo_learned = 0;
    m.cams.head.aligned = 0;
    for (LhsDot &o : m.cams.dots)
      if (o.kind == LHS_DOT_STATION) o.kind = LHS_DOT_LIGHT, o.station = -1;
    m.upd.state = kUpdCurrent;
  } else if (!strcmp(kind, "searching")) {
    s.state = QLHS_SEARCHING; s.headset_addr[0] = 0; s.cam_fps = 0; s.rtt_ms = 0; s.locked = 0; s.nfit = 0;
    s.med_deg = -1; s.yaw_deg = 0; s.locked_for = -1; x.module_version[0] = 0; x.ncam = 0;
    m.cams = CameraDots();
    m.upd.state = kUpdIdle;
  } else if (!strcmp(kind, "crowd")) {  // a bigger room with a base station in each corner, and trackers all over the body
    const float corner[2][2] = {{-3.2f, -2.8f}, {3.1f, 2.7f}};
    for (int i = 0; i < 2; i++) m.devices[1 + i].p[0] = corner[i][0], m.devices[1 + i].p[2] = corner[i][1];
    dev(kDevStation, "LHB-90AB12CD", "Valve SR Imp", 3.2f, 2.3f, -2.7f, 135, true);
    shape("lh_basestation_valve_gen2", 28);
    dev(kDevStation, "LHB-7C2D88E1", "HTC V2-XD/XE", -3.1f, 2.3f, 2.6f, -50, false);
    shape("lh_basestation_vive", 28);
    dev(kDevController, "LHR-5A0C19F7", "Knuckles Left", -0.35f, 1.15f, -0.15f, 10, true);
    shape("{indexcontroller}valve_controller_knu_1_0_left", 25);
    dev(kDevTracker, "LHR-1E5B7730", "VIVE Tracker 3.0 MV", 0.15f, 1.35f, 0.02f, 180, true);
    shape("{htc}vr_tracker_vive_3_0", 0);
    dev(kDevTracker, "LHR-8810F2C6", "Tundra Tracker", 0.33f, 0.52f, 0.12f, 180, true);
    shape("{tundra_labs}tundra_tracker", 0);
    dev(kDevTracker, "LHR-63D4A09B", "Tundra Tracker", 0.03f, 0.52f, 0.1f, 180, true);
    shape("{tundra_labs}tundra_tracker", 0);
    dev(kDevTracker, "LHR-F7719E2D", "Tundra Tracker", 0.5f, 1.3f, 0.12f, 90, true);
    shape("{tundra_labs}tundra_tracker", 0);
    dev(kDevTracker, "LHR-0B96C3E8", "Tundra Tracker", -0.17f, 1.3f, 0.12f, -90, false);
    shape("{tundra_labs}tundra_tracker", 0);
  } else if (!strcmp(kind, "plain")) {  // without SteamVR's models
    m.shapes.clear();
  } else if (!strcmp(kind, "stale")) {
    m.stale = true;
  } else if (!strcmp(kind, "copied")) {  // SteamOS sending one camera's picture for two
    x.cam[3].used = LHS_CAM_COPY + 2;
    Put(m.room.headset_fw, sizeof m.room.headset_fw, "SteamOS 20261201.6121205");
    m.cams.head.ncam = 3;
    m.upd.state = kUpdCurrent;
  } else if (!strcmp(kind, "othersource")) {  // following somebody's fork, on the PC only
    m.prefs.repo = m.upd.repo = "someone/LighthouseSync";
    m.upd.other = true;
    m.upd.latest = "v1.2.0";
    m.panel.connected = m.panel.auto_update = true;
    m.panel.version = m.panel.installed = "v1.28.3";
    m.panel.repo = LHS_REPO;
    m.panel.checked = (double)time(nullptr) - 2 * 3600;
    m.panel.result = "v1.28.3 is the latest release";
  } else if (!strcmp(kind, "olddriver")) {  // a driver from before the labelled spots and the Devices page
    m.cams = CameraDots();
    m.have_room = false;
    memset(&m.room, 0, sizeof m.room);
  } else if (!strncmp(kind, "openhouse", 9)) {
    // openhouse in place of SteamVR's lighthouse driver: two dongles and a repeater
    rm.source = LHS_ROOM_OPENHOUSE;
    Put(rm.room, sizeof rm.room, "sample");
    rm.st[0].sigma = 0.0021; rm.st[1].sigma = 0.0034; rm.st[0].origin = 1; rm.still_for = 900; rm.moves = 1;
    rst("LHB-90AB12CD", 1, 1, 0, 0.061);
    for (Device &d : m.devices)
      if (d.lighthouse) {  // it reports no firmware of theirs
        d.driver = "openhouse 1.0.5";
        d.firmware.clear(), d.radio.clear(), d.hardware.clear();
        d.update = false;
      }
    dev(kDevStation, "LHB-90AB12CD", "HTC V2-XD/XE", -1.7f, 2.3f, 1.5f, -45, true);
    shape("lh_basestation_vive", 28);
    m.devices.back().maker = "HTC"; m.devices.back().channel = "b"; m.devices.back().driver = "openhouse 1.0.5";
    m.usb = {{"OHDG-1234ABCD", true}, {"OHDG-5E6F7788", true}, {"OHDG-90AB34CD", true}};
    // as its driver sends it, through the same reader
    ParseOpenhouseState(
        std::string("{\"bases\":[],\"devices\":["
        "{\"serial\":\"LHR-2B7D4E90\",\"state\":\"tracking\",\"battery\":82,\"connected\":true,\"enabled\":true,\"basesSeen\":2,\"coverage\":[{\"base\":\"LHB-1A2B3C4D\",\"frames\":50,\"sensors\":9},{\"base\":\"LHB-5E6F7A8B\",\"frames\":50,\"sensors\":7}]},"
        "{\"serial\":\"LHR-0F31A2B4\",\"state\":\"coasting\",\"battery\":61,\"connected\":true,\"enabled\":true,\"basesSeen\":1,\"coverage\":[{\"base\":\"LHB-5E6F7A8B\",\"frames\":12,\"sensors\":4}]},"
        "{\"serial\":\"LHR-77D0E911\",\"state\":\"lost\",\"battery\":11,\"connected\":true,\"enabled\":true,\"basesSeen\":0,\"coverage\":[]},"
        "{\"serial\":\"LHR-C04E8A35\",\"state\":\"tracking\",\"battery\":95,\"charging\":true,\"connected\":true,\"enabled\":true,\"basesSeen\":2,\"coverage\":[{\"base\":\"LHB-1A2B3C4D\",\"frames\":50,\"sensors\":11}]}],"
        "\"receivers\":["
        "{\"serial\":\"OHDG-1234ABCD/0\",\"connected\":\"LHR-2B7D4E90\",\"kind\":\"openhouse\",\"slot\":0,\"paired\":true,\"linked\":true,\"loss\":0.3,\"rssi\":[-48,-51],\"framesPerSec\":240,\"firmware\":50,\"radio\":167772183,\"radioOld\":false},"
        "{\"serial\":\"OHDG-1234ABCD/1\",\"connected\":\"LHR-0F31A2B4\",\"kind\":\"openhouse\",\"slot\":1,\"paired\":true,\"linked\":true,\"loss\":7.8,\"rssi\":[-74,-71],\"framesPerSec\":236,\"firmware\":50,\"radio\":167772183,\"radioOld\":true},"
        "{\"serial\":\"OHDG-1234ABCD/2\",\"connected\":\"LHR-77D0E911\",\"kind\":\"openhouse\",\"slot\":2,\"paired\":true,\"linked\":true,\"loss\":31.0,\"rssi\":[-88,-84],\"framesPerSec\":170,\"firmware\":50,\"radio\":167772183,\"radioOld\":false},")
        + EmptySlots("OHDG-1234ABCD", 3) + ","
        + "{\"serial\":\"OHDG-5E6F7788/0\",\"connected\":\"LHR-C04E8A35\",\"kind\":\"openhouse\",\"slot\":0,\"paired\":true,\"linked\":true,\"loss\":0.1,\"rssi\":[-45,-47],\"framesPerSec\":242,\"firmware\":50,\"radio\":167772183,\"radioOld\":false},"
        + EmptySlots("OHDG-5E6F7788", 1) + "],"
        + "\"dongles\":[{\"serial\":\"OHDG-1234ABCD\",\"role\":\"main\",\"board\":1,\"repeaters\":[{\"serial\":\"OHDG-90AB34CD\",\"firmware\":50}]},{\"serial\":\"OHDG-5E6F7788\",\"role\":\"main\",\"board\":1},"
        "{\"serial\":\"OHDG-90AB34CD\",\"role\":\"repeater\",\"board\":0,\"main\":\"OHDG-1234ABCD\",\"following\":true,\"state\":2}],"
        "\"settings\":{\"mixedLight\":true},\"type\":\"state\"}",
        m.oh);
    m.oh.connected = !m.oh.devices.empty();
    m.oh.version = "1.0.5";
    m.upd.state = kUpdCurrent;
    if (!strcmp(kind, "openhouse-settling")) {
      rm.settled = rm.levelled = 0; rm.still_for = 0; rm.moves = 0;
      rm.st[1].placed = rm.st[1].used = 0; rm.st[1].sigma = -1;
      s.state = QLHS_NO_STATIONS; s.nst = 0; s.locked = 0; s.nfit = 0; s.yaw_deg = 0; s.med_deg = -1; s.locked_for = -1;
      m.cams.head.aligned = m.cams.head.nst = 0;
      m.cams.dots.clear();
      m.oh = OpenhouseInfo();
    }
  } else if (!strcmp(kind, "headset")) {
    m.panel.connected = true;
    m.panel.version = "v1.26.3";
    m.panel.installed = "v1.26.3";
    m.panel.staged = "v1.26.4";
    m.panel.auto_update = true;
    m.panel.checked = (double)time(nullptr) - 2 * 3600;
    m.panel.result = "Downloaded v1.26.4.";
  }
  return m;
}

// ---------------------------------------------------------------- PNG (stored deflate)

uint32_t Crc(const uint8_t *d, size_t n, uint32_t c = 0xFFFFFFFFu) {
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return c;
}

struct NoActions : Actions {
  void Command(int) override {}
  void SetSetting(const char *, const std::string &) override {}
  void PrefsChanged() override {}
  void Power(const std::string &, int) override {}
  void Scan() override {}
  void CheckUpdates() override {}
  void InstallUpdate() override {}
  void OpenDataFolder() override {}
  void OpenUrl(const std::string &) override {}
  void Copy(const std::string &) override {}
  void EditText(const char *, const std::string &, const std::string &) override {}
  void HeadsetCheck() override {}
  void HeadsetInstall() override {}
};

}  // namespace

bool WritePng(const char *path, const swr::Image &img) {
  std::vector<uint8_t> raw;
  raw.reserve((size_t)img.h * (img.w * 4 + 1));
  for (int y = 0; y < img.h; y++) {
    raw.push_back(0);
    const uint8_t *row = (const uint8_t *)&img.px[(size_t)y * img.w];
    raw.insert(raw.end(), row, row + (size_t)img.w * 4);
  }
  std::vector<uint8_t> z = {0x78, 0x01};
  for (size_t o = 0; o < raw.size(); o += 65535) {
    size_t n = std::min<size_t>(65535, raw.size() - o);
    z.push_back((uint8_t)(o + n == raw.size()));
    z.push_back((uint8_t)(n & 255)); z.push_back((uint8_t)(n >> 8));
    z.push_back((uint8_t)(~n & 255)); z.push_back((uint8_t)((~n >> 8) & 255));
    z.insert(z.end(), raw.begin() + o, raw.begin() + o + n);
  }
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
  uint32_t ad = (b << 16) | a;
  for (int i = 3; i >= 0; i--) z.push_back((ad >> (8 * i)) & 255);
  FILE *f = fopen(path, "wb");
  if (!f) return false;
  auto be = [&](uint32_t v) { uint8_t q[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}; fwrite(q, 1, 4, f); };
  auto chunk = [&](const char *t, const std::vector<uint8_t> &d) {
    be((uint32_t)d.size());
    std::vector<uint8_t> td(t, t + 4);
    td.insert(td.end(), d.begin(), d.end());
    fwrite(td.data(), 1, td.size(), f);
    be(Crc(td.data(), td.size()) ^ 0xFFFFFFFFu);
  };
  const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  int w = img.w, h = img.h;
  chunk("IHDR", {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16),
                 (uint8_t)(h >> 8), (uint8_t)h, 8, 6, 0, 0, 0});
  chunk("IDAT", z);
  chunk("IEND", {});
  fclose(f);
  return true;
}

int RunPreview(const char *dir, const char *kind, int w, int h, float scale) {
  ImFontAtlas *atlas = IM_NEW(ImFontAtlas)();
  ui::LoadFonts(atlas);
  ImGuiContext *ctx = ImGui::CreateContext(atlas);
  ImGui::SetCurrentContext(ctx);
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
  io.DisplaySize = ImVec2((float)w, (float)h);
  io.DeltaTime = 1.f / 30;
  ui::ApplyStyle(scale);
  Model m = Sample(kind);
  NoActions acts;
  swr::Image img;
  img.Resize(w, h);
  Gpu gpu;
  if (!gpu.Start() && !gpu.Start(nullptr, true)) return 1;
  static const char *names[] = {"overview", "stations", "devices", "tracking", "settings", "updates", "cameras", "diagnostics", "log", "cameras-around",
                                "tracking-flat", "tracking-turned", "tracking-above", "tracking-front", "tracking-close"};
  int fails = 0;
  for (int p = 0; p < (int)(sizeof names / sizeof *names); p++) {
    ui::View v;
    v.page = p < ui::kPageCount ? p : p == ui::kPageCount ? ui::kCameras : ui::kTracking;
    v.cam_view = p == ui::kPageCount;
    v.track_view = p == ui::kPageCount + 1;
    if (p == ui::kPageCount + 2) v.turn_to = {-62, 44};
    if (p == ui::kPageCount + 3) v.turn_to = {0, 90};
    if (p == ui::kPageCount + 4) v.turn_to = {0, 0};
    if (p == ui::kPageCount + 5) v.turn_to = {-24, 16, 11, {0.3f, -1, 0.33f}};
    v.turn = v.turn_to;
    for (int f = 0; f < 3; f++) {
      ui::AtlasNewFrame(atlas);
      ImGui::NewFrame();
      ui::Draw(m, v, acts);
      ImGui::Render();
      if (!gpu.Draw(ImGui::GetDrawData(), img, ui::col::bg)) return 1;
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/%s-%s.png", dir, kind, names[p]);
    if (!WritePng(path, img)) fails++;
  }
  ImGui::DestroyContext(ctx);
  IM_DELETE(atlas);
  return fails ? 1 : 0;
}

}  // namespace lhs
