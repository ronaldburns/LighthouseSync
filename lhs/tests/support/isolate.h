// Put in front of every C++ source file of the tests (cl /FI), so the app's own code runs unchanged but can't touch
// anything real, even with SteamVR, OpenHouse and the dashboard running next to it:
//  - shared memory and mutexes get names of this process, which also lets tests run side by side
//  - each test has a data folder of its own, and only looks for headsets on this PC itself
#pragma once
#ifdef __cplusplus
#include <winsock2.h>
#include <windows.h>

#include <string>

#include "lhs/common/lhs_dots.h"
#include "lhs/common/lhs_fork.h"
#include "lhs/common/lhs_room.h"
#include "lhs/common/qlhs_status.h"
#include "test.h"

namespace test {
template <int N>
const wchar_t *Name(const wchar_t *what) {
  static const std::wstring name = L"Local\\LighthouseSyncTest-" + std::to_wstring(GetCurrentProcessId()) + L"-" + what;
  return name.c_str();
}
inline const char *RoomName() {
  static const std::string name = "LighthouseSyncTest-" + std::to_string(GetCurrentProcessId()) + "-openhouse";
  return name.c_str();
}
}  // namespace test

#undef QLHS_SHM_NAME
#undef QLHS_OVERLAY_MUTEX
#undef LHS_SHM_NAME
#undef LHS_DOTS_NAME
#undef LHS_ROOM_NAME
#define QLHS_SHM_NAME test::Name<0>(L"status")
#define QLHS_OVERLAY_MUTEX test::Name<1>(L"dashboard")
#define LHS_SHM_NAME test::Name<2>(L"extra")
#define LHS_DOTS_NAME test::Name<3>(L"dots")
#define LHS_ROOM_NAME test::Name<4>(L"room")
#define LHS_OPENHOUSE_ROOM test::RoomName()
#endif
