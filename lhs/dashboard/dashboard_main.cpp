// QuestLHSync.exe: LighthouseSync's dashboard, a desktop window and a SteamVR dashboard page. The driver starts it
// each session by upstream's file name and it exits with SteamVR; started by hand while SteamVR isn't running it's a
// plain window (updates, base stations) that closes like any other.
// The pages are ui.cpp's, drawn by Dear ImGui and the graphics card (gpu.h): one ImGui context for the window and one for
// the SteamVR page, sharing the fonts. The Steam Frame's panel draws its own page; panel_link.h only hears its updater.
//   QuestLHSync.exe --preview <dir> [locked|acquiring|searching|stale|copied|headset|openhouse|crowd|plain] [width height scale]   sample pages
//   QuestLHSync.exe --icon <file.png> [size]                     the icon (lhs/make_icon.py makes lhs/icon.ico)
//   QuestLHSync.exe --selftest <file.txt>     checks what it can without showing anything or touching SteamVR
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#undef small  // rpcndr.h (via windows.h): "#define small char"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <openvr.h>

#include "../common/json.h"
#include "ble.h"
#include "gpu.h"
#include "icon.h"
#include "imgui.h"
#include "openhouse_link.h"
#include "usb_dongles.h"
#include "panel_link.h"
#include "preview.h"
#include "steamvr_models.h"
#include "swr.h"
#include "theme.h"
#include "ui.h"
#include "updater.h"

using namespace lhs;

namespace {

const int kVrW = 1600, kVrH = 1000;  // the SteamVR page, in pixels
const float kVrScale = 1.45f;        // its interface size at 100%
const wchar_t *kClass = L"LighthouseSyncWindow";
const UINT WM_APP_SHOW = WM_APP + 1;  // another start while this one runs: show the window

double Now() {
  static LARGE_INTEGER f = [] {
    LARGE_INTEGER v;
    QueryPerformanceFrequency(&v);
    return v;
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart / (double)f.QuadPart;
}

std::wstring Wide(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
  return w;
}

std::string Utf8(const std::wstring &w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  if (n) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

bool ServerUp() {  // vrserver.exe is running
  static HANDLE server = nullptr;  // looking for it takes 10 ms, so once it's found this tells when it ends
  if (server && WaitForSingleObject(server, 0) == WAIT_TIMEOUT) return true;
  if (server) CloseHandle(server), server = nullptr;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return true;
  PROCESSENTRY32W pe{sizeof pe};
  bool up = false;
  for (BOOL ok = Process32FirstW(snap, &pe); ok && !up; ok = Process32NextW(snap, &pe))
    if (!_wcsicmp(pe.szExeFile, L"vrserver.exe")) up = true, server = OpenProcess(SYNCHRONIZE, FALSE, pe.th32ProcessID);
  CloseHandle(snap);
  return up;
}

std::wstring ExeDir() {
  wchar_t b[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH);
  std::wstring p(b, n);
  return p.substr(0, p.find_last_of(L"\\/"));
}

// where driver.vrdrivermanifest is: two up from bin\win64, where the driver starts us
std::wstring DriverRoot() {
  std::wstring d = ExeDir();
  for (int i = 0; i < 2; i++) d = d.substr(0, d.find_last_of(L"\\/"));
  return GetFileAttributesW((d + L"\\driver.vrdrivermanifest").c_str()) != INVALID_FILE_ATTRIBUTES ? d : ExeDir();
}

// QuestLHSync: the dashboard's own files and downloads, where they've been since the first version. LHSync: the driver's
// (platform::DataDir): its log, settings, recordings and what it learned
std::wstring DataDir(const wchar_t *name) {
  wchar_t b[MAX_PATH * 2];
  DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, _countof(b));
  std::wstring d = (n ? std::wstring(b, n) : ExeDir()) + L"\\" + name;
  CreateDirectoryW(d.c_str(), nullptr);
  return d;
}

// ---------------------------------------------------------------- the driver's shared memory

template <class T>
struct Mapped {
  const wchar_t *name;
  T *p = nullptr;
  HANDLE h = nullptr;
  explicit Mapped(const wchar_t *n) : name(n) {}
  bool Open() {
    if (p) return true;
    h = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!h) return false;
    p = (T *)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(T));
    if (!p) {
      CloseHandle(h);
      h = nullptr;
    }
    return p != nullptr;
  }
  // a consistent copy, under the seqlock
  bool Read(T &out) {
    if (!Open()) return false;
    for (int i = 0; i < 100; i++) {
      int32_t s = p->seq;
      if (s & 1) {
        Sleep(0);
        continue;
      }
      MemoryBarrier();
      memcpy(&out, (const void *)p, sizeof out);
      MemoryBarrier();
      if (p->seq == s) return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------- the driver's log, its end

struct LogTail {
  std::wstring path;
  uint64_t size = ~0ull;
  FILETIME written{};

  void Poll(std::vector<std::string> &lines) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return;
    uint64_t sz = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    if (sz == size && !CompareFileTime(&a.ftLastWriteTime, &written)) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    uint64_t from = sz > (1u << 17) ? sz - (1u << 17) : 0;
    LARGE_INTEGER off;
    off.QuadPart = (LONGLONG)from;
    SetFilePointerEx(f, off, nullptr, FILE_BEGIN);
    std::string buf((size_t)(sz - from), '\0');
    DWORD got = 0;
    if (!buf.empty()) ReadFile(f, buf.data(), (DWORD)buf.size(), &got, nullptr);
    CloseHandle(f);
    buf.resize(got);
    size = sz;
    written = a.ftLastWriteTime;
    lines.clear();
    size_t at = 0;
    if (from) at = buf.find('\n') == std::string::npos ? buf.size() : buf.find('\n') + 1;  // a cut line
    while (at < buf.size()) {
      size_t e = buf.find('\n', at);
      if (e == std::string::npos) e = buf.size();
      std::string l = buf.substr(at, e - at);
      while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
      if (!l.empty()) lines.push_back(std::move(l));
      at = e + 1;
    }
    if (lines.size() > 1000) lines.erase(lines.begin(), lines.end() - 1000);
  }
};

// ---------------------------------------------------------------- dashboard.json

std::string Esc(const std::string &s) {
  std::string o;
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += (char)c;
    else if (c < 0x20) o += ui::F("\\u%04x", c);
    else o += (char)c;
  }
  return o;
}

void LoadPrefs(const std::wstring &path, Prefs &p) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return;
  std::stringstream ss;
  ss << f.rdbuf();
  JVal v;
  if (!JParse(ss.str(), v) || v.t != JVal::Obj) return;
  auto flag = [&](const char *k, bool &out) {
    if (const JVal *e = v.get(k); e && e->t == JVal::Bool) out = e->b;
  };
  flag("open_window", p.open_window);
  flag("developer", p.developer);
  flag("auto_check", p.auto_check);
  flag("wake_stations", p.wake_stations);
  if (const JVal *e = v.get("ui_scale"); e && e->t == JVal::Num) p.ui_scale = std::clamp((float)e->n, 0.75f, 2.f);
  if (const JVal *e = v.get("on_quit"); e && e->t == JVal::Num) p.on_quit = std::clamp((int)e->n, 0, 2);
  // The source chosen in a build from the same repository. Installing another fork's build is a newer choice: it follows
  // that fork. ("repo", which versions up to 1.28.2 saved whether anyone had changed it or not, isn't read for the same reason)
  auto str = [&](const char *k) { const JVal *e = v.get(k); return e && e->t == JVal::Str ? e->s : std::string(); };
  if (std::string s = str("update_source"); ui::ValidRepo(s.c_str()) && ui::SameRepo(str("update_source_from"), LHS_REPO)) p.repo = s;
  if (const JVal *e = v.get("known_stations"); e && e->t == JVal::Arr)
    for (const JVal &s : e->a)
      if (s.t == JVal::Str && !s.s.empty() && s.s.size() < 32) p.known_stations.push_back(s.s);
}

void SavePrefs(const std::wstring &path, const Prefs &p) {
  std::string o = "{\n";
  o += ui::F("  \"ui_scale\": %.2f,\n", p.ui_scale);
  o += ui::F("  \"open_window\": %s,\n", p.open_window ? "true" : "false");
  o += ui::F("  \"developer\": %s,\n", p.developer ? "true" : "false");
  o += ui::F("  \"auto_check\": %s,\n", p.auto_check ? "true" : "false");
  if (!ui::SameRepo(p.repo, LHS_REPO))
    o += "  \"update_source\": \"" + Esc(p.repo) + "\",\n  \"update_source_from\": \"" + Esc(LHS_REPO) + "\",\n";
  o += ui::F("  \"wake_stations\": %s,\n", p.wake_stations ? "true" : "false");
  o += ui::F("  \"on_quit\": %d,\n", p.on_quit);
  o += "  \"known_stations\": [";
  for (size_t i = 0; i < p.known_stations.size(); i++) o += (i ? ", \"" : "\"") + Esc(p.known_stations[i]) + "\"";
  o += "]\n}\n";
  std::wstring tmp = path + L".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << o;
    if (!f) return;
  }
  MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// ---------------------------------------------------------------- clipboard

HWND g_hwnd;

std::string GetClipboard() {
  std::string out;
  if (!OpenClipboard(g_hwnd)) return out;
  if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
    if (const wchar_t *w = (const wchar_t *)GlobalLock(h)) {
      out = Utf8(w);
      GlobalUnlock(h);
    }
  }
  CloseClipboard();
  return out;
}

void SetClipboard(const std::string &s) {
  std::wstring w = Wide(s);
  if (!OpenClipboard(g_hwnd)) return;
  EmptyClipboard();
  if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t))) {
    memcpy(GlobalLock(g), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(g);
    if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
  }
  CloseClipboard();
}

const char *ImGuiGetClipboard(ImGuiContext *) {
  static std::string buf;
  buf = GetClipboard();
  return buf.c_str();
}

void ImGuiSetClipboard(ImGuiContext *, const char *text) { SetClipboard(text ? text : ""); }

// ---------------------------------------------------------------- keys

ImGuiKey KeyOf(WPARAM vk) {
  switch (vk) {
    case VK_TAB: return ImGuiKey_Tab;
    case VK_LEFT: return ImGuiKey_LeftArrow;
    case VK_RIGHT: return ImGuiKey_RightArrow;
    case VK_UP: return ImGuiKey_UpArrow;
    case VK_DOWN: return ImGuiKey_DownArrow;
    case VK_PRIOR: return ImGuiKey_PageUp;
    case VK_NEXT: return ImGuiKey_PageDown;
    case VK_HOME: return ImGuiKey_Home;
    case VK_END: return ImGuiKey_End;
    case VK_INSERT: return ImGuiKey_Insert;
    case VK_DELETE: return ImGuiKey_Delete;
    case VK_BACK: return ImGuiKey_Backspace;
    case VK_SPACE: return ImGuiKey_Space;
    case VK_RETURN: return ImGuiKey_Enter;
    case VK_ESCAPE: return ImGuiKey_Escape;
    case 'A': return ImGuiKey_A;
    case 'C': return ImGuiKey_C;
    case 'V': return ImGuiKey_V;
    case 'X': return ImGuiKey_X;
    case 'Y': return ImGuiKey_Y;
    case 'Z': return ImGuiKey_Z;
    default: return ImGuiKey_None;
  }
}

// ---------------------------------------------------------------- SteamVR

struct VrPage {
  vr::VROverlayHandle_t main = vr::k_ulOverlayHandleInvalid, thumb = vr::k_ulOverlayHandleInvalid;
  // two of them in turn, so that SteamVR never shows one that's being drawn
  Com<ID3D11Texture2D> tex[2];
  Com<ID3D11RenderTargetView> to[2];
  int flip = 0;

  bool Start(swr::Image &icon) {
    if (vr::VROverlay()->CreateDashboardOverlay("lighthousesync.dashboard", LHS_NAME, &main, &thumb) !=
        vr::VROverlayError_None)
      return false;
    vr::VROverlay()->SetOverlayWidthInMeters(main, 2.4f);
    vr::VROverlay()->SetOverlayInputMethod(main, vr::VROverlayInputMethod_Mouse);
    vr::VROverlay()->SetOverlayFlag(main, vr::VROverlayFlags_SendVRSmoothScrollEvents, true);
    vr::HmdVector2_t scale{(float)kVrW, (float)kVrH};
    vr::VROverlay()->SetOverlayMouseScale(main, &scale);
    vr::VROverlay()->SetOverlayRaw(thumb, icon.px.data(), icon.w, icon.h, 4);
    return true;
  }

  // the graphics card the headset is on: SteamVR only takes a page from there
  static Com<IDXGIAdapter> Adapter() {
    int32_t n = -1;
    vr::VRSystem()->GetDXGIOutputInfo(&n);
    Com<IDXGIFactory1> all;
    Com<IDXGIAdapter> a;
    if (n >= 0 && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&all)))) all->EnumAdapters(n, &a);
    return a;
  }

  // where the next page is drawn
  ID3D11RenderTargetView *Next(const Gpu &gpu) {
    flip ^= 1;
    if (!to[flip]) {
      D3D11_TEXTURE2D_DESC d{};
      d.Width = kVrW;
      d.Height = kVrH;
      d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
      d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
      if (SUCCEEDED(gpu.Device()->CreateTexture2D(&d, nullptr, tex[flip].ReleaseAndGetAddressOf())))
        gpu.Device()->CreateRenderTargetView(tex[flip].Get(), nullptr, &to[flip]);
    }
    return to[flip].Get();
  }

  void Show(const Gpu &gpu) {
    if (!to[flip]) return;
    gpu.Context()->Flush();
    vr::Texture_t vt{tex[flip].Get(), vr::TextureType_DirectX, vr::ColorSpace_Gamma};
    vr::VROverlay()->SetOverlayTexture(main, &vt);
  }

  void Drop() {  // before its graphics card goes
    for (auto &t : to) t.Reset();
    for (auto &t : tex) t.Reset();
  }

  void Release() {  // after VR_Shutdown, which takes the overlays with it
    Drop();
    main = thumb = vr::k_ulOverlayHandleInvalid;
  }
};

std::string Prop(vr::TrackedDeviceIndex_t i, vr::ETrackedDeviceProperty p) {
  char b[256] = "";
  vr::VRSystem()->GetStringTrackedDeviceProperty(i, p, b, sizeof b);
  return b;
}

// ---------------------------------------------------------------- the app

struct App : Actions {
  Model m;
  ui::View desk_view, vr_view;
  ImFontAtlas *atlas = nullptr;
  ImGuiContext *desk_ctx = nullptr, *vr_ctx = nullptr;
  float desk_applied = 0, vr_applied = 0;  // the scale each context's style was made for
  swr::Image icon;
  Gpu gpu;
  Screen screen;             // the window's
  int desk_w = 0, desk_h = 0;
  double gpu_retry = 0;
  HWND hwnd = nullptr;
  float dpi = 1;
  bool managed = false;  // started while SteamVR runs: lives as long as it, and closing only hides the window
  bool quit = false, mouse_in = false;
  ImGuiMouseCursor cursor = ImGuiMouseCursor_Arrow;
  double desk_input = -1, vr_input = -1, vr_scrolled = -1, desk_drawn = -1, vr_drawn = -1;

  Mapped<QlhsStatus> shm{QLHS_SHM_NAME};
  Mapped<LhsExtra> xshm{LHS_SHM_NAME};
  Mapped<LhsDots> dshm{LHS_DOTS_NAME};
  Mapped<LhsRoom> rshm{LHS_ROOM_NAME};
  double rlast_upd = -1, rchanged_at = 0;
  int64_t dots_read = -1;  // spots taken from dshm so far, -1: none yet
  double last_upd = -1, changed_at = 0, xlast_upd = -1, xchanged_at = 0;
  std::deque<std::pair<std::string, std::string>> requests;  // setting changes waiting for the driver
  std::string req_key;  // the one it's handling
  int32_t req_seq = 0;
  double req_at = 0;

  bool server_up = false, vr_up = false;
  SteamVrModels models;
  double vr_retry = 0, devices_at = -1, server_at = -1;
  bool devices_refresh = true;
  struct Cached {
    int cls = -1;
    double details_at = -1;
    Device d;  // all but its pose
  } cache[vr::k_unMaxTrackedDeviceCount];
  double tracks_at = -1, tracks_sec = -1;
  VrPage page;
  std::string kb_key;  // the setting the SteamVR keyboard is open for

  LogTail log;
  std::wstring data_dir, driver_dir, prefs_path;
  double log_at = -1, check_at = 0;
  bool woke = false;

  PanelLink link;  // the Steam Frame's panel: its updater, for the Updates page
  double usb_at = -1;  // when the dongles plugged in were read
  OpenhouseLink oh;  // openhouse's own details, for the Devices page

  // ---- Actions
  void Command(int cmd) override {
    if (!shm.p) return;
    shm.p->cmd = cmd;
    MemoryBarrier();
    InterlockedIncrement((volatile LONG *)&shm.p->cmd_seq);
  }

  void SetSetting(const char *key, const std::string &value) override {
    if (!m.have_extra || m.stale) {
      Ack(key, "The driver isn't running, so it can't be saved now.");
      return;
    }
    requests.emplace_back(key, value);
  }

  void PrefsChanged() override {
    SavePrefs(prefs_path, m.prefs);
    desk_applied = vr_applied = 0;  // the interface size may have changed
  }

  void Power(const std::string &name, int cmd) override { ble::Power(name, cmd); }
  void Scan() override { ble::Scan(); }
  void CheckUpdates() override { upd::Check(m.prefs.repo); }
  void InstallUpdate() override { upd::Install(); }
  void HeadsetCheck() override { link.Check(); }
  void HeadsetInstall() override { link.Install(); }

  void OpenDataFolder() override {
    ShellExecuteW(nullptr, L"open", driver_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }

  void OpenUrl(const std::string &url) override {
    if (url.rfind("https://", 0) == 0) ShellExecuteW(nullptr, L"open", Wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  }

  void Copy(const std::string &text) override { SetClipboard(text); }

  void EditText(const char *key, const std::string &title, const std::string &value) override {
    if (!vr_up) return;
    kb_key = key;
    vr::VROverlay()->ShowKeyboardForOverlay(page.main, vr::k_EGamepadTextInputModeNormal,
                                            vr::k_EGamepadTextInputLineModeSingleLine,
                                            vr::KeyboardFlag_Minimal | vr::KeyboardFlag_Modal, title.c_str(), 255,
                                            value.c_str(), 0);
  }

  void Ack(const std::string &key, const std::string &text) {
    m.ack_key = key;
    m.ack_text = text;
    m.ack_at = m.now;
  }

  // the SteamVR keyboard's answer
  void KeyboardText(const std::string &key, std::string text) {
    while (!text.empty() && text.back() == ' ') text.pop_back();
    while (!text.empty() && text[0] == ' ') text.erase(0, 1);
    if (key == "repo") {
      if (!ui::ValidRepo(text.c_str())) {
        Ack(key, "That isn't owner/name, like " LHS_REPO ".");
        return;
      }
      m.prefs.repo = text;
      PrefsChanged();
      CheckUpdates();
      Ack(key, "Saved");
    } else {
      SetSetting(key.c_str(), text);
    }
  }

  // ---- the driver
  // the cameras' spots since the last call
  void ReadDots() {
    CameraDots &c = m.cams;
    while (!c.dots.empty() && m.now - c.dots.front().t > kDotsKept) c.dots.pop_front();
    const LhsDots *d = dshm.Open() ? dshm.p : nullptr;
    LhsDotsHead h;
    bool ok = false;
    for (int i = 0; d && !ok && i < 100; i++) {
      int32_t s = d->head.seq;
      if (s & 1) {
        Sleep(0);
        continue;
      }
      MemoryBarrier();
      memcpy((void *)&h, (const void *)&d->head, sizeof h);
      MemoryBarrier();
      ok = d->head.seq == s;
    }
    if (d && !ok) return;  // next time
    c.have = ok && h.magic == LHS_DOTS_MAGIC && h.version == LHS_DOTS_VERSION && h.nst >= 0 && h.nst <= LHS_DOTS_STATIONS &&
             h.ncam >= 0 && h.ncam <= LHS_DOTS_CAMS;
    if (!c.have) {
      c.dots.clear();
      dots_read = -1;
      return;
    }
    for (auto &s : h.serial) s[sizeof s - 1] = 0;
    for (int i = 0; i < h.ncam; i++) h.cam[i].nedge = std::clamp(h.cam[i].nedge, 0, LHS_DOTS_EDGE);
    if (h.nst != c.head.nst || memcmp(h.serial, c.head.serial, sizeof h.serial)) c.dots.clear();  // their station numbers changed
    c.head = h;
    int64_t n = d->n;
    MemoryBarrier();
    if (dots_read < 0 || n < dots_read) dots_read = std::max<int64_t>(0, n - LHS_DOTS_RING / 2);  // n < : the driver started anew
    // half the ring at most: the driver may be writing over the oldest ones
    for (int64_t i = std::max(dots_read, n - LHS_DOTS_RING / 2); i < n; i++) {
      const LhsDot o = d->ring[i % LHS_DOTS_RING];
      if (m.now - o.t <= kDotsKept && o.station < h.nst) c.dots.push_back(o);
    }
    dots_read = n;
  }

  void ReadDriver() {
    ReadDots();
    bool have = shm.Read(m.st) && m.st.magic == QLHS_MAGIC && m.st.version == QLHS_VERSION;
    if (!have) memset(&m.st, 0, sizeof m.st);
    if (m.st.updated != last_upd) last_upd = m.st.updated, changed_at = m.now;
    m.have_status = have;
    m.stale = !have || m.now - changed_at > 3;

    bool xhave = xshm.Read(m.ex) && m.ex.magic == LHS_MAGIC && m.ex.version == LHS_SHM_VERSION;
    if (m.ex.updated != xlast_upd) xlast_upd = m.ex.updated, xchanged_at = m.now;
    m.have_extra = xhave && m.now - xchanged_at <= 3;
    if (!xhave) memset(&m.ex, 0, sizeof m.ex);

    bool rhave = rshm.Read(m.room) && m.room.magic == LHS_ROOM_MAGIC && m.room.version == LHS_ROOM_VERSION &&
                 m.room.nst >= 0 && m.room.nst <= LHS_ROOM_STATIONS;
    if (m.room.updated != rlast_upd) rlast_upd = m.room.updated, rchanged_at = m.now;
    m.have_room = rhave && m.now - rchanged_at <= 3;
    if (!m.have_room) memset(&m.room, 0, sizeof m.room);
    m.room.room[sizeof m.room.room - 1] = 0;
    for (auto &s : m.room.st) s.serial[sizeof s.serial - 1] = 0;

    // setting changes, one at a time: the driver reads one request per tick
    LhsExtra *x = xshm.p;
    if (!req_key.empty()) {
      if (x && x->ack_seq == req_seq) {
        MemoryBarrier();
        char a[sizeof x->ack];
        memcpy(a, x->ack, sizeof a);
        a[sizeof a - 1] = 0;
        if (strstr(a, "Restart") && std::find(m.restart_keys.begin(), m.restart_keys.end(), req_key) == m.restart_keys.end())
          m.restart_keys.push_back(req_key);
        Ack(req_key, a);
        req_key.clear();
      } else if (!x || m.now - req_at > 3) {
        Ack(req_key, "The driver didn't answer. Is SteamVR still running?");
        req_key.clear();
      }
    }
    if (req_key.empty() && !requests.empty() && x && m.have_extra) {
      auto [key, value] = requests.front();
      requests.pop_front();
      strncpy_s(x->req_key, key.c_str(), _TRUNCATE);
      strncpy_s(x->req_value, value.c_str(), _TRUNCATE);
      MemoryBarrier();
      req_seq = InterlockedIncrement((volatile LONG *)&x->req_seq);
      req_key = key;
      req_at = m.now;
    }

    // base stations SteamVR has shown here, for waking them before it shows them again
    bool added = false;
    for (int i = 0; i < m.st.nst && i < 8; i++) {
      std::string s(m.st.st[i].serial, strnlen(m.st.st[i].serial, sizeof m.st.st[i].serial));
      if (s.rfind("LHB-", 0) == 0 && std::find(m.prefs.known_stations.begin(), m.prefs.known_stations.end(), s) ==
                                         m.prefs.known_stations.end()) {
        m.prefs.known_stations.push_back(s);
        added = true;
      }
    }
    if (added) SavePrefs(prefs_path, m.prefs);
  }

  // ---- SteamVR
  void StartVr() {
    // as upstream: only once the driver reports SteamVR's headset (VR_Init without one is refused), and never while
    // SteamVR is down (VR_Init would start it)
    if (vr_up || m.now < vr_retry || !server_up || m.stale || !m.st.hmd[0]) return;
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err == vr::VRInitError_None && page.Start(icon)) {
      vr_up = true;
      const Com<IDXGIAdapter> on = VrPage::Adapter();
      if (on && !gpu.Is(on.Get())) StartGpu(on.Get());
      devices_refresh = true;
      vr_drawn = -1;
    } else {
      if (err == vr::VRInitError_None) vr::VR_Shutdown();
      page.Release();
      vr_retry = m.now + 5;
    }
  }

  void StopVr() {
    if (!vr_up) return;
    models.Stop(vr::VRRenderModels());
    vr::VR_Shutdown();
    page.Release();
    vr_up = false;
    kb_key.clear();
    m.devices.clear();
    m.have_play_area = false;
  }

  void PollVr() {
    vr::VREvent_t ev;
    while (vr_up && vr::VRSystem()->PollNextEvent(&ev, sizeof ev)) {
      switch (ev.eventType) {
        case vr::VREvent_Quit:
          vr::VRSystem()->AcknowledgeQuit_Exiting();
          StopVr();
          if (managed) quit = true;
          return;
        case vr::VREvent_TrackedDeviceActivated:
        case vr::VREvent_TrackedDeviceDeactivated:
        case vr::VREvent_TrackedDeviceUpdated: devices_refresh = true; break;
        case vr::VREvent_KeyboardDone: KeyboardDone(); break;
      }
    }
    if (!vr_up) return;
    ImGui::SetCurrentContext(vr_ctx);
    ImGuiIO &io = ImGui::GetIO();
    while (vr::VROverlay()->PollNextOverlayEvent(page.main, &ev, sizeof ev)) {
      float mx = ev.data.mouse.x, my = kVrH - ev.data.mouse.y;  // overlay mouse y is from the bottom
      switch (ev.eventType) {
        case vr::VREvent_MouseMove:
          // not while the thumbstick scrolls: Dear ImGui takes only one of the two each frame, and falls behind
          if (m.now - vr_scrolled > 0.1) io.AddMousePosEvent(mx, my);
          vr_input = m.now;
          break;
        case vr::VREvent_MouseButtonDown:
        case vr::VREvent_MouseButtonUp:
          io.AddMousePosEvent(mx, my);
          io.AddMouseButtonEvent(ev.data.mouse.button == vr::VRMouseButton_Right ? 1 : 0,
                                 ev.eventType == vr::VREvent_MouseButtonDown);
          vr_input = m.now;
          break;
        case vr::VREvent_ScrollSmooth:
          io.AddMouseWheelEvent(ev.data.scroll.xdelta, ev.data.scroll.ydelta);
          vr_input = vr_scrolled = m.now;
          break;
        case vr::VREvent_FocusLeave:
        case vr::VREvent_OverlayHidden:
          io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
          io.AddMouseButtonEvent(0, false);  // its release may never come
          io.AddMouseButtonEvent(1, false);
          vr_input = m.now;
          break;
        case vr::VREvent_OverlayShown: vr_drawn = -1; break;
        case vr::VREvent_KeyboardDone: KeyboardDone(); break;
      }
    }
  }

  void KeyboardDone() {  // it comes both as an overlay event and a global one
    if (kb_key.empty()) return;
    char b[256] = "";
    vr::VROverlay()->GetKeyboardText(b, sizeof b);
    std::string key = kb_key;
    kb_key.clear();
    KeyboardText(key, b);
  }

  static Device Details(uint32_t i, int cls) {
    auto *s = vr::VRSystem();
    Device d;
    d.serial = Prop(i, vr::Prop_SerialNumber_String);
    d.model = Prop(i, vr::Prop_ModelNumber_String);
    d.shape = Prop(i, vr::Prop_RenderModelName_String);
    d.lighthouse = Prop(i, vr::Prop_TrackingSystemName_String) == "lighthouse";
    if (d.lighthouse) {
      d.driver = Prop(i, vr::Prop_DriverVersion_String);
      auto num = [&](vr::ETrackedDeviceProperty p) {
        vr::ETrackedPropertyError e = vr::TrackedProp_Success;
        const uint64_t v = s->GetUint64TrackedDeviceProperty(i, p, &e);
        return e ? 0 : v;
      };
      d.maker = Prop(i, vr::Prop_ManufacturerName_String);
      d.firmware = ui::FirmwareText(num(vr::Prop_FirmwareVersion_Uint64), Prop(i, vr::Prop_TrackingFirmwareVersion_String));
      d.radio = ui::FirmwareText(num(vr::Prop_RadioVersion_Uint64), "");
      d.hardware = ui::HardwareText(Prop(i, vr::Prop_HardwareRevision_String));
      vr::ETrackedPropertyError e = vr::TrackedProp_Success;
      d.update = s->GetBoolTrackedDeviceProperty(i, vr::Prop_Firmware_UpdateAvailable_Bool, &e) && !e;
    }
    if (cls == vr::TrackedDeviceClass_TrackingReference) {
      d.channel = Prop(i, vr::Prop_ModeLabel_String);
      return d;
    }
    if (cls == vr::TrackedDeviceClass_Controller) {
      const auto hand = s->GetControllerRoleForTrackedDeviceIndex(i);
      d.role = hand == vr::TrackedControllerRole_LeftHand    ? "Left controller"
               : hand == vr::TrackedControllerRole_RightHand ? "Right controller"
                                                             : "Controller";
    } else if (cls == vr::TrackedDeviceClass_GenericTracker) {
      d.role = ui::TrackerRole(Prop(i, vr::Prop_ControllerType_String));  // the role chosen in SteamVR's tracker settings
    }
    d.dongle = Prop(i, vr::Prop_ConnectedWirelessDongle_String);
    vr::ETrackedPropertyError e = vr::TrackedProp_Success;
    if (s->GetBoolTrackedDeviceProperty(i, vr::Prop_DeviceProvidesBatteryStatus_Bool, &e) && !e) {
      float b = s->GetFloatTrackedDeviceProperty(i, vr::Prop_DeviceBatteryPercentage_Float, &e);
      if (!e && b >= 0) d.battery = std::min(b, 1.f);
      d.charging = s->GetBoolTrackedDeviceProperty(i, vr::Prop_DeviceIsCharging_Bool, &e) && !e;
    }
    return d;
  }

  // the 3D models of the devices there are, while the page that draws them is on screen
  void LoadModels() {
    std::vector<std::string> names;
    for (const Device &d : m.devices) {
      if (!d.shape.empty()) names.push_back(d.shape);
      if (d.kind == kDevHmd && ui::ShapeOf(m, d) == room::Plain(room::kPlainHeadset)) names.push_back("generic_hmd");
    }
    models.Load(vr::VRRenderModels(), names, m.now, m.shapes);
  }

  // how steadily each lighthouse device tracks
  void Track() {
    const double dt = tracks_at >= 0 ? std::min(m.now - tracks_at, 1.0) : 0;
    tracks_at = m.now;
    for (auto &kv : m.tracks) kv.second.here = false;
    for (const Device &d : m.devices) {
      if (!d.lighthouse || d.kind == kDevStation || d.serial.empty()) continue;
      TrackStats &t = m.tracks[d.serial];
      t.here = true;
      t.total += dt;
      if (d.tracking) t.tracked += dt;
      if (t.ok && !d.tracking) t.drops++;
      t.ok = d.tracking;
      t.cur = std::max<uint8_t>(t.cur, d.tracking ? 1 : 2);
    }
    const double sec = std::floor(m.now);
    if (sec == tracks_sec) return;
    const int gap = tracks_sec < 0 ? 1 : (int)std::clamp(sec - tracks_sec, 1.0, (double)kTrackKept);
    tracks_sec = sec;
    for (auto &kv : m.tracks) {
      TrackStats &t = kv.second;
      if (!t.here) t.ok = false;  // switched off: not a drop
      for (int i = 0; i < gap; i++) t.secs.push_back(t.cur);
      while ((int)t.secs.size() > kTrackKept) t.secs.pop_front();
      t.cur = 0;
    }
  }

  void ReadDevices() {
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0, poses, vr::k_unMaxTrackedDeviceCount);
    m.devices.clear();
    for (uint32_t i = 0; i < vr::k_unMaxTrackedDeviceCount; i++) {
      Cached &c = cache[i];
      if (!poses[i].bDeviceIsConnected) {
        c.cls = -1;
        continue;
      }
      if (c.cls < 0 || devices_refresh || m.now - c.details_at >= 2) {  // the battery and the channel change by themselves
        c.cls = vr::VRSystem()->GetTrackedDeviceClass(i);
        c.details_at = m.now;
        c.d = Details(i, c.cls);
      }
      Device d = c.d;
      switch (c.cls) {
        case vr::TrackedDeviceClass_HMD: d.kind = kDevHmd; break;
        case vr::TrackedDeviceClass_TrackingReference: d.kind = kDevStation; break;
        case vr::TrackedDeviceClass_Controller: d.kind = kDevController; break;
        case vr::TrackedDeviceClass_GenericTracker: d.kind = kDevTracker; break;
        default: continue;
      }
      d.tracking = poses[i].bPoseIsValid && poses[i].eTrackingResult == vr::TrackingResult_Running_OK;
      const auto &mm = poses[i].mDeviceToAbsoluteTracking.m;
      for (int r = 0; r < 3; r++) {
        d.p[r] = mm[r][3];
        for (int k = 0; k < 3; k++) d.R[r * 3 + k] = mm[r][k];
      }
      m.devices.push_back(std::move(d));
    }
    devices_refresh = false;
    Track();
    vr::HmdQuad_t q;
    m.have_play_area = vr::VRChaperone() && vr::VRChaperone()->GetPlayAreaRect(&q);
    if (m.have_play_area)
      for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++) m.play_area[i][k] = q.vCorners[i].v[k];
  }

  // ---- drawing
  ImGuiContext *MakeContext(bool vr = false) {
    ImGuiContext *c = ImGui::CreateContext(atlas);
    ImGui::SetCurrentContext(c);
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.ConfigInputTextCursorBlink = false;  // the window draws a few times a second when idle
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
    io.ConfigDebugHighlightIdConflicts = false;
    if (vr) io.MouseDoubleClickTime = 0.5f, io.MouseDoubleClickMaxDist = 40;  // a laser pointer isn't as steady as a mouse
    ImGuiPlatformIO &pio = ImGui::GetPlatformIO();
    pio.Platform_GetClipboardTextFn = ImGuiGetClipboard;
    pio.Platform_SetClipboardTextFn = ImGuiSetClipboard;
    return c;
  }

  void StartGpu(IDXGIAdapter *on = nullptr) {
    screen.Stop(gpu);
    page.Drop();
    if (!gpu.Start(on) && !gpu.Start()) gpu.Start(nullptr, true);
  }

  // the graphics card is gone after its driver crashed or was updated
  bool HaveGpu() {
    if (!gpu.Ready() && m.now >= gpu_retry) {
      gpu_retry = m.now + 1;
      StartGpu(vr_up ? VrPage::Adapter().Get() : nullptr);
    }
    return gpu.Ready();
  }

  void Frame(ImGuiContext *ctx, ui::View &v, ID3D11RenderTargetView *to, int w, int h, float scale, float &applied, double &drawn, Actions &acts) {
    ImGui::SetCurrentContext(ctx);
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
    io.DeltaTime = drawn > 0 ? (float)std::clamp(m.now - drawn, 0.001, 1.0) : 1.f / 60;
    if (applied != scale) {
      ui::ApplyStyle(scale);
      applied = scale;
    }
    ui::AtlasNewFrame(atlas);
    ImGui::NewFrame();
    ui::Draw(m, v, acts);
    ImGui::Render();
    gpu.Draw(ImGui::GetDrawData(), to, w, h, ui::col::bg);
    drawn = m.now;
  }

  HICON MakeHIcon(int n) {
    swr::Image img = ui::IconImage(desk_ctx, atlas, n);
    BITMAPV5HEADER bh{};
    bh.bV5Size = sizeof bh;
    bh.bV5Width = n;
    bh.bV5Height = -n;
    bh.bV5Planes = 1;
    bh.bV5BitCount = 32;
    bh.bV5Compression = BI_BITFIELDS;
    bh.bV5RedMask = 0x00FF0000;
    bh.bV5GreenMask = 0x0000FF00;
    bh.bV5BlueMask = 0x000000FF;
    bh.bV5AlphaMask = 0xFF000000;
    void *bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP color = CreateDIBSection(dc, (BITMAPINFO *)&bh, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    if (!color) return nullptr;
    uint32_t *px = (uint32_t *)bits;
    for (size_t i = 0; i < img.px.size(); i++) {
      uint32_t v = img.px[i];
      px[i] = (v & 0xFF00FF00u) | ((v & 255) << 16) | ((v >> 16) & 255);
    }
    std::vector<uint8_t> mask((size_t)((n + 15) / 16) * 2 * n, 0);
    ICONINFO ii{TRUE, 0, 0, CreateBitmap(n, n, 1, 1, mask.data()), color};
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(ii.hbmMask);
    DeleteObject(color);
    return ic;
  }

  float DeskScale() const { return dpi * m.prefs.ui_scale; }

  void DrawDesktop() {
    if (desk_w <= 0 || desk_h <= 0 || !HaveGpu() || (!screen.Target() && !screen.Start(gpu, hwnd, desk_w, desk_h))) return;
    Frame(desk_ctx, desk_view, screen.Target(), desk_w, desk_h, DeskScale(), desk_applied, desk_drawn, *this);
    screen.Show();
    cursor = ImGui::GetMouseCursor();
    if (mouse_in) SetCursorNow();
  }

  void DrawVr() {
    if (!HaveGpu()) return;
    Frame(vr_ctx, vr_view, page.Next(gpu), kVrW, kVrH, kVrScale * m.prefs.ui_scale, vr_applied, vr_drawn, *this);
  }

  void SetCursorNow() {
    LPCWSTR c = IDC_ARROW;
    switch (cursor) {
      case ImGuiMouseCursor_TextInput: c = IDC_IBEAM; break;
      case ImGuiMouseCursor_Hand: c = IDC_HAND; break;
      case ImGuiMouseCursor_ResizeEW: c = IDC_SIZEWE; break;
      case ImGuiMouseCursor_ResizeNS: c = IDC_SIZENS; break;
      case ImGuiMouseCursor_NotAllowed: c = IDC_NO; break;
      default: break;
    }
    SetCursor(LoadCursorW(nullptr, c));
  }

  ImGuiIO &DeskIO() {
    ImGui::SetCurrentContext(desk_ctx);
    return ImGui::GetIO();
  }

  void ShowWindowNow() {
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    else ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    desk_drawn = -1;
  }

  LRESULT Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (!hwnd) hwnd = h;  // messages during CreateWindowExW
    switch (msg) {
      case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(h, &ps);
        EndPaint(h, &ps);
        desk_drawn = -1;
        return 0;
      }
      case WM_ERASEBKGND: return 1;
      case WM_SIZE:
        if (w != SIZE_MINIMIZED && LOWORD(l) > 0 && HIWORD(l) > 0 && (LOWORD(l) != desk_w || HIWORD(l) != desk_h)) {
          desk_w = LOWORD(l), desk_h = HIWORD(l);
          screen.Size(desk_w, desk_h);
          m.now = Now();
          DrawDesktop();  // also while the edge is dragged: the main loop waits for the sizing to end
        }
        return 0;
      case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)l;
        mi->ptMinTrackSize.x = (LONG)(860 * dpi);
        mi->ptMinTrackSize.y = (LONG)(560 * dpi);
        return 0;
      }
      case WM_DPICHANGED: {
        dpi = HIWORD(w) / 96.f;
        RECT *r = (RECT *)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        desk_drawn = -1;
        return 0;
      }
      case WM_MOUSEMOVE:
        if (!mouse_in) {
          TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0};
          TrackMouseEvent(&t);
          mouse_in = true;
        }
        DeskIO().AddMousePosEvent((float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l));
        desk_input = Now();
        return 0;
      case WM_MOUSELEAVE:
        mouse_in = false;
        DeskIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        desk_input = Now();
        return 0;
      case WM_LBUTTONDOWN:
      case WM_LBUTTONDBLCLK:
      case WM_RBUTTONDOWN:
      case WM_RBUTTONDBLCLK:
      case WM_LBUTTONUP:
      case WM_RBUTTONUP: {
        bool down = msg != WM_LBUTTONUP && msg != WM_RBUTTONUP;
        int b = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP ? 0 : 1;
        if (down && !GetCapture()) SetCapture(h);
        ImGuiIO &io = DeskIO();
        io.AddMouseButtonEvent(b, down);
        if (!down && !(w & (MK_LBUTTON | MK_RBUTTON)) && GetCapture() == h) ReleaseCapture();
        desk_input = Now();
        return 0;
      }
      case WM_MOUSEWHEEL:
        DeskIO().AddMouseWheelEvent(0, (float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA);
        desk_input = Now();
        return 0;
      case WM_MOUSEHWHEEL:
        DeskIO().AddMouseWheelEvent(-(float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA, 0);
        desk_input = Now();
        return 0;
      case WM_KEYDOWN:
      case WM_KEYUP:
      case WM_SYSKEYDOWN:
      case WM_SYSKEYUP: {
        bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        ImGuiIO &io = DeskIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, GetKeyState(VK_CONTROL) < 0);
        io.AddKeyEvent(ImGuiMod_Shift, GetKeyState(VK_SHIFT) < 0);
        io.AddKeyEvent(ImGuiMod_Alt, GetKeyState(VK_MENU) < 0);
        ImGuiKey k = KeyOf(w);
        if (k != ImGuiKey_None) io.AddKeyEvent(k, down);
        desk_input = Now();
        if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break;  // Alt+F4 and the system menu
        return 0;
      }
      case WM_CHAR:
        if (w > 0 && w < 0x10000) DeskIO().AddInputCharacterUTF16((unsigned short)w);
        desk_input = Now();
        return 0;
      case WM_SETFOCUS:
      case WM_KILLFOCUS:
        DeskIO().AddFocusEvent(msg == WM_SETFOCUS);
        desk_input = Now();
        return 0;
      case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
          SetCursorNow();
          return TRUE;
        }
        break;
      case WM_APP_SHOW: ShowWindowNow(); return 0;
      case WM_CLOSE:
        if (managed) ShowWindow(h, SW_HIDE);  // the SteamVR page stays; a second start shows the window again
        else quit = true;
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
  }

  static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)l)->lpCreateParams);
    App *a = (App *)GetWindowLongPtrW(h, GWLP_USERDATA);
    return a && a->desk_ctx ? a->Proc(h, msg, w, l) : DefWindowProcW(h, msg, w, l);
  }

  void MakeWindow(HINSTANCE inst, bool show) {
    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = nullptr;
    wc.hIcon = MakeHIcon(GetSystemMetrics(SM_CXICON));
    wc.hIconSm = MakeHIcon(GetSystemMetrics(SM_CXSMICON));
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    UINT sdpi = GetDpiForSystem();
    dpi = sdpi / 96.f;
    RECT r{0, 0, MulDiv(1180, sdpi, 96), MulDiv(760, sdpi, 96)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, sdpi);
    hwnd = CreateWindowExW(0, kClass, LHS_W(LHS_NAME), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, this);
    if (!hwnd) return;
    g_hwnd = hwnd;
    dpi = GetDpiForWindow(hwnd) / 96.f;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    COLORREF cap = RGB(21, 24, 27);  // the sidebar's colour, so the title bar joins it
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &cap, sizeof cap);
    RECT cr;
    GetClientRect(hwnd, &cr);
    if (cr.right > 0 && cr.bottom > 0) desk_w = cr.right, desk_h = cr.bottom;
    // started with SteamVR, maybe under a game: don't take the focus
    if (show) ShowWindow(hwnd, managed ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
  }

  int Run(HINSTANCE inst) {
    managed = server_up = ServerUp();
    data_dir = DataDir(L"QuestLHSync");
    driver_dir = DataDir(L"LHSync");
    prefs_path = data_dir + L"\\dashboard.json";
    LoadPrefs(prefs_path, m.prefs);
    m.data_dir = Utf8(driver_dir);
    log.path = driver_dir + L"\\lhsync.log";
    m.now = Now();

    atlas = IM_NEW(ImFontAtlas)();
    ui::LoadFonts(atlas);
    vr_ctx = MakeContext(true);
    desk_ctx = MakeContext();
    vr_view.vr = true;
    icon = ui::IconImage(desk_ctx, atlas, 256);
    MakeWindow(inst, !managed || m.prefs.open_window);
    upd::Start(DriverRoot(), data_dir);
    ble::Start();
    link.Start();
    oh.Start();
    check_at = m.now + 8;

    while (!quit) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      if (quit) break;
      m.now = Now();
      if (m.now - server_at >= 1) {  // also when vrserver crashed or was killed, with no Quit sent
        server_at = m.now;
        server_up = ServerUp();
        if (!server_up) {
          if (vr_up) StopVr();
          if (managed) break;
        }
      }
      ReadDriver();
      if (m.st.state == QLHS_WIRED && managed) break;  // a wired headset: the driver is off, nothing to show
      StartVr();
      if (vr_up) PollVr();
      if (quit) break;
      m.vr = vr_up;
      // the tracking view's devices move with SteamVR's poses: often while it's on screen
      const bool in_window = desk_view.page == ui::kTracking && hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
      const bool in_vr = vr_view.page == ui::kTracking && vr_up && vr::VROverlay()->IsOverlayVisible(page.main);
      const bool tracking_shown = in_window || in_vr, in_use = in_vr || (in_window && GetForegroundWindow() == hwnd);
      if (vr_up && m.now - devices_at >= (in_use ? 1 / 60. : 0.095)) {
        devices_at = m.now;
        ReadDevices();
      }
      if (vr_up && tracking_shown) LoadModels();
      if (m.now - log_at >= 1) {
        log_at = m.now;
        log.Poll(m.log);
      }
      ble::Fill(m.ble, m.ble_scanning, m.power);
      upd::Fill(m.upd);
      if (managed && m.prefs.wake_stations && !woke && m.ble == 1) {
        woke = true;
        ble::Power("", kCmdOn);
      }
      if (m.prefs.auto_check && m.now >= check_at) {
        check_at = m.now + 6 * 3600;
        upd::Check(m.prefs.repo);
      }
      // the panel on the headset the driver is connected to ("ip:port")
      std::string host = m.have_status && !m.stale ? std::string(m.st.headset_addr, strnlen(m.st.headset_addr, sizeof m.st.headset_addr)) : "";
      link.Poll(m.now, host.substr(0, host.find(':')));
      m.panel = link.info;

      auto on = [&](int page_no) {
        return (desk_view.page == page_no && hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd)) ||
               (vr_view.page == page_no && vr_up && vr::VROverlay()->IsOverlayVisible(page.main));
      };
      if (on(ui::kOverview) || on(ui::kStations)) ble::Listen(5);  // they show whether each base station is on
      oh.Poll(m.now, server_up && ui::Openhouse(m) && on(ui::kDevices));
      m.oh = oh.info;
      if (!on(ui::kDevices)) {
        usb_at = -1;
      } else if (usb_at < 0 || m.now - usb_at >= 2) {
        usb_at = m.now;
        m.have_usb = ReadUsbDongles(m.usb);
      }

      // draw what's visible: quickly after input (hover, presses), and as often as the page needs otherwise
      bool desk_busy = m.now - desk_input < 0.6, vr_busy = m.now - vr_input < 0.6;
      double desk_every = desk_busy ? 1 / 60. : ui::Every(desk_view.page, GetForegroundWindow() == hwnd);
      double vr_every = vr_busy ? 1 / 45. : ui::Every(vr_view.page, true);
      bool desk_vis = hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
      if (desk_vis && (desk_drawn < 0 || m.now - desk_drawn >= desk_every)) DrawDesktop();
      bool vr_vis = vr_up && vr::VROverlay()->IsOverlayVisible(page.main);
      if (vr_vis && (vr_drawn < 0 || m.now - vr_drawn >= vr_every)) {
        DrawVr();
        page.Show(gpu);
      }
      if (!desk_vis && !vr_vis) gpu.Rest();
      DWORD wait = (desk_vis && desk_every < 0.1) || (vr_vis && vr_every < 0.1) ? 5 : vr_vis ? 16 : 50;
      HANDLE ev = link.Event();
      MsgWaitForMultipleObjects(ev ? 1 : 0, &ev, FALSE, wait, QS_ALLINPUT);
    }

    // SteamVR quit: the base stations as the user asked
    bool vr_gone = managed && !ServerUp();
    StopVr();
    if (hwnd) ShowWindow(hwnd, SW_HIDE);
    if (vr_gone && m.prefs.on_quit)
      ble::PowerAllAndWait(m.prefs.on_quit == 1 ? kCmdStandby : kCmdSleep, m.prefs.known_stations, 20);  // about 3 s each
    ble::Stop();
    oh.Stop();
    link.Stop();
    screen.Stop(gpu);
    gpu.Stop();
    if (hwnd) DestroyWindow(hwnd);
    ImGui::DestroyContext(desk_ctx);
    ImGui::DestroyContext(vr_ctx);
    IM_DELETE(atlas);
    return 0;
  }
};

std::string Arg(LPWSTR *argv, int argc, int i, const char *def) { return i < argc ? Utf8(argv[i]) : def; }

// --selftest: the window (hidden), the driver's status, both contexts on every page, the update check and Bluetooth,
// with no SteamVR page, no commands, no setting changes and nothing written outside `out`
int SelfTest(App &app, HINSTANCE inst, const std::string &out) {
  using ui::F;
  std::string r;
  bool failed = false;
  auto line = [&](const std::string &s) { r += s + "\n"; };
  Model &m = app.m;
  app.managed = true;
  app.data_dir = DataDir(L"QuestLHSync");
  app.driver_dir = DataDir(L"LHSync");
  LoadPrefs(app.data_dir + L"\\dashboard.json", m.prefs);
  app.prefs_path = Wide(out) + L".prefs.json";  // ReadDriver saves new base stations; not into the real one
  m.data_dir = Utf8(app.driver_dir);
  app.log.path = app.driver_dir + L"\\lhsync.log";
  app.atlas = IM_NEW(ImFontAtlas)();
  ui::LoadFonts(app.atlas);
  app.vr_ctx = app.MakeContext(true);
  app.desk_ctx = app.MakeContext();
  app.vr_view.vr = true;
  app.icon = ui::IconImage(app.desk_ctx, app.atlas, 256);
  app.MakeWindow(inst, false);
  line(app.hwnd ? F("window: made, hidden, %dx%d, dpi scale %.2f", app.desk_w, app.desk_h, app.dpi) : "window: FAILED");

  for (double t0 = Now(); Now() - t0 < 1.5; Sleep(50)) {
    m.now = Now();
    app.ReadDriver();
  }
  line(F("driver: status %d, stale %d, state %d, SteamVR headset \"%s\", headset \"%s\" at \"%s\", %d base stations",
         m.have_status, m.stale, m.st.state, m.st.hmd, m.st.headset, m.st.headset_addr, m.st.nst));
  line(F("driver extra (LighthouseSync driver): %d, driver %s, module %s", m.have_extra, m.ex.driver_version, m.ex.module_version));
  line(F("base stations' source: driver sends it %d, %s, %d stations, settled %d", m.have_room,
         m.room.source == LHS_ROOM_OPENHOUSE ? "openhouse" : "SteamVR", m.room.nst, m.room.settled));
  line(F("camera view: driver sends it %d, %d cameras, %d stations, aligned %d, %zu spots in %.0f s", m.cams.have, m.cams.head.ncam,
         m.cams.head.nst, m.cams.head.aligned, m.cams.dots.size(), kDotsKept));
  app.log.Poll(m.log);
  line(F("log: %zu lines%s%s", m.log.size(), m.log.empty() ? "" : ", last: ", m.log.empty() ? "" : m.log.back().c_str()));

  app.DrawDesktop();  // the first one starts the graphics card
  double a = Now();
  for (int i = 0; i < 30; i++) {
    m.now = Now();
    app.DrawDesktop();
  }
  line(F("desktop frame %dx%d at %.2f: %.0f us", app.desk_w, app.desk_h, app.DeskScale(), (Now() - a) / 30 * 1e6));
  a = Now();
  for (int i = 0; i < 30; i++) {
    m.now = Now();
    app.DrawVr();
  }
  line(F("SteamVR page frame %dx%d: %.0f us", kVrW, kVrH, (Now() - a) / 30 * 1e6));
  const bool drawn = app.gpu.Ready() && app.screen.Target();
  app.gpu.Stop();
  app.gpu_retry = 0;
  app.DrawDesktop();
  app.DrawVr();
  const bool again = app.gpu.Ready() && app.screen.Target();
  if (!drawn || !again) failed = true;
  line(F("graphics card: %s (drawn %d, again after it was gone %d)", drawn && again ? "ok" : "FAILED", drawn, again));
  m.prefs.developer = true;
  for (int p = 0; p < ui::kPageCount; p++) {
    app.desk_view.page = app.vr_view.page = p;
    for (int i = 0; i < 2; i++) {
      m.now = Now();
      app.DrawDesktop();
      app.DrawVr();
    }
  }
  line("pages: every page drawn in both (window, SteamVR)");

  {  // the update source: saved only when it's another repository, and followed only by builds from where it was chosen
    const std::wstring f = Wide(out) + L".source.json";
    auto load = [&](const std::string &json) {
      std::ofstream(f, std::ios::binary | std::ios::trunc) << json;
      Prefs p;
      LoadPrefs(f, p);
      return p.repo;
    };
    auto slurp = [&] { std::ifstream i(f, std::ios::binary); std::stringstream s; s << i.rdbuf(); return s.str(); };
    const std::string own = LHS_REPO;
    Prefs p;
    SavePrefs(f, p);
    const bool unsaved = slurp().find("update_source") == std::string::npos;
    p.repo = "someone/LighthouseSync";
    SavePrefs(f, p);
    Prefs q;
    LoadPrefs(f, q);
    const bool kept = q.repo == p.repo;
    const bool fork = load("{\"update_source\": \"someone/x\", \"update_source_from\": \"another/fork\"}") == own;
    const bool old = load("{\"repo\": \"someone/x\"}") == own;
    const bool bad = load("{\"update_source\": \"someone/x/../y\", \"update_source_from\": \"" + own + "\"}") == own;
    DeleteFileW(f.c_str());
    const bool ok = unsaved && kept && fork && old && bad;
    if (!ok) failed = true;
    line(F("update source: %s (default unsaved %d, choice kept %d, another build's ignored %d, old key ignored %d, malformed ignored %d)",
           ok ? "ok" : "WRONG", unsaved, kept, fork, old, bad));
  }

  upd::Start(DriverRoot(), app.data_dir);
  for (std::string repo : {m.prefs.repo, std::string("LHSync/LHSync")}) {
    upd::Check(repo);
    UpdateInfo u;
    for (double t0 = Now(); Now() - t0 < 25; Sleep(100)) {
      upd::Fill(u);
      if (u.state != kUpdChecking && u.state != kUpdIdle) break;
    }
    line(F("update check %s: state %d, latest \"%s\" (%s), notes %zu chars, error \"%s\", dev build %d, installed %s",
           repo.c_str(), u.state, u.latest.c_str(), u.published.c_str(), u.notes.size(), u.error.c_str(), u.dev_build,
           upd::Installed().c_str()));
  }

  ble::Start();
  ble::Listen(60);
  int bs = 0;
  bool scanning = false;
  for (double t0 = Now(); Now() - t0 < 40; Sleep(200)) ble::Fill(bs, scanning, m.power);
  line(F("bluetooth: state %d, scanning %d, %zu base stations", bs, scanning, m.power.size()));
  for (const StationPower &p : m.power)
    line(F("  %s: power %d (byte %d), %d dBm, busy %d, error \"%s\"", p.name.c_str(), p.state, p.raw, p.rssi, p.busy,
           p.error.c_str()));
  ble::Stop();

  std::ofstream(Wide(out), std::ios::binary | std::ios::trunc) << r;
  DestroyWindow(app.hwnd);
  return failed;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (argc >= 3 && !wcscmp(argv[1], L"--preview")) {
    std::string dir = Arg(argv, argc, 2, "."), kind = Arg(argv, argc, 3, "locked");
    int w = atoi(Arg(argv, argc, 4, "1280").c_str()), h = atoi(Arg(argv, argc, 5, "800").c_str());
    float s = (float)atof(Arg(argv, argc, 6, "1").c_str());
    return RunPreview(dir.c_str(), kind.c_str(), w, h, s);
  }
  if (argc >= 3 && !wcscmp(argv[1], L"--selftest")) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    static App app;
    return SelfTest(app, inst, Arg(argv, argc, 2, "selftest.txt"));
  }
  if (argc >= 3 && !wcscmp(argv[1], L"--icon")) {
    static App app;
    app.atlas = IM_NEW(ImFontAtlas)();
    ui::LoadFonts(app.atlas);
    app.desk_ctx = app.MakeContext();
    swr::Image img = ui::IconImage(app.desk_ctx, app.atlas, std::clamp(atoi(Arg(argv, argc, 3, "256").c_str()), 16, 1024));
    return WritePng(Arg(argv, argc, 2, "icon.png").c_str(), img) ? 0 : 1;
  }

  HANDLE mutex = CreateMutexW(nullptr, TRUE, QLHS_OVERLAY_MUTEX);
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    // the driver doesn't start a second one, so this is the user: bring the first one's window up
    if (HWND w = FindWindowW(kClass, nullptr)) {
      DWORD pid = 0;
      GetWindowThreadProcessId(w, &pid);
      AllowSetForegroundWindow(pid);
      PostMessageW(w, WM_APP_SHOW, 0, 0);
    }
    return 0;
  }
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  static App app;  // big: the device cache and images
  int r = app.Run(inst);
  ReleaseMutex(mutex);
  return r;
}
