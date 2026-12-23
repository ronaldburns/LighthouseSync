// The Devices page's two sources of its own: OpenHouse's live status, and Windows' list of dongles.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cfgmgr32.h>

#include <algorithm>
#include <atomic>
#include <thread>

#include "../src/dashboard/openhouse_link.h"
#include "../src/dashboard/usb_dongles.h"
#include "support/test.h"

using namespace lhs;
using test::Check;

namespace {

const char kHello[] = R"({"host":"x","name":"openhouse","pid":1,"protocol":1,"type":"hello","version":"1.0.5"})" "\n";

std::string State(int battery) {
  return R"({"bases":[],"devices":[{"serial":"LHR-AAAA0001","state":"tracking","battery":)" + std::to_string(battery) +
         R"(,"connected":true,"enabled":true,"basesSeen":2,"coverage":[{"base":"LHB-1","frames":50,"sensors":9},{"base":"LHB-2","frames":50,"sensors":7}]},)"
         R"({"serial":"LHR-AAAA0002","state":"lost","battery":null,"connected":true,"enabled":false}],)"
         R"("receivers":[{"serial":"OHDG-AAAA0001/0","connected":"LHR-AAAA0001","kind":"openhouse","slot":0,"paired":true,"linked":true,"loss":0.3,"rssi":[-48,-51],"framesPerSec":240.0},)"
         R"({"serial":"OHDG-AAAA0001/1","connected":"","slot":1,"paired":false},{"serial":"AAAA000001","connected":"LHR-AAAA0002","kind":"watchman","linked":true}],)"
         R"("dongles":[{"serial":"OHDG-AAAA0001","board":1,"role":"main"}],"type":"state"})" "\n";
}

// OpenHouse's end of the connection, on a port of its own: this PC's real one is left alone
class Server {
 public:
  Server() {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int size = sizeof a;
    bind(listener_, (sockaddr *)&a, size);
    listen(listener_, 4);
    getsockname(listener_, (sockaddr *)&a, &size);
    SetEnvironmentVariableA("LH_TELEMETRY_PORT", std::to_string(ntohs(a.sin_port)).c_str());
  }
  ~Server() {
    Drop();
    closesocket(listener_);
    WSACleanup();
  }
  void Accept() { client_ = accept(listener_, nullptr, nullptr); }
  void Send(const std::string &s) { send(client_, s.data(), (int)s.size(), 0); }
  void Drop() {
    if (client_ != INVALID_SOCKET) closesocket(client_);
    client_ = INVALID_SOCKET;
  }

 private:
  SOCKET listener_, client_ = INVALID_SOCKET;
};

// The page's side. Its clock runs 20 times as fast, so waiting to connect again doesn't take long
class Page {
 public:
  OpenhouseLink link;
  Page() { link.Start(); }
  ~Page() { link.Stop(); }
  template <class F>
  bool Until(F done) {
    for (int i = 0; i < 500; i++, now_ += 0.1, Sleep(5)) {
      LARGE_INTEGER a, b, f;
      QueryPerformanceCounter(&a);
      link.Poll(now_, true);
      QueryPerformanceCounter(&b);
      QueryPerformanceFrequency(&f);
      slowest = std::max(slowest, (b.QuadPart - a.QuadPart) * 1000. / f.QuadPart);
      if (done()) return true;
    }
    return false;
  }
  void Close() { link.Poll(now_, false); }
  double slowest = 0;  // ms

 private:
  double now_ = 1000;
};

void LiveStatus() {
  Server server;
  Page page;
  const OpenhouseInfo &info = page.link.info;
  page.Close();
  Check(!info.connected, "nothing connects while the page is closed");

  std::string log;
  for (int i = 0; i < 500; i++) log += R"({"level":"INFO","serial":"","t":1,"text":"a \"type\":\"state\" line","type":"log"})" "\n";
  page.Until([n = 0]() mutable { return ++n > 2; });
  server.Accept();
  server.Send(kHello + log + State(82));
  if (!Check(page.Until([&] { return info.connected; }), "it connects, and finds the status behind 500 log lines")) return;
  Check(info.version == "1.0.5", "OpenHouse's version");
  if (!Check(info.devices.size() == 2 && info.links.size() == 3 && info.dongles.size() == 1, "two devices, three links and a dongle")) return;
  const auto &tracker = info.devices[0];
  Check(tracker.serial == "LHR-AAAA0001" && tracker.battery == 82 && tracker.bases_seen == 2 && tracker.sensors == 16, "a tracker's battery, base stations and sensors");
  Check(info.devices[1].battery == -1 && !info.devices[1].enabled, "one with an unknown battery, turned off");
  Check(info.links[0].dongle == "OHDG-AAAA0001" && info.links[0].slot == 0 && info.links[0].rssi[1] == -51, "which dongle and slot it uses, and the signal");
  Check(info.links[2].slot == -1 && info.links[2].paired, "one of Valve's dongles, which has no slots");
  Check(info.dongles[0].board == 1, "the dongle's board");

  server.Send(State(81));
  Check(page.Until([&] { return info.devices.size() == 2 && info.devices[0].battery == 81; }), "it follows changes");
  server.Send(R"({"type":"state","devices":[{"serial":")" + std::string(5000, 'A') + "\"}]}\n");
  Check(page.Until([&] { return info.devices.size() == 1 && info.devices[0].serial.size() == 64; }), "a name of 5,000 letters is cut");
  std::thread flood([&] { for (int i = 0; i < 30; i++) server.Send(std::string(100000, 'x')); });
  Check(page.Until([&] { return !info.connected; }), "3 MB without a line's end: it hangs up");
  flood.join();
  server.Drop();

  std::thread again([&] { server.Accept(); server.Send(kHello + State(80)); });
  Check(page.Until([&] { return info.connected; }), "...and connects again later");
  again.join();
  page.Close();
  Check(!info.connected && info.devices.empty(), "it hangs up as soon as the page is closed");
  Check(page.slowest < 100, "the window never waited for it (%.0f ms at most)", page.slowest);
}

OpenhouseInfo Parse(const std::string &line) {
  OpenhouseInfo info;
  ParseOpenhouseState(line, info);
  return info;
}

void Parsing() {
  for (const char *line : {"", "{", "[]", R"({"type":"state"})", R"({"type":"state","devices":5,"receivers":[1,null,{}]})", R"({"type":"state","devices":[{"serial":7,"battery":1e99}]})"}) {
    const OpenhouseInfo info = Parse(line);
    Check(info.devices.empty() && info.links.empty(), "nothing is made of %s", *line ? line : "an empty line");
  }
  const auto mixed = [](const char *setting) { return Parse(std::string(R"({"type":"state","settings":{"mixedLight":)") + setting + "}}").mixed; };
  Check(Parse(R"({"type":"state"})").mixed == -1 && mixed("3") == -1, "the setting for mixed base stations: not known");
  Check(mixed("true") == 1 && mixed(R"({"enabled":false})") == 0, "...on, and off");

  const OpenhouseInfo info = Parse(
      R"({"type":"state","receivers":[{"serial":"OHDG-1/0","slot":0,"radio":167772183},{"serial":"OHDG-1/1","slot":1,"radio":-5}],)"
      R"("dongles":[{"serial":"OHDG-2","role":"repeater","main":"OHDG-1","following":true,"state":2},{"serial":"OHDG-1","role":"main","repeaters":[{"serial":"OHDG-2","firmware":50}]}]})");
  Check(info.links.size() == 2 && info.links[0].radio == 0x0A000017 && !info.links[1].radio, "a tracker's radio version, and one that makes no sense");
  if (!Check(info.dongles.size() == 2, "a dongle and its repeater")) return;
  Check(info.dongles[0].repeater && info.dongles[0].main == "OHDG-1" && info.dongles[0].following && info.dongles[0].state == 2, "the repeater knows its dongle");
  Check(info.dongles[0].firmware == 50 && !info.dongles[1].firmware, "the dongle knows its repeater's firmware");
}

// Fills memory and gives it back, as a program does that has been running for a while, in blocks of the size Windows
// takes for its list. Its own code has tripped over what's left in them (fixed in 1.28.5; only shows where UTF-8 is the
// system's code page)
void UseMemory(wchar_t letter) {
  ULONG size = 0;
  CM_Get_Device_ID_List_SizeW(&size, L"USB", CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT);
  const size_t letters = size + 254;  // the room ReadUsbDongles gives it
  std::vector<wchar_t *> blocks;
  for (int i = 0; i < 40; i++) {
    blocks.push_back((wchar_t *)HeapAlloc(GetProcessHeap(), 0, letters * sizeof(wchar_t)));
    std::fill_n(blocks.back(), letters, letter);
  }
  for (wchar_t *b : blocks) HeapFree(GetProcessHeap(), 0, b);
}

void UsbDongles() {
  UsbDongle d;
  Check(ParseDongleId("USB\\VID_28DE&PID_2101\\AAAA000001", d) && d.serial == "AAAA000001" && !d.doorman, "one of Valve's dongles");
  Check(ParseDongleId("USB\\VID_6767&PID_0727\\ohdg-aaaa0001", d) && d.serial == "OHDG-AAAA0001" && d.doorman, "a Doorman dongle");
  for (const char *id : {"USB\\VID_28DE&PID_2101&MI_00\\9&AAAA0001&0&0000", "USB\\VID_28DE&PID_2101\\6&AAAA&0&3", "USB\\VID_1915&PID_C00A\\AAAA00000001",
                         "USB\\VID_28DE&PID_2102\\AAAA0001-LYB", ""})
    Check(!ParseDongleId(id, d), "not a dongle: %s", *id ? id : "an empty id");
  std::vector<UsbDongle> list;
  int failed = 0;
  const ULONGLONG start = GetTickCount64();
  for (int i = 0; i < 20; i++) {
    UseMemory(L'\u4e00');  // three bytes in UTF-8
    failed += !ReadUsbDongles(list);
  }
  Check(!failed, "Windows' list can be read (%d of 20 times it couldn't)", failed);
  const int took = (int)(GetTickCount64() - start) / 20;
  Check(took < 500, "...in %d ms", took);
}

}  // namespace

std::vector<test::Case> test::OpenhouseLinkTests() {
  return {{"devices/openhouse-status", LiveStatus}, {"devices/openhouse-parsing", Parsing}, {"devices/usb-dongles", UsbDongles}};
}
