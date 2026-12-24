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
  // the wide version: the other one also converts whatever is in memory behind the list, and with UTF-8 as the system's
  // code page that can take more room than there is, however much there is
  std::vector<wchar_t> b;
  CONFIGRET r = CR_BUFFER_SMALL;
  for (int i = 0; i < 4 && r == CR_BUFFER_SMALL; i++) {  // something may be plugged in between the two calls
    ULONG n = 0;
    if (CM_Get_Device_ID_List_SizeW(&n, L"USB", flags) != CR_SUCCESS) return false;
    b.assign((size_t)n + 256, 0);
    r = CM_Get_Device_ID_ListW(L"USB", b.data(), (ULONG)b.size() - 2, flags);
  }
  if (r != CR_SUCCESS) return false;
  for (const wchar_t *p = b.data(); *p; p += wcslen(p) + 1) {
    std::string id;
    for (const wchar_t *c = p; *c; c++) id += *c < 128 ? (char)*c : '?';  // a dongle's is plain letters and digits
    UsbDongle d;
    if (ParseDongleId(id, d) && out.size() < 32) out.push_back(d);
  }
  std::sort(out.begin(), out.end(), [](const UsbDongle &x, const UsbDongle &y) { return x.serial < y.serial; });
  return true;
}

}  // namespace lhs
