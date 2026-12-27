#include "ui.h"

#include <ctype.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include <algorithm>

#include "imgui_internal.h"

namespace lhs::ui {
namespace {

// ---------------------------------------------------------------- wording

std::string Ago(double s) {
  if (s < 0) return "Not yet";
  if (s < 1.5) return "Now";
  if (s < 90) return F("%.0f s ago", s);
  if (s < 5400) return F("%.0f min ago", s / 60);
  return F("%.1f h ago", s / 3600);
}

std::string Dur(double s) {
  if (s < 90) return F("%.0f s", s);
  if (s < 5400) return F("%.0f min", s / 60);
  return F("%.1f h", s / 3600);
}

struct StateLine {
  const char *title;
  const char *sub;
  ImU32 color;
};

StateLine State(const Model &m) {
  const QlhsStatus &s = m.st;
  if (!m.have_status)
    return {"Driver not loaded",
            "SteamVR hasn't loaded the LighthouseSync driver. Check that it's turned on in SteamVR's settings, under "
            "Startup / Shutdown, Manage add-ons.",
            col::bad};
  if (m.stale) return {"Driver not running", "The driver isn't updating. Restart SteamVR.", col::bad};
  switch (s.state) {
    case QLHS_NO_HMD:
      return {"Waiting for a supported headset",
              s.hmd[0] ? "SteamVR's headset isn't " QLHS_HEADSETS ", so the lighthouse space is left alone. Turn on Any "
                         "headset in Settings to use it anyway."
                       : "Start your streaming app: Steam Link, Air Link, Virtual Desktop, ALVR, Pico Connect or another.",
              col::dim};
    case QLHS_SEARCHING:
      return {"Looking for the headset",
              "No headset running lhsyncd answers on the network. Is it awake and on the same network? If your router "
              "drops broadcasts, enter the headset's address in Settings.",
              col::warn};
    case QLHS_CONNECTING: return {"Connecting", "Found the headset, opening the camera stream.", col::warn};
    case QLHS_NO_CAMERAS:
      return {"No camera frames", "Connected, but the tracking cameras send nothing. Put the headset on or wake it.",
              col::bad};
    case QLHS_NO_STATIONS:
      if (Openhouse(m))
        return {"Waiting for OpenHouse's base stations",
                "OpenHouse is still working out where they are. Move a tracker or controller around the room until it has "
                "placed at least two. The Devices page shows how far it is.",
                col::warn};
      return {"Waiting for base stations",
              "SteamVR shows base stations only while a lighthouse device, such as a tracker or controller, is on. Turn "
              "one on.",
              col::warn};
    case QLHS_ACQUIRING:
      if (Openhouse(m) && m.have_room && !m.room.settled)
        return {"Waiting for OpenHouse's room to settle",
                m.room.levelled ? "It's still adjusting where the base stations are. This takes a few seconds."
                                : "It's still finding which way is level. Look around at your base stations: once three of them fit "
                                  "what the cameras see, it starts without waiting for that.",
                col::warn};
      return {"Finding the base stations",
              s.head_still == 2 ? "SteamVR isn't getting your head's motion. Is SteamVR's view in the headset, not a "
                                  "desktop view?"
              : s.head_still    ? "The headset isn't moving, so its camera frames wait. Put it on and look around the room."
                                : "Look around the room so the cameras catch both base stations' flashes.",
              col::warn};
    case QLHS_LOCKED:
      if (s.paused) return {"Locked, corrections paused", "Lighthouse devices stay where they are until you resume.", col::warn};
      return {"Locked", "Lighthouse devices follow the headset's own tracking.", col::good};
    case QLHS_DISABLED:
      return {"Turned off", "Turn on Align lighthouse devices on the Settings page to use it.", col::dim};
    case QLHS_WIRED:
      return {"Wired headset", "SteamVR's headset is a wired one, so LighthouseSync stays out of the way.", col::dim};
    default: return {"Starting", "", col::dim};
  }
}

const char *StateName(int st) {
  static const char *n[] = {"Starting",  "No supported headset", "Searching", "Connecting", "No camera frames",
                            "No base stations", "Acquiring", "Locked", "Turned off", "Wired headset"};
  return st >= 0 && st < (int)(sizeof n / sizeof *n) ? n[st] : "Unknown";
}

bool Same(const char *a, const char *b) {
  for (; *a && *b; a++, b++)
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
  return *a == *b;
}

const StationPower *PowerOf(const Model &m, const char *serial) {
  for (const auto &p : m.power)
    if (Same(p.name.c_str(), serial)) return &p;
  return nullptr;
}

// seen: the headset's cameras see it now, so it's on whatever it reads
const char *PowerText(const StationPower &p, ImU32 *c, bool seen = false) {
  if (p.busy) { *c = col::dim; return "Working"; }
  switch (seen && p.state == kPowerStarting ? kPowerOn : p.state) {
    case kPowerOn: *c = col::good; return "On";
    case kPowerStandby: *c = col::warn; return "Standby";
    case kPowerSleep: *c = col::dim; return "Sleeping";
    case kPowerStarting: *c = col::warn; return "Starting";
    default: *c = col::faint; return "Unknown";
  }
}

bool Contains(const std::vector<std::string> &v, const char *k) {
  return std::find(v.begin(), v.end(), std::string(k)) != v.end();
}

// ---------------------------------------------------------------- layout helpers

struct Row {
  ImVec2 top;
  float h;
};

// a page title with room for controls on the right (right_w wide); call TitleEnd after drawing them
Row TitleBegin(const char *title, float right_w) {
  Row r{ImGui::GetCursorScreenPos(), 0};
  Title(title);
  ImVec2 ts = ImGui::GetItemRectSize();
  r.h = ts.y;
  float w = ImGui::GetContentRegionAvail().x;
  if (w < ts.x + S(16) + right_w) ImGui::SetCursorScreenPos(ImVec2(r.top.x, r.top.y + r.h + S(8)));  // under it
  else ImGui::SetCursorScreenPos(ImVec2(r.top.x + w - right_w, r.top.y + (r.h - S(34)) * 0.5f));
  ImGui::BeginGroup();
  return r;
}

void TitleEnd(const Row &r) {
  ImGui::EndGroup();
  float h = std::max(r.h, ImGui::GetItemRectMax().y - r.top.y);
  ImGui::SetCursorScreenPos(r.top);
  ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, h));
  ImGui::Dummy(ImVec2(0, S(6)));
}

float Widths(std::initializer_list<const char *> labels) {
  float w = 0;
  for (const char *l : labels) w += ButtonWidth(l) + S(8);
  return w - S(8);
}

void Gap(float h) { ImGui::Dummy(ImVec2(0, S(h))); }

void DrawSmall(ImDrawList *dl, ImVec2 p, ImU32 c, const char *s) {
  ImGui::PushFont(g_fonts.body, kSmall);
  dl->AddText(ImVec2(IM_TRUNC(p.x), IM_TRUNC(p.y)), ImGui::GetColorU32(c), s);
  ImGui::PopFont();
}

// a command to copy, in a box with a Copy button
void CodeLine(const std::string &code, Actions &a) {
  float w = InnerWidth(), bw = ButtonWidth("Copy"), pad = S(12);
  ImVec2 p = ImGui::GetCursorScreenPos();
  float tw = w - bw - pad * 3;
  ImVec2 ts = Measure(code.c_str(), g_fonts.mono, kSmall, tw);
  float h = std::max(ts.y + pad * 2, S(34) + S(10));
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(IM_COL32(12, 14, 16, 255)), S(8));
  dl->AddRect(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(col::line), S(8), 0, S(1));
  ImGui::PushFont(g_fonts.mono, kSmall);
  dl->AddText(nullptr, 0, ImVec2(p.x + pad, p.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(col::text), code.c_str(), nullptr, tw);
  ImGui::PopFont();
  ImGui::SetCursorScreenPos(ImVec2(p.x + w - bw - S(5), p.y + (h - S(34)) * 0.5f));
  if (Button("Copy##code", kNormal)) a.Copy(code);
  ImGui::SetCursorScreenPos(p);
  ImGui::Dummy(ImVec2(w, h));
}

// a setting's note under its row: the driver's answer, or a restart to come
void SettingNote(const Model &m, const char *key) {
  if (Contains(m.restart_keys, key)) Text("Restart SteamVR to apply this change.", col::warn, g_fonts.body, kSmall);
  else if (m.ack_key == key && m.now - m.ack_at < 4 && !m.ack_text.empty())
    Text(m.ack_text.c_str(), col::faint, g_fonts.body, kSmall);
}

// a driver setting that's on or off
void BoolSetting(const Model &m, Actions &a, const char *key, int32_t value, const char *label, const char *desc,
                 bool enabled) {
  SettingBegin(label, desc, S(40));
  bool v = value != 0;
  if (Toggle(key, &v, enabled)) a.SetSetting(key, v ? "true" : "false");
  SettingEnd();
  SettingNote(m, key);
}

// a text setting in VR: its value, and Edit opens the SteamVR keyboard (the answer comes back through the Actions)
void VrText(Actions &a, const char *key, const char *label, const char *current, const char *placeholder, float cw,
            bool enabled) {
  std::string shown = current[0] ? current : placeholder;
  ImVec2 p = ImGui::GetCursorScreenPos();
  float bw = ButtonWidth("Edit");
  ImDrawList *dl = ImGui::GetWindowDrawList();
  if (!enabled) ImGui::BeginDisabled();
  dl->AddRectFilled(p, ImVec2(p.x + cw - bw - S(8), p.y + S(34)), ImGui::GetColorU32(col::raised), S(7));
  ImGui::PushFont(g_fonts.body, kBody);
  dl->AddText(ImVec2(p.x + S(10), p.y + (S(34) - ImGui::GetFontSize()) * 0.5f),
              ImGui::GetColorU32(current[0] ? col::text : col::faint), shown.c_str());
  ImGui::PopFont();
  ImGui::SetCursorScreenPos(ImVec2(p.x + cw - bw, p.y));
  if (Button(F("Edit##%s", key).c_str(), kNormal, enabled)) a.EditText(key, label, current);
  if (!enabled) ImGui::EndDisabled();
}

// a driver setting that's text: a field on the desktop, the SteamVR keyboard in VR
void TextSetting(const Model &m, View &v, Actions &a, Field &f, const char *key, const char *current,
                 const char *label, const char *desc, const char *placeholder, bool enabled) {
  float cw = S(340);
  SettingBegin(label, desc, cw);
  if (v.vr) {
    VrText(a, key, label, current, placeholder, cw, enabled);
  } else if (TextField(key, f, current, cw, enabled, placeholder)) {
    a.SetSetting(key, f.buf);
  }
  SettingEnd();
  SettingNote(m, key);
}

// ---------------------------------------------------------------- sidebar

void Sidebar(Model &m, View &v) {
  Text(LHS_NAME, col::text, g_fonts.semibold, 17.f);
  Text(F("Version %s", LHS_VERSION).c_str(), col::faint, g_fonts.body, kSmall);
  Gap(22);
  struct Item {
    int page;
    const char *label;
  };
  static const Item main[] = {{kOverview, "Overview"}, {kStations, "Base stations"}, {kDevices, "Devices"},
                              {kTracking, "Tracking view"},
                              {kSettings, "Settings"}, {kUpdates, "Updates"}};
  static const Item dev[] = {{kCameras, "Cameras"}, {kDiagnostics, "Diagnostics"}, {kLog, "Log"}};
  for (const Item &it : main) {
    const char *note = it.page == kUpdates && (m.upd.state == kUpdAvailable || !m.panel.staged.empty()) ? "New" : nullptr;
    if (NavItem(it.label, v.page == it.page, note)) v.page = it.page;
  }
  if (m.prefs.developer) {
    Gap(18);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + S(12));
    Text("Developer", col::faint, g_fonts.medium, kSmall);
    Gap(2);
    for (const Item &it : dev)
      if (NavItem(it.label, v.page == it.page)) v.page = it.page;
  } else if (v.page >= kCameras) {
    v.page = kOverview;
  }
}

// ---------------------------------------------------------------- overview

void HeadsetCard(const Model &m) {
  const QlhsStatus &s = m.st;
  bool conn = s.headset_addr[0] != 0;
  CardTitle("Headset", m.stale ? "Last known" : conn ? "Connected" : "Not connected", conn && !m.stale ? col::good : col::faint);
  Text(s.headset[0] ? s.headset : "None yet", s.headset[0] ? col::text : col::faint, g_fonts.semibold, 21.f);
  Gap(4);
  KeyValue("Address", conn ? s.headset_addr : "None");
  bool frames = s.cam_fps > 0.5;
  KeyValue("Cameras", frames ? F("%.0f frames/s", s.cam_fps) : "No frames",
           frames || s.state < QLHS_NO_CAMERAS ? col::text : col::bad);
  KeyValue("Round trip", s.rtt_ms > 0 ? F("%.1f ms", s.rtt_ms) : "Not measured");
  KeyValue("Pose timing", conn ? F("%.1f ms, %s", s.expo_ms, s.expo_learned ? "learned" : "learning") : "Not measured",
           s.expo_learned || !conn ? col::text : col::warn);
  KeyValue("Bright spots", frames ? F("%.0f/s, %.0f/s used", s.spot_rate, s.sight_rate) : "None",
           s.state == QLHS_ACQUIRING && s.sight_rate < 0.5 ? col::warn : col::text);
  KeyValue("Streamer", s.hmd_system[0] ? s.hmd_system : "None");
  if (m.have_extra) KeyValue("Headset software", m.ex.module_version[0] ? m.ex.module_version : "Unknown");
}

void AlignmentCard(const Model &m) {
  const QlhsStatus &s = m.st;
  bool has = s.locked || s.nfit > 0 || s.yaw_deg != 0;
  CardTitle("Alignment");
  if (has) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    std::string big = F("%.2f°", s.med_deg >= 0 ? s.med_deg : 0.0);
    Text(big.c_str(), s.med_deg >= 0 && s.med_deg < 0.3 ? col::good : col::text, g_fonts.semibold, 21.f);
    ImVec2 bs = ImGui::GetItemRectSize();
    ImVec2 cs = Measure("median sighting error", g_fonts.body, kSmall);
    ImGui::PushFont(g_fonts.body, kSmall);
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + bs.x + S(10), p.y + bs.y - cs.y - S(3)), ImGui::GetColorU32(col::dim),
                                        "median sighting error");
    ImGui::PopFont();
  } else {
    Text("Not aligned yet", col::faint, g_fonts.semibold, 21.f);
  }
  Gap(4);
  KeyValue("Yaw", has ? F("%+.2f°", s.yaw_deg) : "None");
  KeyValue("Offset", has ? F("%.2f, %.2f, %.2f m", s.t[0], s.t[1], s.t[2]) : "None");
  KeyValue("Sightings used", has ? F("%d", s.nfit) : "None");
  KeyValue("Since acquired", s.locked_for >= 0 ? Dur(s.locked_for) : "Not yet");
  KeyValue("Settling", !has ? "Not yet" : s.lag_cm > 0.05 ? F("%.1f cm to go", s.lag_cm) : "Done");
}

std::string StationLine(const Model &m, const QlhsStation &st, bool has) {
  std::string line = st.last_seen < 0 ? "Not seen yet" : st.last_seen < 1.5 ? "Seen now" : "Seen " + Ago(st.last_seen);
  if (has) line += F(", %d sightings", st.support);
  if (st.dist > 0) line += F(", %.1f m", st.dist);
  return line;
}

void StationsCard(const Model &m) {
  const QlhsStatus &s = m.st;
  bool has = s.locked || s.nfit > 0 || s.yaw_deg != 0;
  CardTitle("Base stations", F(Openhouse(m) ? "%d from OpenHouse" : "%d in SteamVR", s.nst).c_str());
  if (s.nst == 0) {
    Wrapped(Openhouse(m) ? "OpenHouse hasn't placed one yet. Move a tracker or controller around the room."
                         : "None in SteamVR yet. They show up while a tracker or controller is on.",
            col::dim, kBody);
    return;
  }
  int n = std::min(s.nst, 5);
  for (int i = 0; i < n; i++) {
    const QlhsStation &st = s.st[i];
    if (i) Gap(2);
    ImVec2 p = ImGui::GetCursorScreenPos();
    Text(st.serial, col::text, g_fonts.medium, kBody);
    const char *role = st.anchor ? "Anchor" : st.measured ? "Measured" : nullptr;
    if (role) {
      ImVec2 rs = Measure(role, g_fonts.body, kSmall);
      ImGui::PushFont(g_fonts.body, kSmall);
      ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + InnerWidth() - rs.x, p.y + S(2)), ImGui::GetColorU32(col::accent), role);
      ImGui::PopFont();
    }
    bool fresh = st.last_seen >= 0 && st.last_seen < 15;
    ImVec2 p2 = ImGui::GetCursorScreenPos();
    Text(StationLine(m, st, has).c_str(), fresh ? col::dim : col::faint, g_fonts.body, kSmall + 0.5f);
    // its power state, from Bluetooth, under the role
    if (const StationPower *pw = PowerOf(m, st.serial); pw && pw->state != kPowerUnknown) {
      ImU32 c;
      const char *t = PowerText(*pw, &c, fresh);
      ImVec2 ts = Measure(t, g_fonts.body, kSmall);
      ImGui::PushFont(g_fonts.body, kSmall);
      ImGui::GetWindowDrawList()->AddText(ImVec2(p2.x + InnerWidth() - ts.x, p2.y + S(1)), ImGui::GetColorU32(c), t);
      ImGui::PopFont();
    }
  }
  if (s.nst > n) Text(F("and %d more", s.nst - n).c_str(), col::faint, g_fonts.body, kSmall);
}

bool CopiedCamera(const Model &m);

// what the driver has noticed that needs the user
void DriverWarnings(const Model &m) {
  if (!m.have_extra || m.stale) return;
  static const struct { const char *code, *text; } kWarnings[] = {
      {"restart_steamvr", "SteamVR was set to use only one driver at a time. That's fixed now. Restart SteamVR."},
      {"space_calibrator_loaded", "Space Calibrator is on too. It also moves your trackers and controllers, so turn one of the two off."},
      {"relay_restart", "Turn your controllers off and on again so the headset can use them, or restart SteamVR."},
      {"part_old", "The software on your headset is older than the one on this PC. The Updates page shows how to update it."},
      {"level_none", "Nothing tells LighthouseSync which way is level yet. A third base station or a tracker with an accelerometer would."},
  };
  const std::string all = F(" %s ", m.ex.warnings);
  for (auto &w : kWarnings)
    if (all.find(F(" %s ", w.code)) != std::string::npos) {
      Notice(w.text, col::warn);
      Gap(4);
    }
  if (m.ex.fault[0]) {
    Notice(F("The headset can't read its cameras: %s", m.ex.fault).c_str(), col::bad);
    Gap(4);
  }
}

void PageOverview(Model &m, View &v, Actions &a) {
  const QlhsStatus &s = m.st;
  StateLine sl = State(m);
  bool live = m.have_status && !m.stale;
  bool confirm = m.now < v.confirm_until;
  const char *pause = s.paused ? "Resume corrections" : "Pause corrections";
  float right = confirm ? Widths({"Recalibrate now", "Cancel"}) : Widths({pause, "Recalibrate"});
  float W = ImGui::GetContentRegionAvail().x;

  ImVec2 top = ImGui::GetCursorScreenPos();
  ImGui::BeginGroup();
  ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + W - right - S(32));
  Text(sl.title, sl.color, g_fonts.semibold, kTitle);
  if (sl.sub[0]) Text(sl.sub, col::dim, g_fonts.body, kBody);
  ImGui::PopTextWrapPos();
  ImGui::EndGroup();
  float lh = ImGui::GetItemRectSize().y;
  ImGui::SetCursorScreenPos(ImVec2(top.x + W - right, top.y + S(2)));
  ImGui::BeginGroup();
  if (confirm) {
    if (Button("Recalibrate now", kDanger, live)) {
      a.Command(QLHS_CMD_RECALIBRATE);
      v.confirm_until = -1;
    }
    ImGui::SameLine(0, S(8));
    if (Button("Cancel")) v.confirm_until = -1;
  } else {
    if (Button(pause, s.paused ? kPrimary : kNormal, live && s.state == QLHS_LOCKED))
      a.Command(s.paused ? QLHS_CMD_RESUME : QLHS_CMD_PAUSE);
    ImGui::SameLine(0, S(8));
    if (Button("Recalibrate", kNormal, live)) v.confirm_until = m.now + 10;
  }
  ImGui::EndGroup();
  ImGui::SetCursorScreenPos(top);
  ImGui::Dummy(ImVec2(W, std::max(lh, S(36))));
  Gap(10);

  if (confirm) {
    Notice("Recalibrating forgets how this room is levelled, where its base stations are and this headset's alignment, "
           "and finds them again.",
           col::warn);
    Gap(4);
  }
  DriverWarnings(m);
  if (m.upd.state == kUpdAvailable) {
    if (Notice((m.upd.other ? F("%s from %s is available.", m.upd.latest.c_str(), m.upd.repo.c_str())
                            : F("LighthouseSync %s is available.", m.upd.latest.c_str())).c_str(), col::accent, "See what's new"))
      v.page = kUpdates;
    Gap(4);
  } else if (m.upd.state == kUpdInstalled) {
    Notice("The update is installed. Restart SteamVR to finish it.", col::good);
    Gap(4);
  }
  if (!m.panel.staged.empty()) {
    if (Notice(F("The headset downloaded %s. It installs the next time the headset starts.", m.panel.staged.c_str()).c_str(),
               col::accent, "Details"))
      v.page = kUpdates;
    Gap(4);
  }
  if (!m.restart_keys.empty()) {
    Notice("Some settings you changed take effect after SteamVR restarts.", col::warn);
    Gap(4);
  }
  if (CopiedCamera(m)) Gap(4);

  float gap = S(16), cw = IM_TRUNC((W - gap * 2) / 3);
  CardsBegin();
  CardBegin(cw);
  HeadsetCard(m);
  CardEnd();
  CardBegin(cw);
  AlignmentCard(m);
  CardEnd();
  CardBegin(W - (cw + gap) * 2);
  StationsCard(m);
  CardEnd();
  CardsEnd();

  CardBegin(W);
  CardTitle("Recent activity");
  uint32_t n = s.nlog;
  if (!n) Text("Nothing yet.", col::faint, g_fonts.body, kBody);
  for (uint32_t i = 0; i < 6 && i < n; i++) {
    uint32_t k = n - 1 - i;
    char line[121];
    memcpy(line, s.log[k % 8], 120);
    line[120] = 0;
    Mono(line, i == 0 ? col::text : col::dim, kSmall);
  }
  CardEnd();
}

// ---------------------------------------------------------------- base stations

const char *BleLine(const Model &m) {
  switch (m.ble) {
    case 1:
      return m.power.empty() ? "Bluetooth is on. Looking for Lighthouse 2.0 base stations." : "Bluetooth is on.";
    case -1: return "This PC has no Bluetooth adapter, so base stations can't be woken or put to sleep from here.";
    case -2: return "Bluetooth is off. Turn it on in Windows settings to control base station power.";
    case -3: return "This PC's Bluetooth doesn't support Bluetooth Low Energy, which base stations use.";
    default: return "Looking for this PC's Bluetooth adapter.";
  }
}

void PowerSettings(Model &m, View &v, Actions &a, bool enabled) {
  SettingBegin("Wake base stations with SteamVR",
               "Turns base stations on over Bluetooth when SteamVR starts, so they're ready when you put the headset on.",
               S(40));
  if (Toggle("wake_stations", &m.prefs.wake_stations, enabled)) a.PrefsChanged();
  SettingEnd();
  Divider();
  static const char *quit[] = {"Leave on", "Standby", "Sleep"};
  float qw = 0;
  for (const char *q : quit) qw += Measure(q, g_fonts.medium, kBody).x + S(24);
  SettingBegin("When SteamVR quits",
               "What base stations do after SteamVR closes. Standby wakes faster, sleep saves the most power.",
               qw + S(6));
  if (Segmented("on_quit", &m.prefs.on_quit, quit, 3, enabled)) a.PrefsChanged();
  SettingEnd();
  (void)v;
}

void PageStations(Model &m, View &v, Actions &a) {
  bool ble = m.ble == 1;
  Row r = TitleBegin("Base stations", Widths({"Scan", "Wake all", "Sleep all"}));
  if (Button("Scan", kNormal, ble && !m.ble_scanning)) a.Scan();
  ImGui::SameLine(0, S(8));
  if (Button("Wake all", kNormal, ble && !m.power.empty())) a.Power("", kCmdOn);
  ImGui::SameLine(0, S(8));
  if (Button("Sleep all", kNormal, ble && !m.power.empty())) a.Power("", kCmdSleep);
  TitleEnd(r);
  Wrapped(BleLine(m), col::dim, kBody);
  Gap(10);

  struct Line {
    std::string name;
    const QlhsStation *st = nullptr;
    const StationPower *pw = nullptr;
  };
  std::vector<Line> lines;
  for (int i = 0; i < m.st.nst && i < 8; i++) lines.push_back({m.st.st[i].serial, &m.st.st[i], PowerOf(m, m.st.st[i].serial)});
  for (const auto &p : m.power) {
    bool dup = false;
    for (const auto &l : lines) dup |= Same(l.name.c_str(), p.name.c_str());
    if (!dup) lines.push_back({p.name, nullptr, &p});
  }

  float W = ImGui::GetContentRegionAvail().x;
  CardBegin(W);
  if (lines.empty()) {
    CardTitle("No base stations yet");
    Wrapped("SteamVR lists base stations while a tracker or controller is on. Bluetooth finds Lighthouse 2.0 base "
            "stations near this PC, even asleep.",
            col::dim, kBody);
  } else {
    bool has = m.st.locked || m.st.nfit > 0 || m.st.yaw_deg != 0;
    float act_w = Widths({"Wake", "Standby", "Sleep"});
    ImGuiTableFlags tf = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX;
    if (ImGui::BeginTable("stations", 6, tf, ImVec2(InnerWidth(), 0))) {
      ImGui::TableSetupColumn("Base station", ImGuiTableColumnFlags_WidthStretch);
      ImGui::TableSetupColumn("Power", ImGuiTableColumnFlags_WidthFixed, S(96));
      ImGui::TableSetupColumn("Seen by the cameras", ImGuiTableColumnFlags_WidthFixed, S(160));
      ImGui::TableSetupColumn("Sightings", ImGuiTableColumnFlags_WidthFixed, S(86));
      ImGui::TableSetupColumn("Distance", ImGuiTableColumnFlags_WidthFixed, S(80));
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, act_w);
      ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
      for (int c = 0; c < 6; c++) {
        ImGui::TableSetColumnIndex(c);
        Text(ImGui::TableGetColumnName(c), col::faint, g_fonts.medium, kSmall);
      }
      float rh = S(48);
      for (size_t i = 0; i < lines.size(); i++) {
        const Line &l = lines[i];
        ImGui::TableNextRow(0, rh);
        float y0 = 0;
        auto cell = [&](int c) {
          ImGui::TableSetColumnIndex(c);
          if (c == 0) y0 = ImGui::GetCursorPosY();
          ImGui::SetCursorPosY(y0 + (rh - S(20)) * 0.5f - S(4));
        };
        cell(0);
        ImVec2 np = ImGui::GetCursorScreenPos();
        Text(l.name.c_str(), col::text, g_fonts.medium, kBody);
        const char *role = l.st ? (l.st->anchor ? "Anchor" : l.st->measured ? "Measured" : nullptr) : nullptr;
        if (role) {
          ImVec2 ns = Measure(l.name.c_str(), g_fonts.medium, kBody);
          ImGui::PushFont(g_fonts.body, kSmall);
          ImGui::GetWindowDrawList()->AddText(ImVec2(np.x + ns.x + S(10), np.y + S(2)), ImGui::GetColorU32(col::accent), role);
          ImGui::PopFont();
        }
        cell(1);
        if (l.pw) {
          ImU32 c;
          const char *t = PowerText(*l.pw, &c, l.st && l.st->last_seen >= 0 && l.st->last_seen < 15);
          Text(t, c);
        } else {
          Text("Not found", col::faint);
        }
        cell(2);
        if (l.st) Text(Ago(l.st->last_seen).c_str(), l.st->last_seen >= 0 && l.st->last_seen < 15 ? col::text : col::dim);
        else Text("Not in SteamVR", col::faint);
        cell(3);
        if (l.st && has) Text(F("%d", l.st->support).c_str());
        cell(4);
        if (l.st && l.st->dist > 0) Text(F("%.1f m", l.st->dist).c_str());
        ImGui::TableSetColumnIndex(5);
        ImGui::SetCursorPosY(y0 + (rh - S(34)) * 0.5f - S(4));
        bool can = ble && l.pw && !l.pw->busy;
        ImGui::PushID((int)i);
        if (Button("Wake", kQuiet, can)) a.Power(l.name, kCmdOn);
        ImGui::SameLine(0, S(8));
        if (Button("Standby", kQuiet, can)) a.Power(l.name, kCmdStandby);
        ImGui::SameLine(0, S(8));
        if (Button("Sleep", kQuiet, can)) a.Power(l.name, kCmdSleep);
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
    for (const auto &l : lines)
      if (l.pw && !l.pw->error.empty())
        Text(F("%s: %s", l.name.c_str(), l.pw->error.c_str()).c_str(), col::bad, g_fonts.body, kSmall);
    if (m.prefs.developer)
      for (const auto &l : lines)
        if (l.pw) {
          std::string raw = l.pw->raw < 0 ? "none" : F("0x%02x", l.pw->raw);
          std::string read = l.pw->read > 0 ? Ago(m.now - l.pw->read) : "never";
          Mono(F("%s  signal %d dBm, heard %s, power byte %s, read %s", l.name.c_str(), l.pw->rssi,
                 Ago(m.now - l.pw->seen).c_str(), raw.c_str(), read.c_str())
                   .c_str(),
               col::faint, kSmall);
        }
  }
  CardEnd();

  CardBegin(W);
  CardTitle("Automatic power");
  PowerSettings(m, v, a, true);
  CardEnd();
}

// ---------------------------------------------------------------- tracking view

const char *KindName(int k) {
  switch (k) {
    case kDevHmd: return "Headset";
    case kDevStation: return "Base station";
    case kDevController: return "Controller";
    case kDevTracker: return "Tracker";
    default: return "Device";
  }
}

// whether SteamVR says a place for it that makes sense. One it lost can be anywhere, even at infinity
bool Placed(const Device &d) {
  for (float p : d.p)
    if (!(fabsf(p) < 100)) return false;
  for (float r : d.R)
    if (!(fabsf(r) < 2)) return false;
  return true;
}

// the part of the room the pictures show
room::Box Shown(const Model &m) {
  room::Box b{{-1.5f, 0, -1.5f}, {1.5f, 2.2f, 1.5f}};
  if (m.have_play_area)
    for (auto &c : m.play_area) b.Add({c[0], c[1], c[2]});
  for (const Device &d : m.devices)
    if (Placed(d)) b.Add({d.p[0], d.p[1], d.p[2]});
  return b;
}

// Names next to what they're for, wherever they fit and are clearly its own; the list on the right has them all.
// at, taken: x0 y0 x1 y1 on screen
struct Tag { ImVec4 at; const char *text; ImU32 col; int prio; };

void Names(ImDrawList *dl, std::vector<Tag> &tags, std::vector<ImVec4> &taken, ImVec2 o, ImVec2 e) {
  std::stable_sort(tags.begin(), tags.end(), [](const Tag &x, const Tag &y) { return x.prio < y.prio; });
  ImGui::PushFont(g_fonts.body, kSmall);
  for (const Tag &t : tags) {
    ImVec2 ts = ImGui::CalcTextSize(t.text), c((t.at.x + t.at.z) * 0.5f, (t.at.y + t.at.w) * 0.5f);
    float g = S(3);
    ImVec2 spots[4] = {ImVec2(c.x - ts.x * 0.5f, t.at.w + g), ImVec2(c.x - ts.x * 0.5f, t.at.y - g - ts.y),
                       ImVec2(t.at.z + g, c.y - ts.y * 0.5f), ImVec2(t.at.x - g - ts.x, c.y - ts.y * 0.5f)};
    for (ImVec2 sp : spots) {
      ImVec4 r(sp.x - S(2), sp.y, sp.x + ts.x + S(2), sp.y + ts.y);
      if (r.x < o.x + S(4) || r.z > e.x - S(4) || r.y < o.y + S(4) || r.w > e.y - S(30)) continue;
      bool hit = false;
      for (const ImVec4 &k : taken) {
        const float away = memcmp(&k, &t.at, sizeof k) ? S(5) : 0;  // from what isn't its own
        if (r.x - away < k.z && k.x < r.z + away && r.y - away < k.w && k.y < r.w + away) { hit = true; break; }
      }
      if (hit) continue;
      dl->AddRectFilled(ImVec2(r.x, r.y), ImVec2(r.z, r.w), ImGui::GetColorU32(Alpha(col::card, 0.7f)), S(3));
      dl->AddText(ImVec2(IM_TRUNC(sp.x), IM_TRUNC(sp.y)), ImGui::GetColorU32(t.col), t.text);
      taken.push_back(r);
      break;
    }
  }
  ImGui::PopFont();
}

const char *NameOf(const Device &d) { return d.kind == kDevHmd ? "Headset" : d.serial.empty() ? KindName(d.kind) : d.serial.c_str(); }
ImU32 NameColor(const Device &d) { return !d.tracking ? col::faint : d.kind == kDevHmd ? col::text : col::dim; }
int NamePrio(const Device &d) { return d.kind == kDevHmd ? 0 : d.kind == kDevStation ? 1 : 2; }

bool SmallButton(const char *label) {
  ImVec2 ts = Measure(label, g_fonts.medium, kSmall), size(ts.x + S(20), S(26));
  bool pressed = ImGui::InvisibleButton(label, size), hov = ImGui::IsItemHovered();
  ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, ImGui::GetColorU32(Alpha(hov ? col::raised_hi : col::raised, 0.85f)), S(6));
  ImGui::PushFont(g_fonts.medium, kSmall);
  dl->AddText(ImVec2(IM_TRUNC(a.x + S(10)), IM_TRUNC(a.y + (size.y - ts.y) * 0.5f)), ImGui::GetColorU32(hov ? col::text : col::dim), label);
  ImGui::PopFont();
  if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  return pressed;
}

void TurnTo(View &v, float yaw, float up) {
  v.turn_to = room::Turn{yaw, up};
  v.turn_to.yaw += 360 * roundf((v.turn.yaw - yaw) / 360);  // the short way
}

// the room in 3D: a drag turns it, the wheel zooms to what's under the pointer, a double click goes back to the start
void Room3D(const Model &m, View &v, ImVec2 o, ImVec2 e) {
  ImGuiIO &io = ImGui::GetIO();
  o = ImVec2(IM_TRUNC(o.x), IM_TRUNC(o.y));
  const int w = std::max(16, (int)(e.x - o.x)), h = std::max(16, (int)(e.y - o.y));
  e = ImVec2(o.x + w, o.y + h);
  ImGui::SetCursorScreenPos(o);
  ImGui::SetNextItemAllowOverlap();
  ImGui::InvisibleButton("room", ImVec2((float)w, (float)h));
  const bool held = ImGui::IsItemActive(), hov = ImGui::IsItemHovered();
  const bool over = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(o, e);
  if (over || held) ImGui::SetKeyOwner(ImGuiKey_MouseWheelY, ImGui::GetItemID());  // the page doesn't scroll
  if (hov || held) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

  // The part of the room it shows is in steps of 25 cm and changes smoothly, so the picture stays calm while devices
  // move. It grows at once, and gets smaller when a device that flew off has been back for a while
  room::Box now = Shown(m);
  now.lo = {floorf(now.lo.x * 4) / 4, floorf(now.lo.y * 4) / 4, floorf(now.lo.z * 4) / 4};
  now.hi = {ceilf(now.hi.x * 4) / 4, ceilf(now.hi.y * 4) / 4, ceilf(now.hi.z * 4) / 4};
  const float dt = io.DeltaTime, soon = 1 - expf(-6 * dt);
  // a double click is two presses let go where they began, so two quick drags aren't one
  bool again = false;
  if (ImGui::IsItemDeactivated()) {
    const float most = S(v.vr ? 14.f : 4.f);
    const bool still = io.MouseDragMaxDistanceSqr[0] < most * most;
    again = still && v.tapped && io.MouseClickedLastCount[0] >= 2;
    v.tapped = still && !again;
  }
  if (again) TurnTo(v, room::Turn().yaw, room::Turn().up);
  const room::Vec less = (now.lo - v.shown_to.lo) + (v.shown_to.hi - now.hi);
  v.too_big = std::max({less.x, less.y, less.z}) > 1 ? v.too_big + dt : 0;
  if (v.shown_to.lo.x > v.shown_to.hi.x) v.shown = v.shown_to = now;
  else if (again || v.too_big > 3) v.shown_to = now;
  else v.shown_to.Add(now.lo), v.shown_to.Add(now.hi);
  v.shown.lo = v.shown.lo + (v.shown_to.lo - v.shown.lo) * soon;
  v.shown.hi = v.shown.hi + (v.shown_to.hi - v.shown.hi) * soon;
  if (room::Len(v.shown.lo - v.shown_to.lo) + room::Len(v.shown.hi - v.shown_to.hi) < 0.004f) v.shown = v.shown_to;

  if (held && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
    const float deg = 0.4f / S(1);
    v.turn.yaw -= io.MouseDelta.x * deg;
    v.turn.up += io.MouseDelta.y * deg;
    room::Limit(v.turn);
    v.turn_to.yaw = v.turn.yaw, v.turn_to.up = v.turn.up;
  }
  const float f = room::Focal((float)w, (float)h);
  const room::Fit want = room::FitBox(v.shown, v.turn_to, f, S(34), S(50), w - S(34), h - S(48));
  if (v.fit_w != w || v.fit_h != h) v.fit = want, v.fit_w = (float)w, v.fit_h = (float)h;
  v.fit = {v.fit.away + (want.away - v.fit.away) * soon, v.fit.x + (want.x - v.fit.x) * soon, v.fit.y + (want.y - v.fit.y) * soon};
  if (fabsf(want.away - v.fit.away) < 0.002f && fabsf(want.x - v.fit.x) + fabsf(want.y - v.fit.y) < 0.2f) v.fit = want;
  if (over && io.MouseWheel != 0) {
    const room::Eye eye = room::Look(v.shown, v.turn, v.fit, f);
    const ImVec2 at(io.MousePos.x - o.x, io.MousePos.y - o.y);
    const float away = eye.See(v.shown.Mid() + v.turn.off).z;
    room::Vec q = eye.at + (eye.fwd + eye.right * ((at.x - eye.cx) / eye.f) + eye.up * ((eye.cy - at.y) / eye.f)) * away;
    float best = S(46);
    for (const Device &d : m.devices) {
      const room::Vec p{d.p[0], d.p[1], d.p[2]}, s = eye.See(p);
      if (!Placed(d) || s.z < room::kNear) continue;
      const float far_off = hypotf(eye.Put(s).x - at.x, eye.Put(s).y - at.y);
      if (far_off < best) best = far_off, q = p;
    }
    const float wheel = v.vr ? std::clamp(io.MouseWheel, -8 * dt, 8 * dt) : io.MouseWheel;  // a thumbstick never stops
    v.turn_to = room::Zoom(v.shown, v.turn_to, powf(1.2f, wheel), q);
  }
  room::Ease(v.turn, v.turn_to, dt);

  const room::Eye eye = room::Look(v.shown, v.turn, v.fit, f);
  room::Scene s;
  s.box = v.shown;
  const float big = std::clamp(std::min(w, h) / S(520), 0.65f, 1.3f);
  s.have_area = m.have_play_area;
  for (int i = 0; i < 4 && m.have_play_area; i++) s.area[i] = {m.play_area[i][0], m.play_area[i][1], m.play_area[i][2]};
  for (const Device &d : m.devices) {
    room::Thing t;
    if (!Placed(d)) { s.things.push_back(t); continue; }
    t.mesh = ShapeOf(m, d);
    t.at = {d.p[0], d.p[1], d.p[2]};
    for (int i = 0; i < 9; i++) t.R[i] = d.R[i];
    t.least = big * S(d.kind == kDevHmd ? 54.f : d.kind == kDevController ? 42.f : d.kind == kDevStation ? 31.f : 29.f);
    t.on = d.tracking;
    t.light = d.kind == kDevStation;
    s.things.push_back(t);
  }
  const swr::Image &img = v.picture.Draw(s, eye, w, h, S(1), S(10));
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddImage((ImTextureID)(intptr_t)&img, o, e);
  dl->AddRect(o, e, ImGui::GetColorU32(Alpha(col::line, 0.55f)), S(10), 0, S(1));

  std::vector<ImVec4> taken;
  ImGui::SetCursorScreenPos(ImVec2(o.x + S(12), o.y + S(12)));
  if (SmallButton("From above")) TurnTo(v, 0, 90);
  taken.push_back(ImVec4(o.x, o.y, ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y));
  ImGui::SameLine(0, S(6));
  if (SmallButton("From the front")) TurnTo(v, 0, 0);
  taken.push_back(ImVec4(o.x, o.y, ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y));

  dl->PushClipRect(ImVec2(o.x + S(1), o.y + S(1)), ImVec2(e.x - S(1), e.y - S(1)), true);
  std::vector<Tag> tags;
  std::vector<int> order;
  for (int i = 0; i < (int)s.things.size(); i++)
    if (s.things[i].x1 > s.things[i].x0 && s.things[i].y1 > s.things[i].y0) order.push_back(i);
  std::sort(order.begin(), order.end(), [&](int a, int b) { return s.things[a].away < s.things[b].away; });
  for (int i : order) {
    const room::Thing &t = s.things[i];
    const Device &d = m.devices[i];
    const ImVec4 at(o.x + t.x0, o.y + t.y0, o.x + t.x1, o.y + t.y1);
    taken.push_back(at);
    tags.push_back({at, NameOf(d), NameColor(d), NamePrio(d)});
  }
  Names(dl, tags, taken, o, e);
  ImGui::PushFont(g_fonts.body, kSmall);
  const char *hint = "Drag to turn, scroll to zoom", *grid = "Squares of 1 m";
  const ImVec2 hs = ImGui::CalcTextSize(hint), gs = ImGui::CalcTextSize(grid);
  const float y = e.y - S(18) - hs.y * 0.5f;
  dl->AddText(ImVec2(e.x - S(16) - hs.x, y), ImGui::GetColorU32(col::faint), hint);
  if (hs.x + gs.x + S(48) < w) dl->AddText(ImVec2(o.x + S(16), y), ImGui::GetColorU32(col::faint), grid);
  ImGui::PopFont();
  dl->PopClipRect();
}

// the room from above or from the front, from o to e on screen, with mid in its middle and scale pixels per metre
void RoomPicture(const Model &m, bool top, ImVec2 o, ImVec2 e, ImVec2 mid, float scale) {
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(o, e, ImGui::GetColorU32(col::card), S(10));
  dl->AddRect(o, e, ImGui::GetColorU32(Alpha(col::line, 0.55f)), S(10), 0, S(1));
  dl->PushClipRect(ImVec2(o.x + S(1), o.y + S(1)), ImVec2(e.x - S(1), e.y - S(1)), true);

  auto P = [&](const float *p) { return top ? ImVec2(p[0], p[2]) : ImVec2(p[0], -p[1]); };
  ImVec2 cen((o.x + e.x) * 0.5f, (o.y + e.y) * 0.5f);
  auto Scr = [&](ImVec2 w) { return ImVec2(cen.x + (w.x - mid.x) * scale, cen.y + (w.y - mid.y) * scale); };
  auto World = [&](ImVec2 s) { return ImVec2(mid.x + (s.x - cen.x) / scale, mid.y + (s.y - cen.y) / scale); };

  // a metre grid, the origin brighter
  ImVec2 wl = World(o), wh = World(e);
  for (int gx = (int)floorf(wl.x); gx <= (int)ceilf(wh.x); gx++) {
    float x = Scr(ImVec2((float)gx, 0)).x;
    dl->AddLine(ImVec2(x, o.y), ImVec2(x, e.y), ImGui::GetColorU32(gx == 0 ? Alpha(col::faint, 0.5f) : Alpha(col::line, 0.7f)), S(1));
  }
  for (int gy = (int)floorf(wl.y); gy <= (int)ceilf(wh.y); gy++) {
    float y = Scr(ImVec2(0, (float)gy)).y;
    dl->AddLine(ImVec2(o.x, y), ImVec2(e.x, y), ImGui::GetColorU32(gy == 0 ? Alpha(col::faint, 0.5f) : Alpha(col::line, 0.7f)), S(1));
  }
  // the play area: its outline from above, the floor from the front
  if (m.have_play_area) {
    if (top) {
      ImVec2 pts[4];
      for (int i = 0; i < 4; i++) pts[i] = Scr(P(m.play_area[i]));
      dl->AddConvexPolyFilled(pts, 4, ImGui::GetColorU32(Alpha(col::accent, 0.06f)));
      dl->AddPolyline(pts, 4, ImGui::GetColorU32(Alpha(col::accent, 0.45f)), ImDrawFlags_Closed, S(1.5f));
    } else {
      float x0 = 1e9f, x1 = -1e9f;
      for (auto &c : m.play_area) { x0 = std::min(x0, c[0]); x1 = std::max(x1, c[0]); }
      dl->AddLine(Scr(ImVec2(x0, 0)), Scr(ImVec2(x1, 0)), ImGui::GetColorU32(Alpha(col::accent, 0.6f)), S(2));
    }
  }
  // base stations' fields of view first, under everything
  for (const Device &d : m.devices) {
    if (d.kind != kDevStation || !top || !Placed(d)) continue;
    float fx = -d.R[2], fz = -d.R[8];  // the station's -Z: where it looks
    float len = sqrtf(fx * fx + fz * fz);
    if (len < 0.2f) continue;
    float ang = atan2f(fz, fx), half = 75.f * 3.14159265f / 180.f, reach = 3.5f;
    ImVec2 c = Scr(P(d.p)), e[2];
    ImU32 tone = d.tracking ? col::accent : col::faint;
    dl->PathLineTo(c);
    for (int i = 0; i <= 24; i++) {
      float t = ang - half + 2 * half * i / 24.f;
      dl->PathLineTo(Scr(ImVec2(d.p[0] + cosf(t) * reach, d.p[2] + sinf(t) * reach)));
      if (i == 0) e[0] = dl->_Path.back();
      if (i == 24) e[1] = dl->_Path.back();
    }
    dl->PathFillConcave(ImGui::GetColorU32(Alpha(tone, 0.045f)));
    for (ImVec2 q : e) dl->AddLine(c, q, ImGui::GetColorU32(Alpha(tone, 0.16f)), S(1));
  }

  // the markers, then their names
  std::vector<Tag> tags;
  std::vector<ImVec4> taken;
  auto mark = [&](ImVec2 c, float r) { taken.push_back(ImVec4(c.x - r, c.y - r, c.x + r, c.y + r)); };
  auto tag = [&](const Device &d, ImVec2 c, float r) {
    mark(c, r);
    tags.push_back({taken.back(), NameOf(d), NameColor(d), NamePrio(d)});
  };
  auto facing = [&](const Device &d, ImVec2 c) {
    float f3[3] = {d.p[0] - d.R[2] * 0.3f, d.p[1] - d.R[5] * 0.3f, d.p[2] - d.R[8] * 0.3f};
    ImVec2 fdir = Scr(P(f3)), dir(fdir.x - c.x, fdir.y - c.y);
    float n = sqrtf(dir.x * dir.x + dir.y * dir.y);
    return n > 0.5f ? ImVec2(dir.x / n, dir.y / n) : ImVec2(0, 0);
  };
  for (const Device &d : m.devices) {
    if (!Placed(d)) continue;
    if (d.kind == kDevStation) {
      ImVec2 c = Scr(P(d.p)), dir = facing(d, c);
      ImU32 tone = d.tracking ? col::text : col::faint;
      float hs = std::max(S(7), 0.08f * scale);
      ImVec2 ax(dir.y, -dir.x);  // across its face
      if (dir.x == 0 && dir.y == 0) { dir = ImVec2(0, 1); ax = ImVec2(1, 0); }
      ImVec2 q[4] = {ImVec2(c.x + (ax.x + dir.x) * hs, c.y + (ax.y + dir.y) * hs), ImVec2(c.x + (-ax.x + dir.x) * hs, c.y + (-ax.y + dir.y) * hs),
                     ImVec2(c.x + (-ax.x - dir.x) * hs, c.y + (-ax.y - dir.y) * hs), ImVec2(c.x + (ax.x - dir.x) * hs, c.y + (ax.y - dir.y) * hs)};
      dl->AddConvexPolyFilled(q, 4, ImGui::GetColorU32(d.tracking ? col::raised_hi : col::raised));
      dl->AddPolyline(q, 4, ImGui::GetColorU32(tone), ImDrawFlags_Closed, S(1.5f));
      dl->AddLine(q[0], q[1], ImGui::GetColorU32(d.tracking ? col::accent : col::faint), S(3));  // its lens side
      tag(d, c, hs * 1.42f);
    } else if (d.kind != kDevHmd) {
      ImVec2 c = Scr(P(d.p));
      float rr = S(5.5f);
      dl->AddCircleFilled(c, rr, ImGui::GetColorU32(d.tracking ? col::good : col::faint), 20);
      tag(d, c, rr);
    }
  }
  for (const Device &d : m.devices) {  // the headset on top
    if (d.kind != kDevHmd || !Placed(d)) continue;
    ImVec2 c = Scr(P(d.p)), dir = facing(d, c);
    ImU32 tone = d.tracking ? col::accent : col::faint;
    float rr = S(9);
    dl->AddCircleFilled(c, rr + S(2), ImGui::GetColorU32(col::card), 28);
    dl->AddCircleFilled(c, rr, ImGui::GetColorU32(tone), 28);
    if (dir.x != 0 || dir.y != 0) {
      ImVec2 tip(c.x + dir.x * (rr + S(14)), c.y + dir.y * (rr + S(14)));
      dl->AddLine(ImVec2(c.x + dir.x * rr, c.y + dir.y * rr), tip, ImGui::GetColorU32(tone), S(2.5f));
      mark(ImVec2((c.x + tip.x) * 0.5f, (c.y + tip.y) * 0.5f), S(8));
    }
    tag(d, c, rr + S(2));
  }
  const char *title = top ? "From above" : "From the front";
  const ImVec2 ts = Measure(title, g_fonts.body, kSmall), tp(o.x + S(16), o.y + S(12));
  DrawSmall(dl, tp, col::dim, title);
  taken.push_back(ImVec4(tp.x, tp.y, tp.x + ts.x, tp.y + ts.y));
  Names(dl, tags, taken, o, e);
  // scale and orientation
  {
    ImVec2 b(o.x + S(16), e.y - S(18));
    dl->AddLine(b, ImVec2(b.x + scale, b.y), ImGui::GetColorU32(col::dim), S(2));
    dl->AddLine(ImVec2(b.x, b.y - S(4)), ImVec2(b.x, b.y + S(4)), ImGui::GetColorU32(col::dim), S(2));
    dl->AddLine(ImVec2(b.x + scale, b.y - S(4)), ImVec2(b.x + scale, b.y + S(4)), ImGui::GetColorU32(col::dim), S(2));
    ImGui::PushFont(g_fonts.body, kSmall);
    dl->AddText(ImVec2(b.x + scale + S(8), b.y - ImGui::GetFontSize() * 0.5f), ImGui::GetColorU32(col::dim), "1 m");
    const char *hint = top ? "Forward is up" : "Floor at the line";
    ImVec2 hs = ImGui::CalcTextSize(hint);
    dl->AddText(ImVec2(e.x - S(16) - hs.x, b.y - hs.y * 0.5f), ImGui::GetColorU32(col::faint), hint);
    ImGui::PopFont();
  }
  dl->PopClipRect();
}

void PageTracking(Model &m, View &v, Actions &) {
  static const char *views[] = {"3D", "Above and front"};
  float sw = 0;
  for (const char *s : views) sw += Measure(s, g_fonts.medium, kBody).x + S(24);
  Row r = TitleBegin("Tracking view", sw + S(6));
  Segmented("view", &v.track_view, views, 2);
  TitleEnd(r);
  if (!m.vr) {
    Notice("The tracking view shows SteamVR's devices once SteamVR has a headset.", col::accent);
    Gap(8);
  }

  float W = ImGui::GetContentRegionAvail().x, gap = S(16), lw = S(290);
  float H = std::max(S(320), ImGui::GetContentRegionAvail().y - S(4));
  ImVec2 o = ImGui::GetCursorScreenPos();
  const bool under = W < S(540);  // no room for the list on the right
  if (under) lw = W;
  float cw = under ? W : W - lw - gap;
  const ImVec2 e(o.x + cw, o.y + H);
  if (v.track_view == 0) {
    Room3D(m, v, o, e);
  } else {
    const room::Box b = Shown(m);
    const float pad = S(44), wide = b.hi.x - b.lo.x, deep = b.hi.z - b.lo.z, under_floor = std::max(0.2f, -b.lo.y), high = b.hi.y + under_floor;
    ImVec2 e0 = e, o1 = o;
    if (cw > H * 1.25f) {
      e0.x = IM_TRUNC(o.x + (cw - gap) * 0.5f);
      o1.x = e0.x + gap;
    } else {
      e0.y = IM_TRUNC(o.y + pad * 2 + (H - gap - pad * 4) * deep / (deep + high));
      o1.y = e0.y + gap;
    }
    const float scale = std::min({(e0.x - o.x - pad * 2) / wide, (e0.y - o.y - pad * 2) / deep, (e.x - o1.x - pad * 2) / wide, (e.y - o1.y - pad * 2) / high});
    const room::Vec mid = b.Mid();
    RoomPicture(m, true, o, e0, ImVec2(mid.x, mid.z), scale);
    RoomPicture(m, false, o1, e, ImVec2(mid.x, (under_floor - b.hi.y) * 0.5f), scale);
  }

  // the devices, listed
  ImGui::SetCursorScreenPos(under ? ImVec2(o.x, o.y + H + gap) : ImVec2(o.x + cw + gap, o.y));
  ImGui::BeginGroup();
  CardsBegin();
  CardBegin(lw);
  CardTitle("Devices", F("%d", (int)m.devices.size()).c_str());
  if (m.devices.empty()) Wrapped("None yet.", col::faint, kBody);
  int order[] = {kDevHmd, kDevStation, kDevController, kDevTracker, kDevOther};
  bool first = true;
  for (int k : order)
    for (const Device &d : m.devices) {
      if (d.kind != k) continue;
      if (!first) Gap(4);
      first = false;
      std::string name = d.kind == kDevHmd ? (d.model.empty() ? "Headset" : d.model) : d.serial;
      Text(name.c_str(), d.tracking ? col::text : col::dim, g_fonts.medium, kBody);
      std::string sub = std::string(KindName(d.kind)) + ", " +
                        (d.tracking && Placed(d) ? F("%.2f, %.2f, %.2f m", d.p[0], d.p[1], d.p[2]) : std::string("not tracking"));
      Text(sub.c_str(), d.tracking ? col::dim : col::faint, g_fonts.body, kSmall);
    }
  CardEnd();
  CardsEnd();
  ImGui::EndGroup();
  ImGui::SetCursorScreenPos(o);
  ImGui::Dummy(ImVec2(W, H));
}

// ---------------------------------------------------------------- devices

struct Col {
  const char *name;
  float w;  // at 100%, 0: the rest
};

// a table like the base stations': one row height, cells centred. at(c) moves to a cell
struct Grid {
  float rh, y0 = 0;
  bool open;
  Grid(const char *id, const std::vector<Col> &cols, float row_h) : rh(S(row_h)) {
    ImGuiTableFlags tf = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoPadOuterX;
    open = ImGui::BeginTable(id, (int)cols.size(), tf, ImVec2(InnerWidth(), 0));
    if (!open) return;
    for (const Col &c : cols)
      ImGui::TableSetupColumn(c.name, c.w > 0 ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch, S(c.w));
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    for (int c = 0; c < (int)cols.size(); c++) {
      ImGui::TableSetColumnIndex(c);
      Text(cols[c].name, col::faint, g_fonts.medium, kSmall);
    }
  }
  ~Grid() { if (open) ImGui::EndTable(); }
  void Row() {
    ImGui::TableNextRow(0, rh);
    ImGui::TableSetColumnIndex(0);
    y0 = ImGui::GetCursorPosY();
  }
  // lines: how many lines of text the cell has
  void At(int c, int lines = 1) {
    ImGui::TableSetColumnIndex(c);
    ImGui::SetCursorPosY(y0 + (rh - S(20) * lines) * 0.5f - S(6));
  }
  // the cell's second line, right under the first
  static void Under(const char *s, ImU32 c) {
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(7));
    Text(s, c, g_fonts.body, kSmall);
  }
};

void After(ImVec2 p, const char *first, const char *s, ImU32 c) {  // a note after a name drawn at p
  ImVec2 ns = Measure(first, g_fonts.medium, kBody);
  ImGui::PushFont(g_fonts.body, kSmall);
  ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + ns.x + S(10), p.y + S(2)), ImGui::GetColorU32(c), s);
  ImGui::PopFont();
}

std::string DriverName(const Model &m) {
  if (!Openhouse(m)) return "SteamVR";
  std::string v = m.oh.version;
  for (const Device &d : m.devices)
    if (v.empty() && d.driver.rfind("openhouse ", 0) == 0) v = d.driver.substr(10);
  return v.empty() ? "OpenHouse" : "OpenHouse " + v;
}

const Device *DeviceOf(const Model &m, const char *serial) {
  for (const Device &d : m.devices)
    if (Same(d.serial.c_str(), serial)) return &d;
  return nullptr;
}

const QlhsStation *SyncStation(const Model &m, const char *serial) {
  for (int i = 0; i < m.st.nst && i < 8; i++)
    if (Same(m.st.st[i].serial, serial)) return &m.st.st[i];
  return nullptr;
}

int UsedStations(const Model &m) {
  int n = 0;
  for (int i = 0; i < m.room.nst; i++) n += m.room.st[i].used != 0;
  return n;
}

// the room openhouse builds, in a word and what it means for the alignment
const char *RoomState(const Model &m, ImU32 *c) {
  if (m.room.settled) { *c = col::good; return "Settled"; }
  *c = col::warn;
  return UsedStations(m) < 2 ? "Placing base stations" : !m.room.levelled ? "Finding its level" : "Settling";
}

void DriverCard(const Model &m) {
  const bool oh = Openhouse(m);
  CardTitle("Lighthouse driver", oh ? "Replaces SteamVR's" : "Built in");
  Text(DriverName(m).c_str(), col::text, g_fonts.semibold, 21.f);
  Gap(4);
  KeyValue("Base station places from", !m.have_room ? "Not known" : m.room.source == LHS_ROOM_OPENHOUSE ? "OpenHouse's room" : "SteamVR");
  if (m.have_room && m.room.source == LHS_ROOM_OPENHOUSE) {
    ImU32 c;
    const char *s = RoomState(m, &c);
    KeyValue("Room", s, c);
    KeyValue("Base stations moved", m.room.moves == 1 ? "Once this session" : m.room.moves ? F("%lld times this session", (long long)m.room.moves) : "Not this session");
    if (m.oh.mixed >= 0) KeyValue("1.0 and 2.0 together", m.oh.mixed ? "On, experimental" : "Off");
  } else {
    KeyValue("Room", m.have_room && m.room.nst ? "Set by SteamVR" : "None yet");
  }
  KeyValue("LighthouseSync", m.stale ? "Not running" : StateName(m.st.state), !m.stale && m.st.state == QLHS_LOCKED ? col::good : col::text);
}

struct DongleRow {
  std::string serial, kind, status, note, version;
  ImU32 color = 0;
  int paired = 0, linked = 0, slots = 0, weak = 0;
  float rate = 0, loss = -1;  // loss: % over its connected devices, -1 not known
  bool old = false, repeater = false;
  std::vector<std::string> who;  // the devices on it
};

std::vector<DongleRow> Dongles(const Model &m) {
  std::vector<DongleRow> all;
  auto of = [&](const std::string &s) -> DongleRow & {
    for (DongleRow &d : all)
      if (Same(d.serial.c_str(), s.c_str())) return d;
    all.emplace_back();
    all.back().serial = s;
    return all.back();
  };
  if (m.oh.connected) {
    static const char *boards[] = {"Pro Micro", "Holyiot", "PCA10059", "Kuroshin"};
    for (const auto &l : m.oh.links) {
      DongleRow &d = of(l.dongle);
      const bool doorman = l.slot >= 0;
      d.kind = doorman ? "Doorman" : "Watchman";
      d.slots += doorman;
      d.paired += l.paired;
      if (l.linked) {
        if (l.loss >= 0) d.loss = (std::max(d.loss, 0.f) * d.linked + l.loss) / (d.linked + 1);
        d.linked++;
        d.weak += l.loss > 5;
      }
      d.rate += l.rate;
      d.old |= l.firmware_old;
      if (l.firmware) d.version = F("0x%04X", l.firmware);
      if (!l.device.empty()) d.who.push_back(l.device);
    }
    for (const auto &e : m.oh.dongles) {
      DongleRow &d = of(e.serial);
      d.kind = std::string(e.board >= 0 && e.board < 4 ? boards[e.board] : "Doorman") + (e.repeater ? ", repeater" : ", Doorman");
      d.repeater = e.repeater;
      if (e.firmware) d.version = F("0x%04X", e.firmware);
      if (!e.repeater) continue;
      const bool lost = !e.following || e.state == 0;
      d.status = lost ? "Looking for a dongle" : e.state == 3 ? "Weak signal" : e.state == 2 ? "Repeating" : "Standing by";
      d.color = lost || e.state == 3 ? col::warn : col::good;
      if (!lost && !e.main.empty()) d.note = "For " + e.main;
    }
  } else {
    for (const Device &v : m.devices)
      if (v.lighthouse && !v.dongle.empty()) {
        DongleRow &d = of(v.dongle.substr(0, v.dongle.find('/')));
        d.paired++;
        d.linked++;
        d.who.push_back(v.serial);
      }
  }
  for (const UsbDongle &u : m.usb) {
    DongleRow &d = of(u.serial);
    if (d.kind.empty()) d.kind = u.doorman ? "Doorman" : "Watchman";
    if (u.doorman && m.vr && !Openhouse(m)) d.status = "Needs OpenHouse", d.color = col::warn;
  }
  for (DongleRow &d : all) {
    if (!d.status.empty()) continue;
    if (d.weak) d.status = F("%d weak link%s", d.weak, d.weak == 1 ? "" : "s"), d.color = d.loss > 20 ? col::bad : col::warn;
    else if (d.linked) d.status = "Working", d.color = col::good;
    else d.status = d.paired && d.slots ? "Its devices are off" : d.slots ? "Nothing paired" : "Nothing connected", d.color = col::dim;
  }
  return all;
}

void UsingCard(const Model &m) {
  CardTitle("In use now");
  int moving = 0, tracked = 0, other = 0, low = 0;
  const Device *worst = nullptr;
  for (const Device &d : m.devices) {
    if (d.kind == kDevHmd || d.kind == kDevStation) continue;
    if (!d.lighthouse) { other++; continue; }
    moving++;
    tracked += d.tracking;
    if (d.battery >= 0 && !d.charging && (!worst || d.battery < worst->battery)) worst = &d;
    low += d.battery >= 0 && d.battery < 0.15f && !d.charging;
  }
  const auto dongles = Dongles(m);
  int idle = 0;
  for (const DongleRow &d : dongles) idle += !d.linked && !d.repeater;
  const int used = UsedStations(m), all = m.room.nst;
  std::string big = moving ? F("%d of %d tracking", tracked, moving) : "No devices on";
  Text(big.c_str(), !moving ? col::faint : tracked == moving ? col::good : col::warn, g_fonts.semibold, 21.f);
  Gap(4);
  KeyValue("Base stations", m.have_room ? F("%d of %d used", used, all) : F("%d", m.st.nst), m.have_room && used < 2 ? col::warn : col::text);
  KeyValue("Dongles", dongles.empty() ? "None" : idle ? F("%d, %d not in use", (int)dongles.size(), idle) : F("%d", (int)dongles.size()));
  KeyValue("Lowest battery", worst ? F("%.0f%%, %s", worst->battery * 100, worst->serial.c_str()) : "Not known", low ? col::warn : col::text);
  KeyValue("Tracked by the headset", other ? F("%d other devices", other) : "None");
}

const OpenhouseLinkInfo *LinkOf(const Model &m, const std::string &serial) {
  const OpenhouseLinkInfo *r = nullptr;
  for (const auto &l : m.oh.links)
    if (Same(l.device.c_str(), serial.c_str()) && (!r || (l.linked && !r->linked))) r = &l;
  return r;
}

// the last five minutes: tracked, lost, or not connected
void TrackStrip(const TrackStats &t, float w) {
  ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = S(12);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(col::raised), S(3));
  const int n = (int)t.secs.size();
  auto x = [&](int i) { return p.x + w * (kTrackKept - n + i) / kTrackKept; };
  for (int pass = 1; pass <= 2; pass++)  // losses on top, wide enough to see
    for (int i = 0; i < n;) {
      int e = i + 1;
      while (e < n && t.secs[e] == t.secs[i]) e++;
      if (t.secs[i] == pass)
        dl->AddRectFilled(ImVec2(x(i), p.y), ImVec2(pass == 2 ? std::min(std::max(x(e), x(i) + S(2)), p.x + w) : x(e), p.y + h),
                          ImGui::GetColorU32(pass == 2 ? col::bad : Alpha(col::good, 0.75f)), S(pass == 2 ? 0.f : 3.f));
      i = e;
    }
  ImGui::Dummy(ImVec2(w, h));
}

// a base station's kind: SteamVR and OpenHouse both name HTC's 1.0 ones "HTC V2-XD/XE"
const char *Generation(const Device &d) { return d.model.empty() ? "" : d.model.rfind("HTC", 0) == 0 ? "1.0" : "2.0"; }

void RoomStationsCard(const Model &m, float W) {
  const bool oh = m.room.source == LHS_ROOM_OPENHOUSE;
  CardBegin(W);
  CardTitle("Base stations", m.room.nst ? F("%d of %d used for the alignment", UsedStations(m), m.room.nst).c_str() : nullptr);
  if (!m.room.nst) {
    Wrapped(oh ? "OpenHouse hasn't seen one yet. Turn on a tracker or controller where the base stations can see it."
               : "None in SteamVR yet. They show up while a tracker or controller is on.",
            col::dim, kBody);
    CardEnd();
    return;
  }
  const bool narrow = oh && InnerWidth() < S(880);  // the SteamVR page: one column more than it has room for
  std::vector<Col> cols = {{"Base station", 0}, {"Type", 34}, {"Channel", 60}, {narrow ? "Seen" : "Seen by the cameras", narrow ? 72.f : 150.f}};
  if (!narrow) cols.push_back({"Sightings", 86});
  cols.push_back({"Distance", narrow ? 62.f : 80.f});
  if (oh) cols.push_back({"Placed within", narrow ? 90.f : 110.f});
  cols.push_back({"Used", narrow ? 126.f : 150.f});
  {
    Grid g("room", cols, 44);
    for (int i = 0; g.open && i < m.room.nst; i++) {
      const LhsRoomStation &r = m.room.st[i];
      const QlhsStation *q = SyncStation(m, r.serial);
      const Device *d = DeviceOf(m, r.serial);
      int c = 0;
      g.Row();
      g.At(c++);
      ImVec2 p = ImGui::GetCursorScreenPos();
      Text(r.serial, r.used ? col::text : col::dim, g_fonts.medium, kBody);
      if (q && q->anchor) After(p, r.serial, "Anchor", col::accent);
      g.At(c++);
      const char *gen = d ? Generation(*d) : "";
      Text(*gen ? gen : "?", *gen ? col::text : col::faint);
      g.At(c++);
      Text(d && !d->channel.empty() ? d->channel.c_str() : "Unknown", d && !d->channel.empty() ? col::text : col::faint);
      g.At(c++);
      if (q) Text(Ago(q->last_seen).c_str(), q->last_seen >= 0 && q->last_seen < 15 ? col::text : col::dim);
      else Text("Not yet", col::faint);
      if (!narrow) {
        g.At(c++);
        if (q) Text(F("%d", q->support).c_str());
      }
      g.At(c++);
      if (q && q->dist > 0) Text(F("%.1f m", q->dist).c_str());
      if (oh) {
        g.At(c++);
        if (r.sigma >= 0) Text(r.sigma < 0.01 ? F("%.1f mm", r.sigma * 1000).c_str() : F("%.1f cm", r.sigma * 100).c_str(), r.used ? col::text : col::warn);
        else Text("Not placed", col::faint);
      }
      g.At(c++);
      if (r.used) Text(m.room.settled ? "Yes" : "When it settles", m.room.settled ? col::good : col::warn);
      else Text(!r.visible ? "No, not seen yet" : "No, still placing it", col::dim);
    }
  }
  CardEnd();
}

void MovingCard(const Model &m, float W) {
  CardBegin(W);
  std::vector<const Device *> list;
  for (int k : {kDevController, kDevTracker, kDevOther})
    for (const Device &d : m.devices)
      if (d.kind == k && d.lighthouse) list.push_back(&d);
  CardTitle("Trackers and controllers", list.empty() ? nullptr : "Bars show the last 5 minutes");
  if (list.empty()) {
    Wrapped(m.vr ? "None on. Lighthouse trackers and controllers show up here when you turn them on."
                 : "They show up here once SteamVR has a headset.",
            col::dim, kBody);
    CardEnd();
    return;
  }
  const bool oh = m.oh.connected;
  const bool narrow = oh && InnerWidth() < S(880);
  const float bar = narrow ? 126.f : 170.f;
  std::vector<Col> cols = {{"Device", 0}, {"Tracking", narrow ? 88.f : 110.f}};
  if (oh) cols.push_back({"Base stations", narrow ? 92.f : 110.f});
  cols.push_back({"Battery", narrow ? 60.f : 92.f});
  cols.push_back({oh ? "Signal and dongle" : "Dongle", narrow ? 128.f : 150.f});
  cols.push_back({"Tracked", bar});
  {
    Grid g("moving", cols, 58);
    for (size_t i = 0; g.open && i < list.size(); i++) {
      const Device &d = *list[i];
      const OpenhouseDevice *o = nullptr;
      for (const auto &e : m.oh.devices)
        if (Same(e.serial.c_str(), d.serial.c_str())) o = &e;
      int c = 0;
      g.Row();
      g.At(c++, 2);
      Text(d.role.empty() ? KindName(d.kind) : d.role.c_str(), col::text, g_fonts.medium, kBody);
      Grid::Under(d.serial.c_str(), col::faint);
      g.At(c++);
      if (d.tracking) Text(o && o->state == "coasting" ? "Coasting" : "Tracking", o && o->state == "coasting" ? col::warn : col::good);
      else Text(o && o->state == "acquiring" ? "Finding itself" : "Lost", o && o->state == "acquiring" ? col::warn : col::bad);
      if (oh) {
        g.At(c++, 2);
        if (o) {
          Text(F("Sees %d", o->bases_seen).c_str(), !o->bases_seen ? col::bad : o->bases_seen == 1 ? col::warn : col::text);
          Grid::Under(F("%d sensors lit", o->sensors).c_str(), col::faint);
        }
      }
      g.At(c++, d.charging ? 2 : 1);
      if (d.battery >= 0) {
        Text(F("%.0f%%", d.battery * 100).c_str(), d.battery < 0.15f && !d.charging ? col::warn : col::text);
        if (d.charging) Grid::Under("Charging", col::faint);
      } else {
        Text("Unknown", col::faint);
      }
      if (oh) {
        const OpenhouseLinkInfo *l = LinkOf(m, d.serial);
        const int weak = !l ? 0 : l->rssi[0] && l->rssi[1] ? std::min(l->rssi[0], l->rssi[1]) : l->rssi[0] + l->rssi[1];
        g.At(c++, l ? 2 : 1);
        if (!l) {
          Text(d.dongle.empty() ? "Unknown" : d.dongle.c_str(), d.dongle.empty() ? col::faint : col::dim);
        } else {
          if (l->slot < 0) {
            Text("Watchman", col::dim);  // OpenHouse can't measure Valve's own
          } else if (l->radio_incompatible) {
            Text("Needs an update", col::bad);
          } else {
            std::string s = weak ? F("%d dBm", weak) : "";
            if (l->loss >= 0) s += F(s.empty() ? "%.1f%% lost" : ", %.1f%% lost", l->loss);
            Text(s.empty() ? "Unknown" : s.c_str(), s.empty() ? col::faint : weak < -80 || l->loss > 20 ? col::bad : weak < -70 || l->loss > 5 ? col::warn : col::text);
          }
          Grid::Under(l->dongle.c_str(), col::faint);
        }
      } else {
        g.At(c++);
        Text(d.dongle.empty() ? "Unknown" : d.dongle.c_str(), d.dongle.empty() ? col::faint : col::dim);
      }
      g.At(c++, 2);
      auto t = m.tracks.find(d.serial);
      if (t != m.tracks.end() && t->second.total > 1) {
        const TrackStats &s = t->second;
        const double pc = 100 * s.tracked / s.total;
        const std::string lost = !s.drops ? "never lost" : s.drops == 1 ? "lost once" : F("lost %d times", s.drops);
        Text(F("%s%%, %s", pc >= 99.95 ? "100" : F("%.1f", std::min(pc, 99.9)).c_str(), lost.c_str()).c_str(),
             pc < 95 ? col::warn : col::dim, g_fonts.body, kSmall);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - S(3));
        TrackStrip(s, S(bar));
      }
    }
  }
  CardEnd();
}

std::string NameOf(const Model &m, const std::string &serial) {
  const Device *d = DeviceOf(m, serial.c_str());
  return !d ? serial : d->role.empty() ? KindName(d->kind) : d->role;
}

void DonglesCard(const Model &m, float W) {
  const auto all = Dongles(m);
  if (all.empty() && !m.have_usb) return;
  CardBegin(W);
  CardTitle("Dongles", all.empty() ? nullptr : F("%d plugged in", (int)all.size()).c_str());
  if (all.empty()) {
    Wrapped("None plugged in.", col::dim, kBody);
    CardEnd();
    return;
  }
  const bool oh = m.oh.connected, narrow = InnerWidth() < S(880);
  std::vector<Col> cols = {{"Dongle", 0}, {"Status", narrow ? 140.f : 170.f}};
  if (oh) for (const Col &c : {Col{"Devices", 96}, Col{"Radio loss", 76}, Col{"Reports", 70}, Col{"Firmware", narrow ? 92.f : 110.f}}) cols.push_back(c);
  else cols.push_back({"Used by", 220});
  bool old = false;
  {
    Grid g("dongles", cols, 58);
    for (size_t i = 0; g.open && i < all.size(); i++) {
      const DongleRow &d = all[i];
      old |= d.old;
      int c = 0;
      g.Row();
      g.At(c++, d.kind.empty() ? 1 : 2);
      Text(d.serial.c_str(), col::text, g_fonts.medium, kBody);
      if (!d.kind.empty()) Grid::Under(d.kind.c_str(), col::faint);
      g.At(c++, d.note.empty() ? 1 : 2);
      Text(d.status.c_str(), d.color);
      if (!d.note.empty()) Grid::Under(d.note.c_str(), col::faint);
      if (!oh) {
        g.At(c++);
        std::string w;
        for (const auto &e : d.who) w += (w.empty() ? "" : ", ") + NameOf(m, e);
        Text(w.empty() ? "Nothing" : w.c_str(), w.empty() ? col::faint : col::text);
        continue;
      }
      g.At(c++, d.slots && !d.repeater ? 2 : 1);
      if (d.repeater) {
        Text("None", col::faint);
      } else {
        Text(F("%d on", d.linked).c_str(), d.linked ? col::text : col::dim);
        if (d.slots) Grid::Under(F("%d of %d paired", d.paired, d.slots).c_str(), col::faint);
      }
      g.At(c++);
      if (d.loss >= 0) Text(F("%.1f%%", d.loss).c_str(), d.loss > 20 ? col::bad : d.loss > 5 ? col::warn : col::text);
      g.At(c++);
      if (d.rate >= 1) Text(F("%.0f/s", d.rate).c_str());
      g.At(c++, d.old ? 2 : 1);
      Text(d.version.empty() ? "Not reported" : d.version.c_str(), d.version.empty() ? col::faint : col::text);
      if (d.old) Grid::Under("Update available", col::warn);
    }
  }
  if (old) {
    Gap(2);
    Wrapped("OpenHouse has newer dongle firmware. Its own app installs it.", col::warn, kSmall + 0.5f);
  }
  CardEnd();
}

// what each device is and the firmware it runs
void HardwareCard(const Model &m, float W) {
  std::vector<const Device *> list;
  // only what its driver reports: OpenHouse leaves out firmware and hardware, and then a base station has nothing to add
  bool fw = false, hw = false;
  for (const Device &d : m.devices) fw |= d.lighthouse && !d.firmware.empty(), hw |= d.lighthouse && !d.hardware.empty();
  for (int k : {kDevController, kDevTracker, kDevOther, kDevStation})
    for (const Device &d : m.devices)
      if (d.kind == k && d.lighthouse && (k != kDevStation || fw || hw)) list.push_back(&d);
  if (list.empty()) return;
  const bool oh = Openhouse(m), narrow = InnerWidth() < S(880);
  CardBegin(W);
  CardTitle("Firmware and hardware", fw ? "Dates are when the firmware was built" : nullptr);
  std::vector<Col> cols = {{"Device", 0}, {"Model", narrow ? 170.f : 200.f}};
  if (fw) cols.push_back({"Firmware", 110});
  cols.push_back({fw ? "Radio" : "Radio firmware", 110});
  if (hw) cols.push_back({"Hardware", 90});
  if (!narrow) cols.push_back({"On for", 80});
  {
    Grid g("hardware", cols, 58);
    for (size_t i = 0; g.open && i < list.size(); i++) {
      const Device &d = *list[i];
      const bool station = d.kind == kDevStation;
      const OpenhouseLinkInfo *l = station ? nullptr : LinkOf(m, d.serial);
      auto value = [&](const std::string &s, bool update) {
        Text(s.empty() ? "Not reported" : s.c_str(), s.empty() ? col::faint : col::text);
        if (update) Grid::Under("Update available", col::warn);
      };
      int c = 0;
      g.Row();
      g.At(c++, 2);
      Text(d.role.empty() ? KindName(d.kind) : d.role.c_str(), col::text, g_fonts.medium, kBody);
      Grid::Under(d.serial.c_str(), col::faint);
      g.At(c++, d.maker.empty() ? 1 : 2);
      const std::string gen = station ? Generation(d) : "";
      const std::string what = gen.empty() ? d.model : "Base station " + gen;
      Text(what.empty() ? "Not reported" : what.c_str(), what.empty() ? col::faint : col::text);
      if (!d.maker.empty()) Grid::Under(d.maker.c_str(), col::faint);
      // OpenHouse flags the radio's firmware there, not the device's own
      const bool update = d.update && !oh, radio_old = l && l->radio_old;
      if (fw) {
        g.At(c++, update ? 2 : 1);
        value(d.firmware, update);
      }
      g.At(c++, radio_old ? 2 : 1);
      if (station) Text("None", col::faint);
      else value(l && l->radio ? F("0x%08X", l->radio) : d.radio, radio_old);
      if (hw) {
        g.At(c++);
        value(d.hardware, false);
      }
      if (!narrow) {
        g.At(c++);
        auto s = m.tracks.find(d.serial);
        if (s != m.tracks.end() && s->second.total > 1) Text(Dur(s->second.total).c_str());
      }
    }
  }
  if (oh && !fw) {
    Gap(2);
    Wrapped("OpenHouse doesn't pass on the devices' own firmware, only their radio's.", col::faint, kSmall + 0.5f);
  }
  CardEnd();
}

void PageDevices(Model &m, View &, Actions &) {
  Row r = TitleBegin("Devices", 0);
  TitleEnd(r);
  const bool oh = Openhouse(m);
  if (!m.have_status || m.stale) {
    Notice("The driver isn't running, so there's nothing to show. Start SteamVR.", col::accent);
    Gap(4);
  } else if (!m.have_room) {
    Notice("The driver running in SteamVR doesn't report this yet. Restart SteamVR after updating.", col::warn);
    Gap(4);
  } else if (oh && m.room.source != LHS_ROOM_OPENHOUSE) {
    Notice("OpenHouse is running but isn't sharing its room, so base stations are read from SteamVR. Updating OpenHouse "
           "may fix it.",
           col::warn);
    Gap(4);
  } else if (oh && !m.room.settled) {
    Notice(UsedStations(m) < 2 ? "OpenHouse is still placing your base stations. Move a tracker or controller around the room "
                                 "until at least two are placed."
           : !m.room.levelled ? "OpenHouse is still finding which way is level. Look around at your base stations: once three of "
                                "them fit what the cameras see, LighthouseSync starts without waiting for that."
                               : "OpenHouse just placed or moved a base station. The alignment waits until they hold still.",
           col::warn);
    Gap(4);
  }
  int v1 = 0, v2 = 0;
  for (const Device &d : m.devices)
    if (d.kind == kDevStation && d.lighthouse) (!strcmp(Generation(d), "1.0") ? v1 : v2)++;
  if (v1 && v2 && !m.stale && !oh) {
    Notice("1.0 and 2.0 base stations are both on. SteamVR's own driver needs them all to be one kind. OpenHouse can use both.", col::warn);
    Gap(4);
  } else if (v1 && v2 && !m.stale && m.oh.mixed == 0) {
    Notice("1.0 and 2.0 base stations are both on. For devices to use both kinds, turn on Mixed basestations in OpenHouse's settings.", col::warn);
    Gap(4);
  }
  float W = ImGui::GetContentRegionAvail().x, gap = S(16), cw = IM_TRUNC((W - gap) / 2);
  CardsBegin();
  CardBegin(cw);
  DriverCard(m);
  CardEnd();
  CardBegin(W - cw - gap);
  UsingCard(m);
  CardEnd();
  CardsEnd();
  if (m.have_room) RoomStationsCard(m, W);
  MovingCard(m, W);
  DonglesCard(m, W);
  HardwareCard(m, W);
  if (oh && !m.oh.connected)
    Wrapped("OpenHouse isn't answering on this PC, so signal and base station details are missing.", col::faint, kSmall + 0.5f);
}

// ---------------------------------------------------------------- settings

// which of several headsets to use: the ones that answered, and the one chosen should it be off
void HeadsetChoice(const Model &m, Actions &a, bool enabled) {
  const LhsExtra &x = m.ex;
  std::vector<std::pair<std::string, std::string>> all = {{"", "Automatic"}};
  bool found = !x.choice[0];
  for (int i = 0; i < x.ncand && i < LHS_MAX_CANDIDATES; i++) {
    all.push_back({x.cand[i].id, F("%s (%s)", x.cand[i].model[0] ? x.cand[i].model : "Headset", x.cand[i].address)});
    found |= !strcmp(x.cand[i].id, x.choice);
  }
  if (!found) all.push_back({x.choice, "The one you chose (off now)"});
  Text("Headset", col::text, g_fonts.medium, kBody);
  Wrapped("When several headsets answer, Automatic takes the one SteamVR is showing, or else the last one used.", col::dim, kSmall + 0.5f);
  Gap(4);
  for (size_t i = 0; i < all.size(); i++) {
    if (i) ImGui::SameLine(0, S(8));
    if (ImGui::GetContentRegionAvail().x < ButtonWidth(all[i].second.c_str())) ImGui::NewLine();
    const bool on = all[i].first == x.choice;
    if (Button((all[i].second + "##choice" + all[i].first).c_str(), on ? kPrimary : kNormal, enabled) && !on) a.SetSetting("headset", all[i].first);
  }
  SettingNote(m, "headset");
}

void PageSettings(Model &m, View &v, Actions &a) {
  Row r = TitleBegin("Settings", 0);
  TitleEnd(r);
  bool drv = m.have_extra && !m.stale;
  float W = ImGui::GetContentRegionAvail().x;
  if (!drv) {
    Notice("The headset and tracking settings need SteamVR running with the LighthouseSync driver.", col::warn);
    Gap(8);
  }
  const LhsExtra &x = m.ex;

  CardBegin(W);
  CardTitle("Headset connection");
  Gap(4);
  TextSetting(m, v, a, v.host, "host", x.host, "Headset address",
              "Leave it empty to find the headset on the network by itself. If your router drops broadcasts, enter the "
              "headset's IP address. Separate several with commas.",
              "Found automatically", drv);
  if (x.ncand > 1 || x.choice[0]) {
    Divider();
    HeadsetChoice(m, a, drv);
  }
  CardEnd();

  CardBegin(W);
  CardTitle("Tracking");
  Gap(4);
  BoolSetting(m, a, "enabled", x.enabled, "Align lighthouse devices",
              "Turned off, trackers and controllers stay where SteamVR's own lighthouse tracking puts them.", drv);
  Divider();
  BoolSetting(m, a, "gravity", x.gravity, "Gravity levelling",
              "Levels the lighthouse space using the accelerometers of your trackers and controllers.", drv);
  Divider();
  BoolSetting(m, a, "hide", x.hide, "Hide devices until aligned",
              "Trackers and controllers stay hidden until LighthouseSync knows where they are, instead of showing up "
              "somewhere else in the room first.",
              drv);
  CardEnd();

  // not before the headset has this PC's key, which only LHSync's own app can give it so far
  if (x.relay || x.relay_part > LHS_RELAY_NO_KEY) {
    CardBegin(W);
    CardTitle("Controllers");
    Gap(4);
    BoolSetting(m, a, "relay", x.relay, "Use Index controllers in the headset's own SteamVR",
                "On a Steam Frame, controllers connected to this PC can point and click in the dashboard on the headset.", drv);
    const char *why = !x.relay                            ? ""
                      : x.relay_error[0]                  ? x.relay_error
                      : x.relay_part == LHS_RELAY_NO_KEY  ? "The headset doesn't know this PC yet."
                      : x.relay_part == LHS_RELAY_REFUSED ? "The headset belongs to another PC."
                      : x.relay_part == LHS_RELAY_NONE    ? "The connected headset can't take controllers." : "";
    if (*why) Text(why, col::warn, g_fonts.body, kSmall);
    CardEnd();
  }

  CardBegin(W);
  CardTitle("Base stations");
  Gap(4);
  PowerSettings(m, v, a, true);
  CardEnd();

  CardBegin(W);
  CardTitle("Diagnostics");
  Gap(4);
  BoolSetting(m, a, "record", x.record, "Record every session",
              "Saves what the driver receives to a file in the data folder each session, for bug reports.", drv);
  Divider();
  SettingBegin("Developer pages", "Shows the Cameras, Diagnostics and Log pages.", S(40));
  if (Toggle("developer", &m.prefs.developer)) a.PrefsChanged();
  SettingEnd();
  Divider();
  SettingBegin("Data folder", "Logs, recordings and what LighthouseSync has learned about your headsets and base stations.",
               ButtonWidth("Open"));
  if (Button("Open##data")) a.OpenDataFolder();
  SettingEnd();
  CardEnd();

  CardBegin(W);
  CardTitle("Dashboard");
  Gap(4);
  static const char *sizes[] = {"90%", "100%", "115%", "130%", "150%"};
  static const float vals[] = {0.9f, 1.0f, 1.15f, 1.3f, 1.5f};
  int cur = 1;
  for (int i = 0; i < 5; i++)
    if (fabsf(vals[i] - m.prefs.ui_scale) < fabsf(vals[cur] - m.prefs.ui_scale)) cur = i;
  float sw = 0;
  for (const char *s : sizes) sw += Measure(s, g_fonts.medium, kBody).x + S(24);
  SettingBegin("Interface size", "How large text and controls are, here and in VR.", sw + S(6));
  if (Segmented("ui_scale", &cur, sizes, 5)) {
    m.prefs.ui_scale = vals[cur];
    a.PrefsChanged();
  }
  SettingEnd();
  Divider();
  SettingBegin("Open this window with SteamVR",
               "Shows this window on the desktop each time SteamVR starts. The page in SteamVR's dashboard is always there.",
               S(40));
  if (Toggle("open_window", &m.prefs.open_window)) a.PrefsChanged();
  SettingEnd();
  CardEnd();
}

// ---------------------------------------------------------------- updates

// release notes, as plain text: no markdown marks, only a link's text, and only the short version at their start
// (lhs/release_notes.sh)
std::string Plain(std::string md, size_t max) {
  for (const std::string h : {"## What's new\n", "## TLDR\n"})  // the card says so
    if (md.compare(0, h.size(), h) == 0) md.erase(0, h.size());
  md.erase(0, md.find_first_not_of("\r\n"));
  for (const char *end : {"\n## In detail", "\n## Install or update", "\nEverything before this version", "\n### About this release",
                          "\n### Install or update"})
    if (size_t at = md.find(end); at != std::string::npos && at > 0) md.resize(at);
  for (size_t a = 0; (a = md.find('[', a)) != std::string::npos; a++) {
    size_t m = md.find("](", a), z = m == std::string::npos ? m : md.find(')', m);
    if (z == std::string::npos || md.find('\n', a) < z) continue;
    md = md.substr(0, a) + md.substr(a + 1, m - a - 1) + md.substr(z + 1);
  }
  std::string out, line;
  auto flush = [&] {
    size_t i = 0;
    while (i < line.size() && (line[i] == '#' || line[i] == ' ')) i++;
    std::string l = line.substr(i);
    if (l.size() >= 2 && (l[0] == '-' || l[0] == '*') && l[1] == ' ') l = "\xE2\x80\xA2 " + l.substr(2);  // a bullet
    std::string clean;
    for (char c : l)
      if (c != '`' && c != '*') clean += c;
    out += clean + "\n";
    line.clear();
  };
  for (char c : md) {
    if (c == '\r') continue;
    if (c == '\n') flush();
    else line += c;
  }
  if (!line.empty()) flush();
  while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
  if (out.size() > max) out = out.substr(0, max) + "\xE2\x80\xA6";
  return out;
}

// a tag to put in a link
bool PlainTag(const std::string &t) {
  return !t.empty() && std::all_of(t.begin(), t.end(), [](unsigned char c) { return isalnum(c) || c == '.' || c == '-' || c == '_'; });
}

// the headset's updater (lhs/install-frame.sh's timer), through its panel
void HeadsetUpdates(const Model &m, View &v, Actions &a) {
  const PanelInfo &p = m.panel;
  if (!p.repo.empty()) KeyValue("Update source", p.repo, SameRepo(p.repo, m.prefs.repo) ? col::text : col::warn);
  KeyValue("Automatic updates", p.auto_update ? "On, every 6 hours" : "Off");
  KeyValue("Last checked", p.checking ? "Checking now" : p.checked > 0 ? Ago((double)time(nullptr) - p.checked) : "Never");
  if (!p.result.empty() && !p.checking) Text(p.result.c_str(), col::faint, g_fonts.body, kSmall + 0.5f);
  Gap(6);
  if (!p.staged.empty()) {
    Text(F("%s is downloaded. It installs the next time the headset starts.", p.staged.c_str()).c_str(), col::text,
         g_fonts.medium, kBody);
    Gap(2);
    if (Button("Install it now", kPrimary)) a.HeadsetInstall();
    Text("Installing now restarts SteamVR on the headset.", col::dim, g_fonts.body, kSmall);
  } else if (p.auto_update) {
    if (Button("Check now##headset", kNormal, !p.checking)) a.HeadsetCheck();
  } else {
    Wrapped("Run the installer on the headset again to update it, or to turn automatic updates back on:", col::dim, kBody);
    Gap(2);
    CodeLine(F("curl -fsSL https://github.com/%s/releases/latest/download/install-frame.sh | bash", m.prefs.repo.c_str()), a);
    return;
  }
  // set on the headset only: a PC on the network mustn't be able to point it at another repository
  if (!p.repo.empty() && !SameRepo(p.repo, m.prefs.repo)) {
    Gap(6);
    Wrapped(F("The headset updates from %s and this PC from %s. To switch the headset too, open a terminal in its desktop mode "
              "and run this:", p.repo.c_str(), m.prefs.repo.c_str()).c_str(), col::warn, kBody);
    Gap(2);
    CodeLine(F("curl -fsSL https://github.com/%s/releases/latest/download/install-frame.sh | bash", m.prefs.repo.c_str()), a);
  }
}

void PageUpdates(Model &m, View &v, Actions &a) {
  const UpdateInfo &u = m.upd;
  bool busy = u.state == kUpdChecking || u.state == kUpdDownloading;
  Row r = TitleBegin("Updates", ButtonWidth("Check now"));
  if (Button("Check now", kNormal, !busy && !u.dev_build)) a.CheckUpdates();
  TitleEnd(r);
  float W = ImGui::GetContentRegionAvail().x;

  CardBegin(W);
  CardTitle("This PC");
  Gap(2);
  KeyValue("Installed", LHS_VERSION);
  if (m.have_extra && m.ex.driver_version[0] && strcmp(m.ex.driver_version, LHS_VERSION) != 0)
    KeyValue("Running in SteamVR", F("%s, until SteamVR restarts", m.ex.driver_version), col::warn);
  KeyValue("Latest", !u.latest.empty() ? (u.published.empty() ? u.latest : F("%s, released %s", u.latest.c_str(), u.published.c_str()))
                     : u.state == kUpdChecking ? "Checking" : "Not checked yet");
  KeyValue("Last checked", u.checked.empty() ? "Never" : u.checked);
  Gap(6);
  if (u.dev_build) {
    Notice("This is a development build, so it updates from git and your own builds, not from releases.", col::accent);
  } else {
    switch (u.state) {
      case kUpdChecking: Text("Checking GitHub for a new version.", col::dim); break;
      case kUpdCurrent: Text("You have the latest version.", col::good); break;
      case kUpdAvailable:
        Text((u.other ? F("Version %s from %s is available.", u.latest.c_str(), u.repo.c_str())
                      : F("Version %s is available.", u.latest.c_str())).c_str(), col::text, g_fonts.medium, kBody);
        if (u.other)
          Wrapped(F("This version came from %s. Installing replaces it with theirs, whatever the version numbers say.", LHS_REPO).c_str(),
                  col::dim, kSmall + 0.5f);
        Gap(2);
        if (Button("Download and install", kPrimary)) a.InstallUpdate();
        break;
      case kUpdDownloading:
        Text(F("Downloading %s", u.latest.c_str()).c_str(), col::dim);
        Progress(u.progress, std::min(InnerWidth(), S(420)));
        break;
      case kUpdInstalled: Notice("Installed. Restart SteamVR to finish the update.", col::good); break;
      case kUpdFailed:
        Wrapped(F("Couldn't update: %s", u.error.c_str()).c_str(), col::bad, kBody);
        Gap(2);
        if (Button("Try again")) a.CheckUpdates();
        break;
      default: Text("Not checked yet.", col::dim); break;
    }
  }
  if (!u.notes.empty() && (u.state == kUpdAvailable || u.state == kUpdDownloading || u.state == kUpdInstalled)) {
    Gap(6);
    Divider();
    Text(F("What's new in %s", u.latest.c_str()).c_str(), col::text, g_fonts.medium, kBody);
    Gap(2);
    Wrapped(Plain(u.notes, 6000).c_str(), col::dim, kBody);
    if (PlainTag(u.latest)) {
      Gap(6);
      if (Button("Read the full release notes")) a.OpenUrl(F("https://github.com/%s/releases/tag/%s", m.prefs.repo.c_str(), u.latest.c_str()));
      if (v.vr) Text("Opens in the browser on your PC's desktop.", col::faint, g_fonts.body, kSmall + 0.5f);
    }
  }
  CardEnd();

  CardBegin(W);
  CardTitle("Headset");
  Gap(2);
  const char *model = m.st.headset[0] ? m.st.headset : nullptr;
  KeyValue("Headset", model ? model : "Not connected");
  if (m.panel.connected && !m.panel.installed.empty()) KeyValue("Installed", m.panel.installed);
  else KeyValue("Headset software", m.have_extra && m.ex.module_version[0] ? m.ex.module_version : "Unknown");
  const bool elsewhere = m.panel.connected && !m.panel.repo.empty() && !SameRepo(m.panel.repo, m.prefs.repo);
  if (!u.latest.empty() && !elsewhere) KeyValue("Latest", u.latest);  // the PC's source's, which isn't the headset's then
  const bool magisk = model && (strstr(model, "Quest") || (strstr(model, "Pico 4") && !strstr(model, "Ultra")));
  const bool other = model && (strstr(model, "Galaxy") || strstr(model, "SM-I610") || strstr(model, "Ultra"));
  bool frame = model && strstr(model, "Frame");
  if (m.panel.connected) {
    HeadsetUpdates(m, v, a);
    frame = true;  // nothing about the other headsets here
  } else if (other) {
    Gap(6);
    Wrapped("This headset's part comes from another project, which has its updates.", col::dim, kBody);
  } else if (!magisk) {
    Gap(6);
    Wrapped(frame ? "On the Steam Frame, use the installer app from the release page, or run this in a terminal in desktop mode:"
                  : "On a Steam Frame, use the installer app from the release page, or run this in a terminal in desktop mode:",
            col::dim, kBody);
    Gap(2);
    CodeLine(F("curl -fsSL https://github.com/%s/releases/latest/download/install-frame.sh | bash", m.prefs.repo.c_str()), a);
    Gap(2);
    Wrapped("It installs the latest release, checked against the published checksums, and restarts SteamVR on the "
            "headset. After that the headset keeps itself up to date: new releases download in the background and "
            "install the next time it starts.",
            col::faint, kSmall + 0.5f);
  }
  if (!frame && !other) {
    Gap(6);
    Wrapped(magisk ? "Magisk updates the module: open Magisk, go to Modules and tap Update on LighthouseSync."
                  : "On a Quest or Pico 4, Magisk updates the module: open Magisk, go to Modules and tap Update on LighthouseSync.",
            col::dim, kBody);
  }
  CardEnd();

  CardBegin(W);
  CardTitle("Update settings");
  Gap(4);
  SettingBegin("Check for updates automatically",
               "Looks for a new release when SteamVR starts and every 6 hours. Nothing installs until you choose to.", S(40));
  if (Toggle("auto_check", &m.prefs.auto_check)) a.PrefsChanged();
  SettingEnd();
  Divider();
  SettingBegin("Update source",
               "The GitHub repository releases come from, as owner/name. Change it to follow a fork of LighthouseSync.",
               S(340));
  if (v.vr) {
    VrText(a, "repo", "Update source", m.prefs.repo.c_str(), LHS_REPO, S(340), true);
  } else if (TextField("repo", v.repo, m.prefs.repo, S(340))) {
    if (ValidRepo(v.repo.buf)) {
      m.prefs.repo = v.repo.buf;
      v.repo_error.clear();
      a.PrefsChanged();
      a.CheckUpdates();
    } else {
      v.repo_error = "That isn't owner/name, like " LHS_REPO ".";
      v.repo.base.clear();
    }
  }
  SettingEnd();
  if (!v.repo_error.empty()) Text(v.repo_error.c_str(), col::bad, g_fonts.body, kSmall);
  SettingNote(m, "repo");
  if (!SameRepo(m.prefs.repo, LHS_REPO)) {
    Gap(4);
    Wrapped(F("Updates from %s are programs that run on this PC. LighthouseSync can only check that a download arrived whole, "
              "not that it's safe, so follow only people you trust.", m.prefs.repo.c_str()).c_str(),
            col::warn, kSmall + 0.5f);
    Gap(4);
    if (Button(F("Back to %s", LHS_REPO).c_str())) {
      m.prefs.repo = LHS_REPO;
      v.repo.base.clear();
      v.repo_error.clear();
      a.PrefsChanged();
      a.CheckUpdates();
    }
  }
  CardEnd();
}

// ---------------------------------------------------------------- developer pages

// ---------------------------------------------------------------- the cameras' spots

constexpr ImU32 kGlass = IM_COL32(8, 9, 10, 255);  // behind the spots
constexpr double kTrail = 1.2;                     // s a spot fades over in a camera's image

ImU32 DotColor(int kind) {
  switch (kind) {
    case LHS_DOT_STATION: return col::good;
    case LHS_DOT_LIGHT: return col::warn;
    case LHS_DOT_LAMP: return col::dim;
    default: return col::accent;
  }
}

const char *DotName(int kind) {
  switch (kind) {
    case LHS_DOT_STATION: return "Base station";
    case LHS_DOT_LIGHT: return "Other light";
    case LHS_DOT_LAMP: return "Lamp or window";
    default: return "Dim light";
  }
}

// each kind has its own shape too: a ringed dot, a dot, a small ring, a square
void DrawDot(ImDrawList *dl, ImVec2 q, float r, int kind, float a, bool ring = true) {
  ImU32 c = ImGui::GetColorU32(Alpha(DotColor(kind), a));
  switch (kind) {
    case LHS_DOT_STATION:
      dl->AddCircleFilled(q, r, c, 16);
      if (ring) dl->AddCircle(q, r + S(3), ImGui::GetColorU32(Alpha(DotColor(kind), a * 0.6f)), 20, S(1));
      break;
    case LHS_DOT_LIGHT: dl->AddCircleFilled(q, r, c, 16); break;
    case LHS_DOT_LAMP: dl->AddRect(ImVec2(q.x - r, q.y - r), ImVec2(q.x + r, q.y + r), c, S(2), 0, S(1.5f)); break;
    default: dl->AddCircle(q, std::max(S(2), r), c, 16, S(1.5f));
  }
}

// where a base station should be: the corners of a square, so a spot in the middle stays plain to see
void DrawAim(ImDrawList *dl, ImVec2 q, float r, ImU32 c) {
  float n = r * 0.45f, w = S(1.5f);
  for (int i = 0; i < 4; i++) {
    float sx = i & 1 ? 1.f : -1.f, sy = i & 2 ? 1.f : -1.f;
    ImVec2 k(q.x + sx * r, q.y + sy * r);
    dl->AddLine(k, ImVec2(k.x - sx * n, k.y), c, w);
    dl->AddLine(k, ImVec2(k.x, k.y - sy * n), c, w);
  }
}

// which small squares of a drawing already have a newer spot: one spot there looks the same as hundreds, and a room full
// of lights has thousands
struct Cells {
  ImVec2 at;
  float size;
  int w, h;
  std::vector<uint8_t> used;
  Cells(ImVec2 lo, ImVec2 hi, float cell)
      : at(lo), size(cell), w((int)((hi.x - lo.x) / cell) + 1), h((int)((hi.y - lo.y) / cell) + 1), used((size_t)w * h) {}
  bool Take(ImVec2 q, int kind) {  // false: outside, or taken by this kind
    int x = (int)floorf((q.x - at.x) / size), y = (int)floorf((q.y - at.y) / size);
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    uint8_t &u = used[(size_t)y * w + x], bit = (uint8_t)(1 << (kind & 7));
    if (u & bit) return false;
    u |= bit;
    return true;
  }
};

// an older spot: a small square, which the renderer fills far faster than a circle
void DrawSpeck(ImDrawList *dl, ImVec2 q, ImU32 c, float a) {
  float r = S(1.6f);
  dl->AddRectFilled(ImVec2(q.x - r, q.y - r), ImVec2(q.x + r, q.y + r), ImGui::GetColorU32(Alpha(c, a)));
}

// s beside q (below it when there's room), kept inside lo..hi
void DrawLabel(ImDrawList *dl, ImVec2 q, float away, ImVec2 lo, ImVec2 hi, ImU32 c, const char *s) {
  ImVec2 ts = Measure(s, g_fonts.body, kSmall);
  float y = q.y + away + S(4);
  if (y + ts.y > hi.y - S(4)) y = q.y - away - S(4) - ts.y;
  DrawSmall(dl, ImVec2(std::clamp(q.x - ts.x * 0.5f, lo.x + S(6), std::max(lo.x + S(6), hi.x - ts.x - S(6))), y), c, s);
}

// what the shapes mean, on one line
void DotLegend(bool aims) {
  ImVec2 p = ImGui::GetCursorScreenPos();
  float x = p.x, h = Measure("A", g_fonts.body, kSmall).y, W = ImGui::GetContentRegionAvail().x;
  ImDrawList *dl = ImGui::GetWindowDrawList();
  float y = p.y;
  for (int k = 0; k < (aims ? 5 : 4); k++) {
    const char *s = k == 4 ? "Where a base station should be" : DotName(k);
    float w = S(20) + Measure(s, g_fonts.body, kSmall).x;
    if (x > p.x && x + w > p.x + W) { x = p.x; y += h + S(6); }
    ImVec2 q(x + S(7), y + h * 0.5f + S(1));
    if (k == 4) DrawAim(dl, q, S(6), ImGui::GetColorU32(col::text));
    else DrawDot(dl, q, k == LHS_DOT_LAMP ? S(4.5f) : S(3.5f), k, 1);
    DrawSmall(dl, ImVec2(x + S(20), y), col::dim, s);
    x += w + S(20);
  }
  ImGui::Dummy(ImVec2(W, y + h - p.y));
}

std::string StationName(const Model &m, int i) { return i >= 0 && i < m.cams.head.nst ? m.cams.head.serial[i] : "Base station"; }

std::string DescribeDot(const Model &m, const LhsDot &d) {
  std::string s = d.kind == LHS_DOT_STATION ? StationName(m, d.station) + F(", %.2f° off", sqrtf(d.dx * d.dx + d.dy * d.dy)) : DotName(d.kind);
  return s + F(", %d px, brightness %d", d.npx, d.peak);
}

const LhsCamView *WatchedCam(const Model &m, int id) {
  for (int i = 0; m.cams.have && i < m.cams.head.ncam; i++)
    if (m.cams.head.cam[i].id == id && m.now - m.cams.head.cam[i].t < 2) return &m.cams.head.cam[i];
  return nullptr;
}

// SteamOS sending one camera's picture for two (Sync::Copies)
bool CopiedCamera(const Model &m) {
  for (int i = 0; m.have_extra && !m.stale && i < m.ex.ncam && i < LHS_MAX_CAM; i++) {
    const LhsCam &c = m.ex.cam[i];
    if (c.used < LHS_CAM_COPY || m.ex.updated - c.last > 5) continue;
    const char *os = m.have_room && !strncmp(m.room.headset_fw, "SteamOS", 7) ? m.room.headset_fw : "SteamOS";
    Notice(F("Cameras %d and %d on the headset are sending the same picture, so camera %d is left out. %s does this when color "
             "cameras are plugged into the headset. To get camera %d back, unplug them and restart the headset. A newer SteamOS may fix it.",
             c.used - LHS_CAM_COPY, c.id, c.id, os, c.id).c_str(),
           col::warn);
    return true;
  }
  return false;
}

void CameraCard(const Model &m, const LhsCam &c, float w) {
  CardBegin(w);
  CardTitle(F("Camera %d", c.id).c_str(), c.w > 0 ? F("%d x %d", c.w, c.h).c_str() : "Size not known yet");
  const bool copy = c.used >= LHS_CAM_COPY;
  const std::string use = copy ? F("Left out: it sends camera %d's picture", c.used - LHS_CAM_COPY)
                          : c.used == 1 ? "Used for the alignment" : c.used == 0 ? "Left out of the alignment" : "Use not known yet";
  Text(use.c_str(), copy ? col::warn : c.used == 1 ? col::good : col::dim, g_fonts.body, kSmall + 0.5f);
  Gap(4);
  float iw = InnerWidth();
  float aspect = c.w > 0 && c.h > 0 ? (float)c.h / c.w : 0.75f;
  float ih = std::min(iw * aspect, S(360));
  float dw = ih / aspect;
  ImVec2 at = ImGui::GetCursorScreenPos(), p(at.x + (iw - dw) * 0.5f, at.y), e(p.x + dw, p.y + ih);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, e, ImGui::GetColorU32(kGlass), S(6));
  double age = m.ex.updated - c.last;
  bool live = c.last > 0 && age < 2;
  const LhsCamView *v = WatchedCam(m, c.id);
  int seen = 0, matched = 0;
  if (c.w > 0 && c.h > 0 && (live || v)) {
    dl->PushClipRect(p, e, true);
    const float k = dw / c.w;
    ImU32 grid = ImGui::GetColorU32(Alpha(col::line, 0.5f));
    for (int i = 1; i < 4; i++) {
      dl->AddLine(ImVec2(p.x + dw * i / 4, p.y), ImVec2(p.x + dw * i / 4, e.y), grid, S(1));
      dl->AddLine(ImVec2(p.x, p.y + ih * i / 4), ImVec2(e.x, p.y + ih * i / 4), grid, S(1));
    }
    auto Pos = [&](float x10, float y10) { return ImVec2(p.x + x10 * 0.1f * k, p.y + y10 * 0.1f * k); };
    auto Size = [&](int npx) { return std::clamp(sqrtf((float)std::max(npx, 1)) * k * 0.9f, S(2.5f), S(26)); };
    ImVec2 mouse = ImGui::GetMousePos();
    const LhsDot *under = nullptr;
    float best = S(14) * S(14);
    if (v) {
      double hit[LHS_DOTS_STATIONS];
      std::fill(hit, hit + LHS_DOTS_STATIONS, -1e9);
      Cells cells(p, e, S(2));
      for (auto it = m.cams.dots.rbegin(); it != m.cams.dots.rend(); ++it) {
        const LhsDot &d = *it;
        if (d.cam != c.id) continue;
        double old = m.now - d.t;
        if (old < 5) { seen++; matched += d.kind == LHS_DOT_STATION; }
        if (d.kind == LHS_DOT_STATION && d.station >= 0 && d.station < LHS_DOTS_STATIONS) hit[d.station] = std::max(hit[d.station], d.t);
        if (old > kTrail) continue;
        bool newest = d.t >= v->t;
        float f = 1 - (float)std::clamp(old / kTrail, 0., 1.);
        ImVec2 q = Pos(d.x10, d.y10);
        if (newest) {
          DrawDot(dl, q, Size(d.npx), d.kind, 1);
          float dx = q.x - mouse.x, dy = q.y - mouse.y;
          if (dx * dx + dy * dy < best) { best = dx * dx + dy * dy; under = &d; }
        } else if (d.kind != LHS_DOT_LAMP && cells.Take(q, d.kind)) {  // a lamp's trail would only smear
          dl->AddCircleFilled(q, std::max(S(1.2f), Size(d.npx) * 0.6f * f), ImGui::GetColorU32(Alpha(DotColor(d.kind), 0.45f * f * f)), 8);
        }
      }
      for (int i = 0; m.cams.head.aligned && i < m.cams.head.nst; i++) {
        const LhsAim &a = v->st[i];
        // bright just after a flash, then settling
        float lit = 1 - (float)std::clamp((m.now - hit[i]) / 1.5, 0., 1.);
        ImU32 tone = Alpha(lit > 0 ? col::good : col::dim, 0.55f + 0.45f * lit);
        if (a.in_view) {
          ImVec2 q = Pos(a.x * 10, a.y * 10);
          DrawAim(dl, q, S(13), ImGui::GetColorU32(tone));
          DrawLabel(dl, q, S(13), p, e, tone, m.cams.head.serial[i]);
        } else {  // an arrow at the edge, the way to turn
          ImVec2 mid((p.x + e.x) * 0.5f, (p.y + e.y) * 0.5f);
          float in = S(12), hx = dw * 0.5f - in, hy = ih * 0.5f - in;
          float n = std::max(fabsf(a.x) / hx, fabsf(a.y) / hy);
          if (!(n > 0)) continue;
          ImVec2 q(mid.x + a.x / n, mid.y + a.y / n), u(a.x * S(8), a.y * S(8)), s(-a.y * S(5), a.x * S(5));
          dl->AddTriangleFilled(ImVec2(q.x + u.x, q.y + u.y), ImVec2(q.x + s.x, q.y + s.y), ImVec2(q.x - s.x, q.y - s.y),
                                ImGui::GetColorU32(Alpha(col::faint, 0.9f)));
          ImVec2 ts = Measure(m.cams.head.serial[i], g_fonts.body, kSmall);
          ImVec2 lp(std::clamp(q.x - a.x * (S(10) + ts.x * 0.5f) - ts.x * 0.5f, p.x + S(8), e.x - S(8) - ts.x),
                    std::clamp(q.y - a.y * S(16) - ts.y * 0.5f, p.y + S(6), e.y - S(6) - ts.y));
          DrawSmall(dl, lp, col::faint, m.cams.head.serial[i]);
        }
      }
    } else {  // a driver that doesn't label them: the newest frame's, by size and brightness
      for (int i = 0; i < c.nb && i < LHS_MAX_BLOBS; i++) {
        const LhsBlob &b = c.b[i];
        DrawDot(dl, Pos(b.x10, b.y10), Size(b.npx), b.npx > 400 ? LHS_DOT_LAMP : b.peak >= 250 ? LHS_DOT_LIGHT : LHS_DOT_DIM, 1);
      }
    }
    if (under && ImGui::IsMouseHoveringRect(p, e)) {
      ImVec2 q = Pos(under->x10, under->y10);
      dl->AddCircle(q, Size(under->npx) + S(6), ImGui::GetColorU32(col::text), 24, S(1.5f));
      std::string s = DescribeDot(m, *under);
      ImVec2 ts = Measure(s.c_str(), g_fonts.body, kSmall);
      dl->AddRectFilled(ImVec2(p.x, e.y - ts.y - S(12)), e, ImGui::GetColorU32(Alpha(col::panel, 0.92f)));
      DrawSmall(dl, ImVec2(p.x + S(8), e.y - ts.y - S(6)), col::text, s.c_str());
    }
    dl->PopClipRect();
  } else {
    const char *t = c.last > 0 ? "No new frames" : "No frames yet";
    ImVec2 ts = Measure(t, g_fonts.body, kSmall);
    DrawSmall(dl, ImVec2(p.x + (dw - ts.x) * 0.5f, p.y + (ih - ts.y) * 0.5f), col::faint, t);
  }
  ImGui::Dummy(ImVec2(iw, ih));
  Gap(4);
  KeyValue("Frames", live ? F("%.0f/s, brightness %d of 255", c.fps, c.mean) : "None");
  KeyValue("Spots", live ? F("%.0f/s, %d in the newest frame", c.blob_rate, c.nblobs < 0 ? 0 : c.nblobs) : "None");
  if (v && m.cams.head.aligned) KeyValue("From base stations", seen ? F("%d of %d in 5 s", matched, seen) : "No spots in 5 s");
  if (!live) KeyValue("Newest frame", c.last > 0 ? Ago(age) : "Not yet");
  CardEnd();
}

float Turn(float a) {  // degrees, to -180..180
  a = fmodf(a + 180, 360);
  return (a < 0 ? a + 360 : a) - 180;
}

// every direction around the headset, unrolled: the spots where they are in the room, the base stations, and the part
// each camera sees
void AroundCard(const Model &m, View &v, float w) {
  const LhsDotsHead &h = m.cams.head;
  const float lo = -30, hi = 85;  // elevations shown
  CardBegin(w);
  CardTitle("Around the headset", "older spots fade out");
  float iw = InnerWidth(), k = iw / 360, ih = (hi - lo) * k;
  ImVec2 p = ImGui::GetCursorScreenPos(), e(p.x + iw, p.y + ih);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(p, e, ImGui::GetColorU32(kGlass), S(6));
  dl->PushClipRect(p, e, true);

  // the base stations stay in the middle: turn the view only when they're well off it
  if (h.aligned && h.nst) {
    float sx = 0, cx = 0;
    for (int i = 0; i < h.nst; i++) { sx += sinf(h.st_az[i] * 0.0174533f); cx += cosf(h.st_az[i] * 0.0174533f); }
    float mid = atan2f(sx, cx) / 0.0174533f;
    if (sx * sx + cx * cx > 0.01f && fabsf(Turn(mid - v.around)) > 40) v.around = mid;
  }
  auto X = [&](float az) { return p.x + (Turn(az - v.around) + 180) * k; };
  auto Y = [&](float el) { return p.y + (hi - el) * k; };
  for (int a = -180; a < 180; a += 45)
    dl->AddLine(ImVec2(X((float)a), p.y), ImVec2(X((float)a), e.y), ImGui::GetColorU32(Alpha(col::line, 0.5f)), S(1));
  for (int el = 0; el < hi; el += 30) {
    dl->AddLine(ImVec2(p.x, Y((float)el)), ImVec2(e.x, Y((float)el)), ImGui::GetColorU32(Alpha(el ? col::line : col::faint, 0.5f)), S(1));
    DrawSmall(dl, ImVec2(p.x + S(8), Y((float)el) + S(2)), col::faint, el ? F("%d° up", el).c_str() : "Eye level");
  }

  // the cameras' images: three copies a turn apart, so one across the edge shows on both sides
  for (int c = 0; c < h.ncam; c++) {
    const LhsCamView &cv = h.cam[c];
    if (m.now - cv.t > 2 || cv.nedge < 3) continue;
    std::vector<ImVec2> pts;
    float az = Turn(cv.edge[0][0] - v.around), first = az;
    for (int i = 0; i <= cv.nedge; i++) {
      const float *q = cv.edge[i % cv.nedge];
      az += Turn(q[0] - v.around - az);
      pts.push_back(ImVec2(p.x + (az + 180) * k, Y(q[1])));
    }
    bool pole = fabsf(az - first) > 180;  // it sees straight up: the outline goes all the way round
    for (int turn = -1; turn <= 1; turn++) {
      std::vector<ImVec2> o = pts;
      for (ImVec2 &q : o) q.x += turn * iw;
      dl->AddPolyline(o.data(), (int)o.size(), ImGui::GetColorU32(Alpha(col::accent, 0.55f)), 0, S(1.5f));
    }
    if (!pole) {
      float x = 0;
      for (int i = 0; i < cv.nedge; i++) x += pts[i].x / cv.nedge;
      x = p.x + fmodf(fmodf(x - p.x, iw) + iw, iw);
      DrawLabel(dl, ImVec2(x, Y(-12)), 0, p, e, Alpha(col::accent, 0.8f), F("Camera %d", cv.id).c_str());
    }
  }

  double hit[LHS_DOTS_STATIONS];
  std::fill(hit, hit + LHS_DOTS_STATIONS, -1e9);
  Cells cells(p, e, S(2));
  for (auto it = m.cams.dots.rbegin(); it != m.cams.dots.rend(); ++it) {
    const LhsDot &d = *it;
    if (!d.aimed) continue;
    bool st = d.kind == LHS_DOT_STATION && d.station >= 0 && d.station < h.nst;
    if (st) hit[d.station] = std::max(hit[d.station], d.t);
    // a base station's are kept by where it is now: walking about would smear them
    double keep = st ? kDotsKept : 8;
    float f = 1 - (float)std::clamp((m.now - d.t) / keep, 0., 1.);
    if (f <= 0) continue;
    if (st && !h.aligned) continue;
    float az = st ? h.st_az[d.station] + d.dx / std::max(0.2f, cosf(h.st_el[d.station] * 0.0174533f)) : d.az;
    float el = st ? h.st_el[d.station] + d.dy : d.el;
    ImVec2 q(X(az), Y(el));
    if (!cells.Take(q, d.kind)) continue;
    if (m.now - d.t < 0.3) DrawDot(dl, q, d.kind == LHS_DOT_LAMP ? S(5) : S(2.5f), d.kind, 0.9f, false);
    else DrawSpeck(dl, q, DotColor(d.kind), (d.kind == LHS_DOT_LAMP ? 0.35f : 0.6f) * f);
  }
  for (int i = 0; h.aligned && i < h.nst; i++) {
    float lit = 1 - (float)std::clamp((m.now - hit[i]) / 1.5, 0., 1.);
    ImU32 tone = Alpha(lit > 0 ? col::good : col::dim, 0.6f + 0.4f * lit);
    ImVec2 q(X(h.st_az[i]), std::clamp(Y(h.st_el[i]), p.y + S(14), e.y - S(14)));
    DrawAim(dl, q, S(11), ImGui::GetColorU32(tone));
    DrawLabel(dl, q, S(11), p, e, tone, h.serial[i]);
  }
  bool faces = false;
  for (int c = 0; c < h.ncam; c++) faces |= m.now - h.cam[c].t < 2;
  if (faces) {
    ImVec2 q(X(h.head_az), std::clamp(Y(h.head_el), p.y + S(8), e.y - S(8)));
    ImU32 c = ImGui::GetColorU32(col::text);
    dl->AddLine(ImVec2(q.x - S(7), q.y), ImVec2(q.x + S(7), q.y), c, S(1.5f));
    dl->AddLine(ImVec2(q.x, q.y - S(7)), ImVec2(q.x, q.y + S(7)), c, S(1.5f));
    DrawLabel(dl, q, S(7), p, e, col::text, "You're facing here");
  } else {
    const char *t = "No new frames";
    ImVec2 ts = Measure(t, g_fonts.body, kSmall);
    DrawSmall(dl, ImVec2(p.x + (iw - ts.x) * 0.5f, p.y + (ih - ts.y) * 0.5f), col::faint, t);
  }
  dl->PopClipRect();
  ImGui::Dummy(ImVec2(iw, ih));
  CardEnd();
}

// a base station's flashes around where it should be, out to the half degree the alignment takes
void TargetCard(const Model &m, int station, float w) {
  CardBegin(w);
  CardTitle(m.cams.head.serial[station]);
  float iw = InnerWidth(), r = std::min(iw * 0.5f, S(84));
  ImVec2 at = ImGui::GetCursorScreenPos(), c(at.x + iw * 0.5f, at.y + r);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddCircleFilled(c, r, ImGui::GetColorU32(kGlass), 48);
  for (int i = 1; i <= 2; i++) dl->AddCircle(c, r * i / 2 - S(0.5f), ImGui::GetColorU32(i == 2 ? col::line : Alpha(col::line, 0.8f)), 48, S(1));
  dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), ImGui::GetColorU32(Alpha(col::line, 0.8f)), S(1));
  dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), ImGui::GetColorU32(Alpha(col::line, 0.8f)), S(1));
  DrawSmall(dl, ImVec2(c.x + r * 0.5f + S(3), c.y + S(1)), col::faint, "0.25°");
  std::vector<float> off;
  Cells cells(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), S(2));
  for (auto it = m.cams.dots.rbegin(); it != m.cams.dots.rend(); ++it) {
    const LhsDot &d = *it;
    if (d.kind != LHS_DOT_STATION || d.station != station) continue;
    float f = 1 - (float)std::clamp((m.now - d.t) / kDotsKept, 0., 1.);
    off.push_back(sqrtf(d.dx * d.dx + d.dy * d.dy));
    ImVec2 q(c.x + d.dx / 0.5f * r, c.y - d.dy / 0.5f * r);
    if (cells.Take(q, 0)) DrawSpeck(dl, q, col::good, 0.15f + 0.65f * f);
  }
  ImGui::Dummy(ImVec2(iw, r * 2));
  Gap(4);
  KeyValue("Flashes", F("%d in %.0f s", (int)off.size(), kDotsKept));
  if (!off.empty()) std::nth_element(off.begin(), off.begin() + off.size() / 2, off.end());
  KeyValue("Typically off by", off.empty() ? "None" : F("%.2f°", off[off.size() / 2]));
  CardEnd();
}

void PageCameras(Model &m, View &v, Actions &) {
  static const char *views[] = {"Each camera", "Around you"};
  float sw = 0;
  for (const char *s : views) sw += Measure(s, g_fonts.medium, kBody).x + S(24);
  Row r = TitleBegin("Cameras", sw + S(6));
  Segmented("camview", &v.cam_view, views, 2);
  TitleEnd(r);
  Wrapped("The light spots the tracking cameras see, and what the driver takes each one for. Only the spots' positions, size "
          "and brightness leave the headset, never its camera images.",
          col::dim, kBody);
  Gap(6);
  if (!m.have_extra || m.ex.ncam == 0) {
    Notice("No camera data yet. It comes in while the headset is connected and tracking.", col::accent);
    return;
  }
  if (CopiedCamera(m)) Gap(8);
  DotLegend(m.cams.have && m.cams.head.aligned);
  Gap(8);
  if (!m.cams.have) {
    Notice("The driver running in SteamVR doesn't label the spots yet. Restart SteamVR after updating.", col::warn);
    Gap(8);
  } else if (!m.cams.head.aligned) {
    Notice("Base stations are marked here once the alignment has found them. Look around the room.", col::accent);
    Gap(8);
  }
  float W = ImGui::GetContentRegionAvail().x, gap = S(16);
  if (v.cam_view == 1) {
    if (!m.cams.have) return;
    CardsBegin();
    AroundCard(m, v, W);
    CardsEnd();
    const int n = m.cams.head.aligned ? m.cams.head.nst : 0, per = 4;
    for (int i = 0; i < n; i += per) {
      const float cw = IM_TRUNC((W - gap * (per - 1)) / per);
      CardsBegin();
      for (int k = i; k < n && k < i + per; k++) TargetCard(m, k, cw);
      CardsEnd();
    }
    return;
  }
  // the Frame's lower pair sends nothing: a line instead of two empty images
  std::vector<int> show;
  std::string unread;
  int nunread = 0;
  for (int i = 0; i < m.ex.ncam && i < LHS_MAX_CAM; i++) {
    const LhsCam &c = m.ex.cam[i];
    if (c.used == 0 && c.last <= 0) unread += (nunread++ ? " and " : "") + std::to_string(c.id);
    else show.push_back(i);
  }
  float cw = IM_TRUNC((W - gap) / 2);
  for (size_t i = 0; i < show.size(); i += 2) {
    CardsBegin();
    CameraCard(m, m.ex.cam[show[i]], cw);
    if (i + 1 < show.size()) CameraCard(m, m.ex.cam[show[i + 1]], W - cw - gap);
    CardsEnd();
  }
  if (!unread.empty())
    Wrapped(F("Not read: camera%s %s, which hardly ever see%s a base station.", nunread > 1 ? "s" : "", unread.c_str(), nunread > 1 ? "" : "s").c_str(), col::faint, kSmall + 0.5f);
}

void FunnelRow(const char *label, int64_t n, int64_t of, ImU32 tone) {
  float w = InnerWidth();
  KeyValue(label, of > 0 ? F("%lld  (%.0f%%)", (long long)n, 100.0 * n / of) : F("%lld", (long long)n));
  ImVec2 p = ImGui::GetCursorScreenPos();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(p.x, p.y - S(4)), ImVec2(p.x + w, p.y - S(1)), ImGui::GetColorU32(col::raised_hi), S(2));
  if (of > 0 && n > 0)
    dl->AddRectFilled(ImVec2(p.x, p.y - S(4)), ImVec2(p.x + w * (float)std::min<double>(1.0, (double)n / of), p.y - S(1)),
                      ImGui::GetColorU32(tone), S(2));
  ImGui::Dummy(ImVec2(w, S(2)));
}

void PageDiagnostics(Model &m, View &v, Actions &a) {
  Row r = TitleBegin("Diagnostics", 0);
  TitleEnd(r);
  const LhsExtra &x = m.ex;
  const QlhsStatus &s = m.st;
  float W = ImGui::GetContentRegionAvail().x, gap = S(16), cw = IM_TRUNC((W - gap) / 2);
  if (!m.have_extra) {
    Notice("The driver running in SteamVR doesn't report these details. Restart SteamVR after updating.", col::warn);
    Gap(8);
  }

  CardsBegin();
  CardBegin(cw);
  CardTitle("Bright spots", "since SteamVR started");
  Gap(2);
  KeyValue("Camera frames", F("%lld", (long long)x.spot_frames));
  FunnelRow("Spots seen", x.spot_seen, x.spot_seen, col::faint);
  FunnelRow("Used for the alignment", x.spot_used, x.spot_seen, col::accent);
  Gap(4);
  Text("Left out because", col::faint, g_fonts.medium, kSmall);
  FunnelRow("The headset was still", x.spot_still, x.spot_seen, col::faint);
  FunnelRow("The headset moved fast", x.spot_fast, x.spot_seen, col::faint);
  FunnelRow("Too large", x.spot_big, x.spot_seen, col::faint);
  FunnelRow("Not a base station", x.spot_other, x.spot_seen, col::faint);
  FunnelRow("Too dim", x.spot_dim, x.spot_seen, col::faint);
  if (m.have_room && m.room.spot_unsettled) FunnelRow("OpenHouse's room was settling", m.room.spot_unsettled, x.spot_seen, col::faint);
  CardEnd();
  CardBegin(W - cw - gap);
  CardTitle("Link to the headset");
  Gap(2);
  KeyValue("Connected for", x.connected_for >= 0 ? Dur(x.connected_for) : "Not connected");
  KeyValue("Lines per second", F("%.0f", x.lines_per_s));
  KeyValue("Round trip", s.rtt_ms > 0 ? F("%.1f ms", s.rtt_ms) : "Not measured");
  KeyValue("Camera frames", s.cam_fps > 0.5 ? F("%.0f/s", s.cam_fps) : "None");
  KeyValue("Last heartbeat", x.heartbeat_age >= 0 ? Ago(x.heartbeat_age) : "None yet");
  if (x.heartbeat[0]) {
    Gap(2);
    Mono(x.heartbeat, col::dim, kSmall);
  }
  CardEnd();
  CardsEnd();

  CardsBegin();
  CardBegin(cw);
  CardTitle("Alignment details");
  Gap(2);
  KeyValue("State", StateName(s.state));
  KeyValue("Fit condition", F("%d", s.cond));
  KeyValue("Yaw", F("%+.3f°", s.yaw_deg));
  KeyValue("Offset", F("%.3f, %.3f, %.3f m", s.t[0], s.t[1], s.t[2]));
  KeyValue("Median sighting error", s.med_deg >= 0 ? F("%.3f°", s.med_deg) : "None");
  KeyValue("Sightings in the fit", F("%d", s.nfit));
  KeyValue("Applied vs solved", F("%.2f cm", s.lag_cm));
  KeyValue("Pose timing", F("%.2f ms, %s", s.expo_ms, s.expo_learned ? "learned" : "learning"));
  KeyValue("Headset still", s.head_still == 2 ? "Yes, while its cameras see motion" : s.head_still ? "Yes" : "No");
  CardEnd();
  CardBegin(W - cw - gap);
  CardTitle("Session");
  Gap(2);
  KeyValue("Driver", m.have_extra && x.driver_version[0] ? x.driver_version : "Unknown");
  KeyValue("Dashboard", LHS_VERSION);
  KeyValue("Headset software", m.have_extra && x.module_version[0] ? x.module_version : "Unknown");
  KeyValue("Update source", m.prefs.repo);
  KeyValue("SteamVR headset", s.hmd[0] ? s.hmd : "None");
  Gap(8);
  bool live = m.have_status && !m.stale;
  if (Button(s.recording ? "Stop recording" : "Record session", s.recording ? kDanger : kNormal, live))
    a.Command(s.recording ? QLHS_CMD_RECORD_OFF : QLHS_CMD_RECORD_ON);
  ImGui::SameLine(0, S(8));
  if (Button("Open data folder")) a.OpenDataFolder();
  Gap(2);
  Wrapped(s.recording ? "Recording what the driver receives, for a bug report."
                      : "A recording saves what the driver receives to the data folder, for bug reports.",
          s.recording ? col::warn : col::faint, kSmall + 0.5f);
  CardEnd();
  CardsEnd();
}

void PageLog(Model &m, View &v, Actions &a) {
  Row r = TitleBegin("Log", Widths({"Copy all", "Open data folder"}));
  if (Button("Copy all")) {
    std::string all;
    for (const auto &l : m.log) all += l + "\n";
    a.Copy(all);
  }
  ImGui::SameLine(0, S(8));
  if (Button("Open data folder")) a.OpenDataFolder();
  TitleEnd(r);
  float W = ImGui::GetContentRegionAvail().x, H = std::max(S(240), ImGui::GetContentRegionAvail().y - S(4));
  ImVec2 o = ImGui::GetCursorScreenPos();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(o, ImVec2(o.x + W, o.y + H), ImGui::GetColorU32(IM_COL32(12, 14, 16, 255)), S(10));
  dl->AddRect(o, ImVec2(o.x + W, o.y + H), ImGui::GetColorU32(Alpha(col::line, 0.55f)), S(10), 0, S(1));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(16), S(12)));
  ImGui::BeginChild("logtext", ImVec2(W, H), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
  bool follow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - S(4);
  ImGui::PushFont(g_fonts.mono, kSmall);
  ImGui::PushStyleColor(ImGuiCol_Text, col::dim);
  if (m.log.empty()) {
    for (uint32_t i = m.st.nlog > 8 ? m.st.nlog - 8 : 0; i < m.st.nlog; i++) {
      char line[121];
      memcpy(line, m.st.log[i % 8], 120);
      line[120] = 0;
      ImGui::TextUnformatted(line);
    }
  } else {
    ImGuiListClipper clip;
    clip.Begin((int)m.log.size());
    while (clip.Step())
      for (int i = clip.DisplayStart; i < clip.DisplayEnd; i++) ImGui::TextUnformatted(m.log[i].c_str());
  }
  ImGui::PopStyleColor();
  ImGui::PopFont();
  if (follow) ImGui::SetScrollHereY(1.0f);
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

}  // namespace

bool Openhouse(const Model &m) {
  if (m.have_room && m.room.source == LHS_ROOM_OPENHOUSE) return true;
  for (const Device &d : m.devices)
    if (d.driver.rfind("openhouse", 0) == 0) return true;
  return false;
}

std::string FirmwareText(uint64_t v, const std::string &text) {
  if (!v && !text.empty() && isdigit((unsigned char)text[0])) v = strtoull(text.c_str(), nullptr, 10);
  if (!v) return "";
  if (v >= 1200000000ull && v < 4000000000ull) {
    const time_t s = (time_t)v;
    if (const tm *u = gmtime(&s)) return F("%04d-%02d-%02d", u->tm_year + 1900, u->tm_mon + 1, u->tm_mday);
  }
  return v < 1000000 ? F("%llu", (unsigned long long)v) : F("0x%llX", (unsigned long long)v);
}

std::string HardwareText(const std::string &s) {
  const size_t p = s.find("rev ");
  if (p == std::string::npos) return s.substr(0, 16);
  return s.substr(p + 4, s.find(' ', p + 4) - (p + 4)).substr(0, 16);
}

std::string TrackerRole(const std::string &type) {
  const std::string pre = "vive_tracker_";
  if (type.rfind(pre, 0) != 0 || type.size() == pre.size()) return "Tracker";
  std::string s = type.substr(pre.size());
  if (s == "handed" || s == "undefined") return "Tracker";
  std::replace(s.begin(), s.end(), '_', ' ');
  s[0] = (char)toupper((unsigned char)s[0]);
  return s + " tracker";
}

bool SameRepo(const std::string &a, const std::string &b) { return !_stricmp(a.c_str(), b.c_str()); }

bool ValidRepo(const char *s) {
  int slash = 0;
  if (!*s || *s == '/') return false;
  for (const char *p = s; *p; p++) {
    if (*p == '/') { slash++; if (!p[1]) return false; continue; }
    if (!isalnum((unsigned char)*p) && *p != '-' && *p != '_' && *p != '.') return false;
  }
  return slash == 1;
}

const room::Mesh *ShapeOf(const Model &m, const Device &d) {
  auto own = m.shapes.find(d.shape), headset = m.shapes.find("generic_hmd");
  if (own != m.shapes.end() && own->second) return own->second.get();
  if (d.kind == kDevHmd && headset != m.shapes.end() && headset->second) return headset->second.get();
  return room::Plain(d.kind == kDevHmd ? room::kPlainHeadset : d.kind == kDevStation ? room::kPlainStation : d.kind == kDevController ? room::kPlainController : room::kPlainTracker).get();
}

void Draw(Model &m, View &v, Actions &a) {
  ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::Begin("##root", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
  float sw = S(214), H = io.DisplaySize.y, W = io.DisplaySize.x;
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(sw, H), col::panel);
  dl->AddLine(ImVec2(sw - 0.5f, 0), ImVec2(sw - 0.5f, H), col::line);

  ImGui::SetCursorPos(ImVec2(S(14), S(22)));
  ImGui::BeginChild("nav", ImVec2(sw - S(28), H - S(44)), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground);
  Sidebar(m, v);
  ImGui::EndChild();

  ImGui::SetCursorPos(ImVec2(sw, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(32), S(26)));
  ImGui::BeginChild("page", ImVec2(W - sw, H), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground);
  ImGui::PopStyleVar();
  switch (v.page) {
    case kStations: PageStations(m, v, a); break;
    case kDevices: PageDevices(m, v, a); break;
    case kTracking: PageTracking(m, v, a); break;
    case kSettings: PageSettings(m, v, a); break;
    case kUpdates: PageUpdates(m, v, a); break;
    case kCameras: PageCameras(m, v, a); break;
    case kDiagnostics: PageDiagnostics(m, v, a); break;
    case kLog: PageLog(m, v, a); break;
    default: PageOverview(m, v, a);
  }
  Gap(4);
  ImGui::EndChild();
  ImGui::End();
}

}  // namespace lhs::ui
