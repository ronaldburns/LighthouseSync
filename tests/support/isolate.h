// Put in front of every C++ source file of the tests (cl /FI), so the app's own code runs unchanged but can't touch
// anything real, even with SteamVR, OpenHouse and the dashboard running next to it:
//  - shared memory and mutexes get names of this process, which also lets tests run side by side
//  - %LOCALAPPDATA% is the test's own folder
//  - the driver's code can't open a network connection (TEST_NO_NETWORK), so it never finds a real headset
#pragma once
#ifdef __cplusplus
#include <winsock2.h>
#include <windows.h>
#include <shlobj.h>

#include <string>

#include "../../src/common/lhs_dots.h"
#include "../../src/common/lhs_fork.h"
#include "../../src/common/lhs_room.h"
#include "../../src/common/openhouse_room.h"
#include "../../src/common/qlhs_status.h"
#include "test.h"

namespace test {
template <int N>
const wchar_t *Name(const wchar_t *what) {
  static const std::wstring name = L"Local\\LighthouseSyncTest-" + std::to_wstring(GetCurrentProcessId()) + L"-" + what;
  return name.c_str();
}
inline const char *RoomName() {
  static const std::string name = "Local\\LighthouseSyncTest-" + std::to_string(GetCurrentProcessId()) + "-openhouse";
  return name.c_str();
}
inline HRESULT Folder(PWSTR *out) {
  const std::wstring dir(Dir().begin(), Dir().end());
  *out = (PWSTR)CoTaskMemAlloc((dir.size() + 1) * sizeof(wchar_t));
  if (!*out) return E_OUTOFMEMORY;
  wcscpy_s(*out, dir.size() + 1, dir.c_str());
  return S_OK;
}
}  // namespace test

#undef QLHS_SHM_NAME
#undef QLHS_OVERLAY_MUTEX
#undef LHS_SHM_NAME
#undef LHS_DOTS_NAME
#undef LHS_ROOM_NAME
#undef OPENHOUSE_ROOM_WIN32_NAME
#define QLHS_SHM_NAME test::Name<0>(L"status")
#define QLHS_OVERLAY_MUTEX test::Name<1>(L"dashboard")
#define LHS_SHM_NAME test::Name<2>(L"extra")
#define LHS_DOTS_NAME test::Name<3>(L"dots")
#define LHS_ROOM_NAME test::Name<4>(L"room")
#define OPENHOUSE_ROOM_WIN32_NAME test::RoomName()

#define SHGetKnownFolderPath(id, flags, token, out) test::Folder(out)

#ifdef TEST_NO_NETWORK
#define socket(family, type, protocol) INVALID_SOCKET
#endif
#endif
