#include "openhouse_link.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <utility>

#include "../driver/json.h"

namespace lhs {
namespace {

const SOCKET kNone = INVALID_SOCKET;
const size_t kMaxLine = 1 << 20;  // a state line is a few KB

std::string Str(const JVal &o, const char *k, size_t max = 64) {
  const JVal *v = o.get(k);
  return v && v->t == JVal::Str ? v->s.substr(0, max) : std::string();
}
double Num(const JVal &o, const char *k, double def = 0) {
  const JVal *v = o.get(k);
  return v ? v->num(def) : def;
}
int Int(const JVal &o, const char *k, int def = 0) {
  double d = Num(o, k, def);
  return d > -1e9 && d < 1e9 ? (int)d : def;  // also NaN
}
bool Flag(const JVal &o, const char *k) {
  const JVal *v = o.get(k);
  return v && v->t == JVal::Bool && v->b;
}

// an array's objects, at most max of them
template <class F>
void Each(const JVal &o, const char *k, size_t max, F f) {
  const JVal *v = o.get(k);
  if (!v || v->t != JVal::Arr) return;
  for (size_t i = 0; i < v->a.size() && i < max; i++)
    if (v->a[i].t == JVal::Obj) f(v->a[i]);
}

int Port() {  // as openhouse reads it
  char b[16] = "";
  DWORD n = GetEnvironmentVariableA("LH_TELEMETRY_PORT", b, sizeof b);
  int p = n && n < sizeof b ? atoi(b) : 36840;
  return p > 0 && p < 65536 ? p : 0;
}

}  // namespace

bool ParseOpenhouseState(const std::string &line, OpenhouseInfo &info) {
  JVal v;
  if (!JParse(line, v) || v.t != JVal::Obj || Str(v, "type") != "state") return false;
  info.devices.clear();
  info.links.clear();
  info.dongles.clear();
  info.mixed = -1;
  if (const JVal *s = v.get("settings"); s && s->t == JVal::Obj)
    if (const JVal *x = s->get("mixedLight")) {  // on or off, or an object that says so
      if (x->t == JVal::Obj) x = x->get("enabled");
      if (x && x->t == JVal::Bool) info.mixed = x->b;
    }
  Each(v, "devices", 64, [&](const JVal &d) {
    OpenhouseDevice o;
    o.serial = Str(d, "serial");
    o.state = Str(d, "state");
    o.battery = Int(d, "battery", -1);  // null while it isn't known
    o.charging = Flag(d, "charging");
    o.connected = Flag(d, "connected");
    if (const JVal *e = d.get("enabled"); e && e->t == JVal::Bool) o.enabled = e->b;
    o.bases_seen = Int(d, "basesSeen");
    Each(d, "coverage", 32, [&](const JVal &c) {
      if (Int(c, "frames") > 0) o.sensors += Int(c, "sensors");
    });
    if (!o.serial.empty()) info.devices.push_back(std::move(o));
  });
  Each(v, "receivers", 64, [&](const JVal &r) {
    OpenhouseLinkInfo o;
    std::string serial = Str(r, "serial");
    size_t slash = serial.find('/');
    o.dongle = serial.substr(0, slash);
    o.device = Str(r, "connected");
    o.slot = Int(r, "slot", -1);
    o.linked = Flag(r, "linked");
    const JVal *paired = r.get("paired");
    o.paired = o.slot < 0 ? !o.device.empty() : paired && paired->t == JVal::Bool && paired->b;
    o.loss = (float)Num(r, "loss", -1);
    o.rate = (float)Num(r, "framesPerSec");
    if (const JVal *e = r.get("rssi")) {
      auto n = e->nums();
      if (n.size() >= 2) o.rssi[0] = (int)std::clamp(n[0], -200., 100.), o.rssi[1] = (int)std::clamp(n[1], -200., 100.);
    }
    o.firmware = Int(r, "firmware");
    if (const double w = Num(r, "radio"); w > 0 && w < 4294967296.0) o.radio = (uint32_t)w;
    o.firmware_old = Flag(r, "firmwareOld");
    o.radio_old = Flag(r, "radioOld");
    o.radio_incompatible = Flag(r, "radioIncompatible");
    if (!o.dongle.empty()) info.links.push_back(std::move(o));
  });
  std::vector<std::pair<std::string, int>> repeaters;  // the main dongles know theirs' firmware
  Each(v, "dongles", 16, [&](const JVal &d) {
    Each(d, "repeaters", 8, [&](const JVal &x) { repeaters.push_back({Str(x, "serial"), Int(x, "firmware")}); });
    OpenhouseDongle o;
    o.serial = Str(d, "serial");
    o.board = Int(d, "board", -1);
    o.repeater = Str(d, "role") == "repeater";
    o.main = Str(d, "main");
    o.following = Flag(d, "following");
    o.state = Int(d, "state", -1);
    if (!o.serial.empty()) info.dongles.push_back(std::move(o));
  });
  for (auto &o : info.dongles)
    for (const auto &x : repeaters)
      if (o.repeater && x.first == o.serial) o.firmware = x.second;
  return true;
}

void OpenhouseLink::Start() {
  WSADATA w;
  WSAStartup(MAKEWORD(2, 2), &w);
}

void OpenhouseLink::Stop() {
  Close(0, 0);
  WSACleanup();
}

void OpenhouseLink::Close(double now, double retry) {
  if ((SOCKET)s_ != kNone) closesocket((SOCKET)s_);
  s_ = (uintptr_t)kNone;
  connecting_ = false;
  in_.clear();
  state_.clear();
  info = OpenhouseInfo();
  retry_at_ = now + retry;
}

void OpenhouseLink::Line(const std::string &line) {
  // its log lines come on the same connection, and the last few hundred at the start: not shown here
  if (line.find("\"type\":\"state\"") != std::string::npos) state_ = line;
  else if (line.find("\"type\":\"hello\"") != std::string::npos) {
    JVal v;
    if (JParse(line, v) && Str(v, "name") == "openhouse") info.version = Str(v, "version", 32);
  }
}

void OpenhouseLink::Poll(double now, bool want) {
  if (!want) {
    if ((SOCKET)s_ != kNone) Close(now, 0);
    return;
  }
  if ((SOCKET)s_ == kNone) {
    if (now < retry_at_) return;
    const int port = Port();
    SOCKET s = port ? socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) : kNone;
    if (s == kNone) {
      retry_at_ = now + 60;
      return;
    }
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    s_ = (uintptr_t)s;
    if (connect(s, (sockaddr *)&a, sizeof a) && WSAGetLastError() != WSAEWOULDBLOCK) {
      Close(now, 5);
      return;
    }
    connecting_ = true;
    connect_at_ = last_rx_ = now;
  }
  SOCKET s = (SOCKET)s_;
  if (connecting_) {
    fd_set w, e;
    FD_ZERO(&w); FD_ZERO(&e);
    FD_SET(s, &w); FD_SET(s, &e);
    timeval zero{};
    int n = select(0, nullptr, &w, &e, &zero);
    if (n < 0 || FD_ISSET(s, &e) || (n == 0 && now - connect_at_ > 5)) {
      Close(now, 5);
      return;
    }
    if (n == 0) return;
    connecting_ = false;
  }
  char b[16384];
  for (int i = 0; i < 64; i++) {  // 1 MB a pass at most
    int n = recv(s, b, sizeof b, 0);
    if (n > 0) {
      in_.append(b, (size_t)n);
      last_rx_ = now;
      continue;
    }
    if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
      Close(now, 5);
      return;
    }
    break;
  }
  size_t at = 0;
  for (size_t nl; (nl = in_.find('\n', at)) != std::string::npos; at = nl + 1) Line(in_.substr(at, nl - at));
  in_.erase(0, at);
  if (in_.size() > kMaxLine || now - last_rx_ > 10) {  // not openhouse, or it hangs
    Close(now, 10);
    return;
  }
  // it sends 20 states a second: the newest, a few times a second
  if (!state_.empty() && !info.version.empty() && now - parsed_at_ >= 0.25) {
    parsed_at_ = now;
    if (ParseOpenhouseState(state_, info)) info.connected = true;
    state_.clear();
  }
}

}  // namespace lhs
