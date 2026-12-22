#include "usb_dongles.h"

#include <windows.h>

#include <cfgmgr32.h>

#include <algorithm>
#include <cctype>

#pragma comment(lib, "cfgmgr32.lib")

namespace lhs {

bool ParseDongleId(const std::string &id, UsbDongle &d) {
  std::string u = id;
  std::transform(u.begin(), u.end(), u.begin(), [](unsigned char c) { return (char)toupper(c); });
  struct Kind { const char *prefix; bool doorman; };
  static const Kind kinds[] = {{"USB\\VID_28DE&PID_2101\\", false},  // Valve's, and Tundra's
                               {"USB\\VID_28DE&PID_2102\\", false},  // an Index's own radios
                               {"USB\\VID_6767&PID_0727\\", true}};
  for (const Kind &k : kinds) {
    if (u.rfind(k.prefix, 0) != 0) continue;
    std::string s = u.substr(strlen(k.prefix));
    if (s.empty() || s.size() > 64 || s.find_first_of("&\\") != std::string::npos) return false;  // no serial of its own
    if (s.size() > 4 && s[s.size() - 4] == '-' && s.back() == 'B') return false;  // the radio an Index uses for Bluetooth
    d.serial = s;
    d.doorman = k.doorman;
    return true;
  }
  return false;
}

bool ReadUsbDongles(std::vector<UsbDongle> &out) {
  out.clear();
  const ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
  std::vector<char> b;
  CONFIGRET r = CR_BUFFER_SMALL;
  for (int i = 0; i < 4 && r == CR_BUFFER_SMALL; i++) {  // something may be plugged in between the two calls
    ULONG n = 0;
    if (CM_Get_Device_ID_List_SizeA(&n, "USB", flags) != CR_SUCCESS) return false;
    b.assign((size_t)n + 256, 0);
    r = CM_Get_Device_ID_ListA("USB", b.data(), (ULONG)b.size() - 2, flags);
  }
  if (r != CR_SUCCESS) return false;
  for (const char *p = b.data(); *p; p += strlen(p) + 1) {
    UsbDongle d;
    if (ParseDongleId(p, d) && out.size() < 32) out.push_back(d);
  }
  std::sort(out.begin(), out.end(), [](const UsbDongle &x, const UsbDongle &y) { return x.serial < y.serial; });
  return true;
}

}  // namespace lhs
