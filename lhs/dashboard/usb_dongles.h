// The lighthouse dongles plugged into this PC, used or not. SteamVR only names a dongle once a device talks through it.
#pragma once
#include <string>
#include <vector>

#include "model.h"

namespace lhs {

// A USB device's instance id as a dongle: "USB\\VID_28DE&PID_2101\\67E7..." (Valve's) or "USB\\VID_6767&PID_0727\\OHDG-..."
// (openhouse's Doorman). False for anything else
bool ParseDongleId(const std::string &id, UsbDongle &d);

// From Windows' list of devices. The dongles themselves are never opened or asked: they can hang when several programs
// do (YusufOzmen01/openhouse#149). False if the list can't be read
bool ReadUsbDongles(std::vector<UsbDongle> &out);

}  // namespace lhs
