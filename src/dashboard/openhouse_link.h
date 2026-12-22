// LighthouseSync dashboard: openhouse's own live state (github.com/YusufOzmen01/openhouse, include/lh/telemetry.hpp):
// newline-delimited JSON from its driver on 127.0.0.1, with each device's battery, signal and the base stations it
// sees, for the Devices page. It only listens, never sends a command, and connects only while asked to.
#pragma once
#include <stdint.h>

#include <string>

#include "model.h"

namespace lhs {

struct OpenhouseLink {
  OpenhouseInfo info;

  void Start();
  void Stop();
  // want: openhouse runs and its details are on screen. Connects, reads what's waiting, and lets go when not wanted
  void Poll(double now, bool want);

 private:
  void Close(double now, double retry);
  void Line(const std::string &line);

  uintptr_t s_ = ~(uintptr_t)0;
  bool connecting_ = false;
  double connect_at_ = 0, retry_at_ = 0, last_rx_ = 0, parsed_at_ = 0;
  std::string in_, state_;  // state_: the newest state line, not parsed yet
};

// a state line's JSON into info (openhouse_link_win.cpp; --selftest feeds it a sample too). False: not one
bool ParseOpenhouseState(const std::string &line, OpenhouseInfo &info);

}  // namespace lhs
