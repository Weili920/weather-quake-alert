// Weather & Quake Alert (天氣地震通知): the 36-hour forecast and the air quality of the user's
// county, and the Central Weather Administration's earthquake reports, in the tray, with a
// notification for a report the county felt, a likely rain and bad air. Reports, not early
// warnings: those come to phones. The data is CWA's and MOENV's open data, with the user's own
// free keys. The window is src/ui.html in WebView2; this file does what the page can't: the window
// and the tray, fetching on a schedule, the notifications, files and starting with Windows. Logic
// that can be tested without Windows is in core.h.
//
// The WebView2 exists only while the window is open: closing the window hides it to the tray and
// closes the WebView2, so the app keeps watching for a few MB.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>
#include <wrl.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "WebView2.h"
#include "core.h"
#include "version.h"

#define WIDEN2(x) L##x
#define WIDEN(x) WIDEN2(x)

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClass[] = L"Weili920.WeatherQuakeAlert";
constexpr wchar_t kMutex[] = L"Local\\Weili920.WeatherQuakeAlert";
constexpr wchar_t kDataName[] = L"WeatherQuakeAlert";  // %LOCALAPPDATA%\WeatherQuakeAlert
constexpr COLORREF kBg = RGB(14, 17, 22);              // the page's background (--bg): no white flash
constexpr int kUiResource = 2;                         // res/app.rc
// Client sizes in CSS pixels: on first opening, and the smallest the page lays out well in.
constexpr int kStartW = 1060, kStartH = 720, kMinW = 760, kMinH = 520;

// Where the data comes from (base addresses ending in '/'; --api replaces both).
constexpr char kCwa[] = "https://opendata.cwa.gov.tw/";  // core::ForecastUrl, core::QuakeUrl
constexpr char kMoenv[] = "https://data.moenv.gov.tw/";  // core::AqiUrl
constexpr wchar_t kUa[] = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) weather-quake-alert/" WIDEN(APP_VERSION);
constexpr size_t kMaxBody = 16 << 20;
constexpr int kQuakeFew = 2, kQuakeMany = 10;  // reports asked for each time, and after a gap
constexpr size_t kMaxQuakes = 30;              // kept for the list

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"WeatherQuakeAlert";

constexpr UINT WM_APP_RUN = WM_APP + 1;   // lParam: a std::function<void()>* to run on the UI thread
constexpr UINT WM_APP_TRAY = WM_APP + 2;  // the tray icon's events
constexpr UINT WM_APP_SHOW = WM_APP + 3;  // another copy was started: show this one instead
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kTickTimer = 1;
constexpr UINT kTickMs = 5000;                       // how often core::NextAt is asked whether to fetch
constexpr long long kManualGap = 3 * core::kSecond;  // Refresh no sooner than this after the last fetch
enum : UINT { kMenuOpen = 1, kMenuRefresh, kMenuQuit };

// What this file says itself, in each UI language (src/ui.html's WORDS has the page's).
// {1}, {2}...: what core::Fill puts in.
struct Words {
  const char* lang;  // as the page names it
  const wchar_t *appName, *needRuntime, *noWebView;
  const wchar_t *menuOpen, *menuRefresh, *menuQuit;
  const char* tipEmpty;     // the tooltip without keys
  const char* weatherLine;  // {1} the county, {2} the weather, {3} the temperatures, {4} the chance of rain
  const char* aqiLine;      // {1} the AQI, {2} the status, {3} the station
  const char* quakeLine;    // {1} the time, {2} the magnitude, {3} the place
  const char* counties[22];      // core::kCounties as shown
  const char* aqiStatus[6];      // core::AqiLevel's names
  bool ownIntensity;             // intensities as CWA writes them (4級, 5弱); else 4, 5-
  const wchar_t *hereTitle, *hereBody;
  const char *testTitle, *testBody;  // the "Try a notification" button
  const char* cwaSite;               // CWA's home page in this language
  const char* aqiSite;               // MOENV's air quality page
  core::NoticeWords notice;
};
constexpr Words kEnglish{
    "en",
    L"Weather & Quake Alert",
    L"Weather & Quake Alert needs the Microsoft Edge WebView2 Runtime (built into Windows 11). Install it, then open Weather & Quake Alert again.",
    L"WebView2 couldn't start.",
    L"Open",
    L"Refresh now",
    L"Quit",
    "Weather & Quake Alert: open it to add your CWA key",
    "{1}: {2}, {3}\xC2\xB0" "C, rain {4}%",
    "AQI {1} {2} \xC2\xB7 {3}",
    "Quake {1} M{2} {3}",
    {"Keelung City", "Taipei City", "New Taipei City", "Taoyuan City", "Hsinchu City", "Hsinchu County", "Miaoli County", "Taichung City",
     "Changhua County", "Nantou County", "Yunlin County", "Chiayi City", "Chiayi County", "Tainan City", "Kaohsiung City", "Pingtung County",
     "Yilan County", "Hualien County", "Taitung County", "Penghu County", "Kinmen County", "Lienchiang County"},
    {"Good", "Moderate", "Unhealthy for sensitive groups", "Unhealthy", "Very unhealthy", "Hazardous"},
    false,
    L"Weather & Quake Alert is here",
    L"It keeps watching in the tray and tells you about earthquake reports, rain and the air. To quit, right-click this icon.",
    "Weather & Quake Alert",
    "This is how its notifications look.",
    "https://www.cwa.gov.tw/V8/E/",
    "https://airtw.moenv.gov.tw/ENG/",
    {"Earthquake M{2}, {1}", " \xC2\xB7 {1}: intensity {2}", "{1} \xC2\xB7 depth {2} km \xC2\xB7 strongest: {3}, {4}",
     "{2}% chance of rain in {1}", "{1}: {2}, {3}\xC2\xB0" "C", "Air at {1}: AQI {2}, {3}", "PM2.5 {1} \xCE\xBCg/m\xC2\xB3 \xC2\xB7 {2}",
     " \xC2\xB7 mainly {1}"}};
constexpr Words kChinese{
    "zh-TW",
    L"天氣地震通知",
    L"這個程式需要 Microsoft Edge WebView2 Runtime（Windows 11 已內建）。請先安裝，再重新開啟。",
    L"WebView2 無法啟動。",
    L"開啟視窗",
    L"立即更新",
    L"結束",
    "天氣地震通知：開啟視窗填入氣象署授權碼",
    "{1} {2} {3}\xC2\xB0" "C 降雨 {4}%",
    "AQI {1} {2}\xE3\x83\xBB{3}",
    "地震 {1} 規模 {2} {3}",
    {"基隆市", "臺北市", "新北市", "桃園市", "新竹市", "新竹縣", "苗栗縣", "臺中市", "彰化縣", "南投縣", "雲林縣",
     "嘉義市", "嘉義縣", "臺南市", "高雄市", "屏東縣", "宜蘭縣", "花蓮縣", "臺東縣", "澎湖縣", "金門縣", "連江縣"},
    {"良好", "普通", "對敏感族群不健康", "對所有族群不健康", "非常不健康", "危害"},
    true,
    L"天氣地震通知在這裡",
    L"會在系統匣繼續注意地震報告、降雨和空氣品質。要結束程式，在這個圖示按右鍵。",
    "天氣地震通知",
    "通知會像這樣出現。",
    "https://www.cwa.gov.tw/V8/C/",
    "https://airtw.moenv.gov.tw/",
    {"地震 規模 {2}\xE3\x83\xBB{1}", "\xE3\x83\xBB{1} {2}", "{1}\xE3\x83\xBB深度 {2} 公里\xE3\x83\xBB最大震度 {3} {4}",
     "{1} 降雨機率 {2}%", "{1} {2}，{3}\xC2\xB0" "C", "{1} 空氣品質 AQI {2}（{3}）", "PM2.5 {1} \xCE\xBCg/m\xC2\xB3\xE3\x83\xBB{2}",
     "\xE3\x83\xBB主要污染物 {1}"}};

// The pages a page button may open, by name (a report's own page is checked by its address).
constexpr char kCwaKeyPage[] = "https://opendata.cwa.gov.tw/user/authkey";
constexpr char kAqiKeyPage[] = "https://data.moenv.gov.tw/api-term";
constexpr char kReportPrefix[] = "https://scweb.cwa.gov.tw/";

HWND g_hwnd = nullptr;
HICON g_iconBig = nullptr, g_iconSmall = nullptr;
NOTIFYICONDATAW g_nid{};
std::wstring g_dir;      // DataDir(), or --data
bool g_test = false;     // --data: see wWinMain
bool g_showMax = false;  // the first ShowMain maximizes: it was maximized when last closed
std::string g_cwa = kCwa, g_moenv = kMoenv;
core::Settings g_cfg;
core::State g_state;
const Words* g_words = &kEnglish;

// Each kind of data: fetched on its own thread, on its own schedule.
struct Source {
  bool busy = false, again = false;  // again: asked for while busy (a setting changed)
  long long lastStart = 0, lastEnd = 0;
  std::string error;  // the last fetch's: "" fine, core's ("key", "parse", "county") or Get's ("timeout", "http:500"...)
};
Source g_weather, g_quake, g_aqi;
std::vector<core::Period> g_periods;
std::string g_periodsCounty;  // the county g_periods is of
bool g_rainQuiet = false;     // the user just picked the county: its rain is on screen, not told
std::vector<core::Quake> g_quakes;
std::vector<core::Site> g_sites;

ComPtr<ICoreWebView2Environment> g_env;
ComPtr<ICoreWebView2Controller> g_ctl;
ComPtr<ICoreWebView2> g_view;
unsigned g_viewGen = 0;  // bumped by StopView, so a WebView2 still being made is dropped
bool g_viewPending = false;
bool g_pageReady = false;  // the page said "ready"

void Fatal(const wchar_t* msg) { MessageBoxW(g_hwnd, msg, g_words->appName, MB_ICONERROR); }

int Scale(int css, UINT dpi) { return MulDiv(css, dpi, 96); }

std::wstring Wide(std::string_view s) {
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(len, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), len);
  return w;
}

std::string Utf8(std::wstring_view w) {
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(len, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), len, nullptr, nullptr);
  return s;
}

long long NowMs() {  // ms since 1970, as the page's Date.now()
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  const ULARGE_INTEGER u{{ft.dwLowDateTime, ft.dwHighDateTime}};
  return (long long)(u.QuadPart / 10000) - 11644473600000LL;
}

// Runs `f` on the UI thread: from a fetching thread, or after the WebView2 event that asked for
// it returns (dialogs and ShellExecute inside a WebView2 callback can hang).
void Defer(std::function<void()> f) {
  auto* p = new std::function<void()>(std::move(f));
  if (!PostMessageW(g_hwnd, WM_APP_RUN, 0, reinterpret_cast<LPARAM>(p))) delete p;
}

// The UI language Windows asks for: the top of the user's preferred languages (not the display
// language). Traditional Chinese for zh-Hant, zh-TW, zh-HK and zh-MO; English for anything else.
const Words& WindowsWords() {
  constexpr wchar_t kKey[] = L"Control Panel\\International\\User Profile";
  std::wstring top;
  DWORD size = 0;
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) == ERROR_SUCCESS &&
      size) {
    std::wstring list(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, kKey, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, list.data(), &size) ==
        ERROR_SUCCESS)
      top = list.c_str();  // the first of the list
  }
  if (top.empty()) {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0)) top = name;
  }
  const auto has = [&](const wchar_t* part) { return top.find(part) != std::wstring::npos; };
  const bool zh = top.rfind(L"zh", 0) == 0 && (top.size() == 2 || top[2] == L'-');
  return zh && !has(L"Hans") && (has(L"Hant") || has(L"-TW") || has(L"-HK") || has(L"-MO")) ? kChinese : kEnglish;
}

const Words& WordsFor(const std::string& setting) {
  if (setting == kEnglish.lang) return kEnglish;
  if (setting == kChinese.lang) return kChinese;
  return WindowsWords();
}

// A county and an intensity as this file shows them, in the UI language.
std::string CountyName(std::string_view county) {
  for (size_t i = 0; i < std::size(core::kCounties); i++)
    if (core::kCounties[i] == county) return g_words->counties[i];
  return std::string(county);
}
std::string IntensityName(std::string_view text) {
  if (g_words->ownIntensity) return std::string(text);
  static const char* const kShort[] = {"", "1", "2", "3", "4", "5-", "5+", "6-", "6+", "7"};
  const int r = core::IntensityRank(text);
  return r ? kShort[r] : std::string(text);
}
// A station's status: its level's name, or MOENV's words without an AQI ("設備維護").
std::string AqiStatus(const core::Site& s) {
  const int level = core::AqiLevel(s.aqi);
  return level >= 0 ? g_words->aqiStatus[level] : s.status;
}

// ---------- files ----------
// %LOCALAPPDATA%\WeatherQuakeAlert: settings.txt, state.txt, window.bin and WebView2's cache,
// away from the exe so it can sit anywhere on its own. Empty if Windows can't say.
std::wstring DataDir() {
  PWSTR base = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) dir = std::wstring(base) + L"\\" + kDataName;
  CoTaskMemFree(base);
  return dir;
}

std::string ReadAll(const std::wstring& path) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return {};
  std::string s;
  LARGE_INTEGER size;
  if (GetFileSizeEx(f, &size) && size.QuadPart < (1 << 24)) {
    s.resize((size_t)size.QuadPart);
    DWORD got = 0;
    if (!ReadFile(f, s.data(), (DWORD)s.size(), &got, nullptr) || got != s.size()) s.clear();
  }
  CloseHandle(f);
  return s;
}

// Writes through a temporary file, so the old file stays whole if this fails halfway.
// COPY_ALLOWED: started from inside an MSIX app (such as the Claude app), %LOCALAPPDATA% is
// redirected and a plain move fails with ERROR_NOT_SAME_DEVICE.
bool SaveData(const wchar_t* name, const void* data, size_t n) {
  if (g_dir.empty()) return false;
  CreateDirectoryW(g_dir.c_str(), nullptr);
  const std::wstring path = g_dir + L"\\" + name, tmp = path + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  DWORD put = 0;
  const bool ok = WriteFile(f, data, (DWORD)n, &put, nullptr) && put == n;
  CloseHandle(f);
  if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}

bool SaveText(const wchar_t* name, const std::string& s) { return SaveData(name, s.data(), s.size()); }

void SaveCfg() { SaveText(L"settings.txt", core::SaveSettings(g_cfg)); }
void SaveState() { SaveText(L"state.txt", core::SaveState(g_state)); }

void SavePlacement() {
  WINDOWPLACEMENT wp{sizeof wp};
  if (IsWindowVisible(g_hwnd) && GetWindowPlacement(g_hwnd, &wp)) SaveData(L"window.bin", &wp, sizeof wp);
}

// ---------- fetching (WinHTTP) ----------
struct Got {
  bool ok = false;
  std::string error;  // NetError's codes, or "badurl"
  std::string body;
};

// What went wrong, as a code the page words (its WORDS has e_<code>): "timeout", "dns", "connect",
// "tls", "key" (401 or 403: the key was refused), "http:<status>", "net:<error>".
std::string NetError(DWORD status, DWORD error) {
  if (status == 401 || status == 403) return "key";
  if (status) return "http:" + std::to_string(status);
  switch (error) {
    case ERROR_WINHTTP_TIMEOUT: return "timeout";
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "dns";
    case ERROR_WINHTTP_CANNOT_CONNECT:
    case ERROR_WINHTTP_CONNECTION_ERROR: return "connect";
    case ERROR_WINHTTP_SECURE_FAILURE:
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
    case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_CERT_WRONG_USAGE: return "tls";
  }
  return "net:" + std::to_string(error);
}

// GET `url` (http or https; redirects are followed). Runs on a fetching thread.
Got Get(const std::string& url) {
  Got r;
  const std::wstring w = Wide(url);
  wchar_t host[256], path[2048], extra[2048];
  URL_COMPONENTS uc{sizeof uc};
  uc.lpszHostName = host;
  uc.dwHostNameLength = ARRAYSIZE(host);
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = ARRAYSIZE(path);
  uc.lpszExtraInfo = extra;
  uc.dwExtraInfoLength = ARRAYSIZE(extra);
  if (!WinHttpCrackUrl(w.c_str(), (DWORD)w.size(), 0, &uc) || (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
    r.error = "badurl";
    return r;
  }
  std::wstring object = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
  if (object.empty()) object = L"/";
  DWORD status = 0, error = 0;
  HINTERNET s = WinHttpOpen(kUa, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (s) {
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 30000);
    DWORD dec = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(s, WINHTTP_OPTION_DECOMPRESSION, &dec, sizeof dec);
  }
  HINTERNET c = s ? WinHttpConnect(s, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0) : nullptr;
  HINTERNET q = c ? WinHttpOpenRequest(c, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                  : nullptr;
  constexpr wchar_t kHeaders[] = L"Accept: application/json, text/plain, */*\r\nCache-Control: no-cache\r\n";
  if (q && WinHttpSendRequest(q, kHeaders, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(q, nullptr)) {
    DWORD size = sizeof status;
    WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    for (DWORD n = 0; r.body.size() < kMaxBody && WinHttpQueryDataAvailable(q, &n) && n > 0;) {
      const size_t at = r.body.size();
      n = (DWORD)std::min<size_t>(n, kMaxBody - at);
      r.body.resize(at + n);
      DWORD got = 0;
      if (!WinHttpReadData(q, r.body.data() + at, n, &got)) {
        r.body.resize(at);
        error = GetLastError();
        break;
      }
      r.body.resize(at + got);
    }
  } else {
    error = GetLastError();
  }
  if (q) WinHttpCloseHandle(q);
  if (c) WinHttpCloseHandle(c);
  if (s) WinHttpCloseHandle(s);
  r.ok = status == 200 && !error;
  if (!r.ok) r.error = NetError(status == 200 ? 0 : status, error);
  return r;
}

// ---------- telling the user ----------
void PostJson(const std::string& json) {
  if (g_view && g_pageReady) g_view->PostWebMessageAsJson(Wide(json).c_str());
}

void Toast(const char* key, const std::string& arg = {}) { PostJson(std::string("{\"t\":\"toast\",\"key\":\"") + key + "\",\"arg\":" + core::JsonStr(arg) + "}"); }

// A tray notification. Under --data each is also written to notified.txt, for tests.
bool Notify(const std::string& title, const std::string& text) {
  NOTIFYICONDATAW n = g_nid;
  n.uFlags = NIF_INFO;
  wcsncpy_s(n.szInfoTitle, Wide(title).c_str(), _TRUNCATE);
  wcsncpy_s(n.szInfo, Wide(text.empty() ? " " : text).c_str(), _TRUNCATE);
  n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
  n.hBalloonIcon = g_iconBig;
  const bool ok = Shell_NotifyIconW(NIM_MODIFY, &n) != FALSE;
  if (g_test) {
    const std::string line = title + '\t' + text + '\t' + (ok ? "shown" : "failed") + '\n';
    SaveText(L"notified.txt", ReadAll(g_dir + L"\\notified.txt") + line);
  }
  return ok;
}

// ---------- tray ----------
// The forecast period going on now (or next), null if none.
const core::Period* NowPeriod() {
  if (g_periodsCounty != g_cfg.county) return nullptr;
  const long long now = NowMs();
  for (const core::Period& p : g_periods)
    if (p.end > now) return &p;
  return nullptr;
}

const core::Site* ShownSite() { return core::PickSite(g_sites, g_cfg.county, g_cfg.site); }

// The tooltip: the weather now, the air and the newest earthquake report.
std::wstring TrayTipText() {
  if (g_cfg.cwaKey.empty() && g_cfg.aqiKey.empty()) return Wide(g_words->tipEmpty);
  std::vector<std::string> lines;
  if (const core::Period* p = NowPeriod())
    lines.push_back(core::Fill(g_words->weatherLine, {CountyName(g_cfg.county), p->wx, core::Temps(*p), p->pop >= 0 ? std::to_string(p->pop) : "-"}));
  if (const core::Site* s = ShownSite(); s && s->aqi >= 0) lines.push_back(core::Fill(g_words->aqiLine, {std::to_string(s->aqi), AqiStatus(*s), s->name}));
  if (!g_quakes.empty()) {
    const core::Quake& q = g_quakes.front();
    lines.push_back(core::Fill(g_words->quakeLine, {core::TaiwanTimeText(q.origin), q.mag, q.place}));
  }
  return Wide(core::JoinTip(Utf8(g_words->appName), lines));
}

void TrayAdd() {
  g_nid = {sizeof g_nid};
  g_nid.hWnd = g_hwnd;
  g_nid.uID = kTrayId;
  g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  g_nid.uCallbackMessage = WM_APP_TRAY;
  g_nid.hIcon = g_iconSmall;
  wcsncpy_s(g_nid.szTip, TrayTipText().c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_ADD, &g_nid);
  g_nid.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

void TrayUpdate() {
  const std::wstring tip = TrayTipText();
  if (tip == g_nid.szTip) return;
  wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
  g_nid.uFlags = NIF_TIP | NIF_SHOWTIP;
  Shell_NotifyIconW(NIM_MODIFY, &g_nid);
  if (g_test) SaveText(L"tray.txt", Utf8(tip));  // what tests read
}

// ---------- the page ----------
// Starting with Windows: the Run key, or under --data autostart.txt in the data folder (tests
// leave the registry alone).
bool Autostart() {
  if (g_test) return !ReadAll(g_dir + L"\\autostart.txt").empty();
  return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

// Starts this exe, in the tray, when the user signs in to Windows.
bool SetAutostart(bool on) {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --tray";
  if (g_test) {
    if (on) return SaveText(L"autostart.txt", Utf8(cmd));
    const std::wstring f = g_dir + L"\\autostart.txt";
    return DeleteFileW(f.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND;
  }
  if (!on) {
    const LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
    return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND;
  }
  return RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) ==
         ERROR_SUCCESS;
}

void SendBoot() {
  PostJson("{\"t\":\"boot\",\"ui\":\"" + std::string(g_words->lang) + "\",\"version\":\"" APP_VERSION "\",\"settings\":" +
           core::SettingsJson(g_cfg) + ",\"autostart\":" + (Autostart() ? "true" : "false") + ",\"test\":" + (g_test ? "true" : "false") +
           "}");
}

long long NextWeather(long long now) { return core::NextAt(now, g_weather.lastStart, g_weather.error, core::kWeatherEvery); }
long long NextQuake(long long now) { return core::NextAt(now, g_quake.lastStart, g_quake.error, g_cfg.quakeEvery * core::kSecond); }
long long NextAqi(long long now) { return core::NextAt(now, g_aqi.lastStart, g_aqi.error, core::kAqiEvery); }

// A source's state for the page: {"busy":..,"lastEnd":..,"error":"..","next":..}.
std::string StatusJson(const Source& s, long long next) {
  return std::string("{\"busy\":") + (s.busy ? "true" : "false") + ",\"lastEnd\":" + std::to_string(s.lastEnd) + ",\"error\":" + core::JsonStr(s.error) +
         ",\"next\":" + std::to_string(next) + "}";
}
void PushWeather() {
  PostJson("{\"t\":\"weather\",\"county\":" + core::JsonStr(g_periodsCounty) + ",\"list\":" + core::ForecastJson(g_periods) +
           ",\"st\":" + StatusJson(g_weather, NextWeather(NowMs())) + "}");
}
void PushQuakes() { PostJson("{\"t\":\"quakes\",\"list\":" + core::QuakesJson(g_quakes) + ",\"st\":" + StatusJson(g_quake, NextQuake(NowMs())) + "}"); }
void PushAqi() { PostJson("{\"t\":\"aqi\",\"list\":" + core::SitesJson(g_sites) + ",\"st\":" + StatusJson(g_aqi, NextAqi(NowMs())) + "}"); }

// Each fetch on its own thread; the answer comes back to On...() on the UI thread. Without the
// key it needs a source isn't fetched.
void StartWeather();
void StartQuakes();
void StartAqi();

// Begins a fetch unless one is running (then it runs again after it). False: nothing to do.
bool Begin(Source& s, const std::string& key) {
  if (key.empty()) return false;
  if (s.busy) {
    s.again = true;
    return false;
  }
  s.busy = true;
  s.lastStart = NowMs();
  return true;
}
void Finish(Source& s, const std::string& error, void (*restart)()) {
  s.busy = false;
  s.lastEnd = NowMs();
  s.error = error;
  if (s.again) {
    s.again = false;
    restart();
  }
}

void OnWeather(std::string county, std::string error, std::vector<core::Period> periods) {
  if (error.empty() && county == g_cfg.county) {
    g_periods = std::move(periods);
    g_periodsCounty = county;
    if (const core::Period* p = core::RainDue(g_periods, NowMs(), g_cfg.rainMin, county, g_state.rainTold)) {
      g_state.rainTold = core::RainKey(county, *p);
      SaveState();
      const auto n = core::RainNotice(*p, CountyName(county), g_words->notice);
      if (!g_rainQuiet) Notify(n.first, n.second);
    }
    g_rainQuiet = false;
  }
  Finish(g_weather, county == g_cfg.county ? error : std::string(), StartWeather);
  TrayUpdate();
  PushWeather();
}
void StartWeather() {
  if (!Begin(g_weather, g_cfg.cwaKey)) return;
  PushWeather();
  std::thread([url = core::ForecastUrl(g_cwa, g_cfg.cwaKey, g_cfg.county), county = g_cfg.county] {
    const Got g = Get(url);
    std::vector<core::Period> periods;
    const std::string error = g.ok ? core::ParseForecast(g.body, county, periods) : g.error;
    Defer([county, error, periods = std::move(periods)]() mutable { OnWeather(county, error, std::move(periods)); });
  }).detach();
}

void OnQuakes(std::string error, std::vector<core::Quake> fresh) {
  if (!fresh.empty()) {
    const std::vector<size_t> tell = core::NewQuakes(fresh, g_state.seen, !g_state.quakesFetched, NowMs(), g_cfg.quakeMin, g_cfg.county);
    if (error.empty()) g_state.quakesFetched = true;
    SaveState();
    for (auto i = tell.rbegin(); i != tell.rend(); ++i) {  // the oldest first
      const auto n = core::QuakeNotice(fresh[*i], g_cfg.county, g_words->notice, CountyName, IntensityName);
      Notify(n.first, n.second);
    }
    g_quakes = core::MergeQuakes(std::move(fresh), g_quakes, kMaxQuakes);
  } else if (error.empty()) {
    g_state.quakesFetched = true;  // none at all: nothing to learn
    SaveState();
  }
  Finish(g_quake, error, StartQuakes);
  TrayUpdate();
  PushQuakes();
}
// Both datasets: the newest few, or more for the first fetch or after a gap (the PC slept).
void StartQuakes() {
  const long long gap = g_quake.lastEnd ? NowMs() - g_quake.lastEnd : core::kDay;
  if (!Begin(g_quake, g_cfg.cwaKey)) return;
  const int limit = g_quakes.empty() || gap > 30 * core::kMinute || !g_quake.error.empty() ? kQuakeMany : kQuakeFew;
  PushQuakes();
  std::thread([a = core::QuakeUrl(g_cwa, "E-A0015-001", g_cfg.cwaKey, limit), b = core::QuakeUrl(g_cwa, "E-A0016-001", g_cfg.cwaKey, limit)] {
    std::vector<core::Quake> all, part;
    std::string error;
    for (const std::string& url : {a, b}) {
      const Got g = Get(url);
      const std::string e = g.ok ? core::ParseQuakes(g.body, part) : g.error;
      if (e.empty()) all = core::MergeQuakes(std::move(all), part, kMaxQuakes);
      else if (error.empty()) error = e;
    }
    Defer([error, all = std::move(all)]() mutable { OnQuakes(error, std::move(all)); });
  }).detach();
}

void OnAqi(std::string error, std::vector<core::Site> sites) {
  if (error.empty()) {
    g_sites = std::move(sites);
    if (const core::Site* s = ShownSite()) {
      const std::string before = g_state.aqiOver;
      if (core::AqiDue(*s, g_cfg.aqiMin, g_state.aqiOver)) {
        const auto n = core::AqiNotice(*s, AqiStatus(*s), g_words->notice);
        Notify(n.first, n.second);
      }
      if (g_state.aqiOver != before) SaveState();
    }
  }
  Finish(g_aqi, error, StartAqi);
  TrayUpdate();
  PushAqi();
}
void StartAqi() {
  if (!Begin(g_aqi, g_cfg.aqiKey)) return;
  PushAqi();
  std::thread([url = core::AqiUrl(g_moenv, g_cfg.aqiKey)] {
    const Got g = Get(url);
    std::vector<core::Site> sites;
    const std::string error = g.ok ? core::ParseAqi(g.body, sites) : g.error;
    Defer([error, sites = std::move(sites)]() mutable { OnAqi(error, std::move(sites)); });
  }).detach();
}

// Every kTickMs: fetches what core::NextAt says is due. A timer, not a sleep, so the PC sleeping
// can't stall it.
void Tick() {
  const long long now = NowMs();
  if (!g_weather.busy && now >= NextWeather(now)) StartWeather();
  if (!g_quake.busy && now >= NextQuake(now)) StartQuakes();
  if (!g_aqi.busy && now >= NextAqi(now)) StartAqi();
  TrayUpdate();  // the forecast period moves on
}

// A key from the page: kept, and its sources fetched now.
void SetKey(bool cwa, const std::string& key) {
  if (!core::IsKeyText(key)) {
    Toast("keyBad");
    SendBoot();
    return;
  }
  (cwa ? g_cfg.cwaKey : g_cfg.aqiKey) = key;
  SaveCfg();
  if (cwa) {
    g_weather.lastStart = g_quake.lastStart = 0;
    g_weather.error = g_quake.error = "";
    if (key.empty()) {
      g_periods.clear();
      g_quakes.clear();
    }
    StartWeather();
    StartQuakes();
    PushWeather();
    PushQuakes();
  } else {
    g_aqi.lastStart = 0;
    g_aqi.error = "";
    if (key.empty()) g_sites.clear();
    StartAqi();
    PushAqi();
  }
  TrayUpdate();
  SendBoot();
}

void Open(const std::string& url) {
  if (g_test) {
    SaveText(L"opened.txt", url);  // tests don't open the user's browser
    return;
  }
  ShellExecuteW(nullptr, L"open", Wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// open:<what> from the page: a page named here, or an earthquake report's page on CWA's site.
void OpenNamed(const std::string& what) {
  if (what == "cwaKey") Open(kCwaKeyPage);
  else if (what == "aqiKey") Open(kAqiKeyPage);
  else if (what == "cwa") Open(g_words->cwaSite);
  else if (what == "aqi") Open(g_words->aqiSite);
  else if (what.rfind(kReportPrefix, 0) == 0 && what.find_first_of(" \"<>\\^`{|}") == std::string::npos) Open(what);
}

// Messages from the page, handled after the WebView2 event returns. A new verb: here and in the
// page's send() calls, and in docs/PLAN.md's message list.
void OnPage(const std::string& m) {
  const size_t colon = m.find(':');
  const std::string verb = m.substr(0, colon), arg = colon == std::string::npos ? "" : m.substr(colon + 1);
  if (verb == "ready") {
    g_pageReady = true;
    SendBoot();
    PushWeather();
    PushQuakes();
    PushAqi();
  } else if (verb == "lang") {
    g_cfg.lang = arg == "en" || arg == "zh-TW" ? arg : "auto";
    g_words = &WordsFor(g_cfg.lang);
    SaveCfg();
    SetWindowTextW(g_hwnd, g_words->appName);
    TrayUpdate();
    SendBoot();
  } else if (verb == "county") {
    if (arg != g_cfg.county && core::SetValue(g_cfg, "county", arg)) {
      g_cfg.site.clear();
      SaveCfg();
      g_rainQuiet = true;
      g_weather.lastStart = 0;  // its forecast now
      StartWeather();
      TrayUpdate();
    }
    SendBoot();
  } else if (verb == "site") {
    if (core::SetValue(g_cfg, "site", arg)) SaveCfg();
    TrayUpdate();
    SendBoot();
  } else if (verb == "cwaKey" || verb == "aqiKey") {
    SetKey(verb == "cwaKey", std::string(core::Trim(arg)));
  } else if (verb == "quakeMin" || verb == "rainMin" || verb == "aqiMin" || verb == "quakeEvery") {
    if (core::SetValue(g_cfg, verb, arg)) SaveCfg();
    SendBoot();
    PushQuakes();  // the next look moves
  } else if (verb == "refresh") {
    const long long now = NowMs();
    if (now - g_weather.lastStart >= kManualGap || !g_weather.error.empty()) StartWeather();
    if (now - g_quake.lastStart >= kManualGap || !g_quake.error.empty()) StartQuakes();
    if (now - g_aqi.lastStart >= kManualGap || !g_aqi.error.empty()) StartAqi();
  } else if (verb == "notifyTest") {
    if (!Notify(g_words->testTitle, g_words->testBody)) Toast("notifyFail");
  } else if (verb == "autostart") {
    if (!SetAutostart(arg == "1")) Toast("autostartFail");
    SendBoot();
  } else if (verb == "open") {
    OpenNamed(arg);
  } else if (verb == "quit") {
    DestroyWindow(g_hwnd);
  }
}

HRESULT OnPageMessage(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* e) {
  LPWSTR raw = nullptr;
  if (FAILED(e->TryGetWebMessageAsString(&raw)) || !raw) return S_OK;
  std::string m = Utf8(raw);
  CoTaskMemFree(raw);
  Defer([m = std::move(m)] { OnPage(m); });
  return S_OK;
}

// Only text fields get a context menu (cut, copy, paste), as in a native app.
HRESULT OnContextMenu(ICoreWebView2*, ICoreWebView2ContextMenuRequestedEventArgs* e) {
  ComPtr<ICoreWebView2ContextMenuTarget> target;
  BOOL editable = FALSE;
  if (SUCCEEDED(e->get_ContextMenuTarget(&target))) target->get_IsEditable(&editable);
  if (!editable) e->put_Handled(TRUE);
  return S_OK;
}

// The page stays the page: no new windows, no navigating away (a link opens nothing here).
HRESULT OnNewWindow(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* e) {
  e->put_Handled(TRUE);
  return S_OK;
}

HRESULT OnNavigationStarting(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* e) {
  LPWSTR uri = nullptr;
  if (SUCCEEDED(e->get_Uri(&uri)) && uri) {
    if (wcsncmp(uri, L"http", 4) == 0 || wcsncmp(uri, L"file:", 5) == 0) e->put_Cancel(TRUE);
    CoTaskMemFree(uri);
  }
  return S_OK;
}

// The page, decoded from the UTF-8 resource.
std::wstring LoadUi() {
  HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(kUiResource), RT_RCDATA);
  HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
  const char* p = mem ? static_cast<const char*>(LockResource(mem)) : nullptr;
  if (!p) return {};
  int n = (int)SizeofResource(nullptr, res);
  if (n >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0) {
    p += 3;
    n -= 3;
  }
  return Wide(std::string_view(p, n));
}

void OnController(HRESULT hr, ICoreWebView2Controller* raw) {
  if (SUCCEEDED(hr) && raw) {
    g_ctl = raw;
    g_ctl->get_CoreWebView2(&g_view);
  }
  if (!g_view) {
    Fatal(g_words->noWebView);
    DestroyWindow(g_hwnd);
    return;
  }
  ComPtr<ICoreWebView2Controller2> c2;
  if (SUCCEEDED(g_ctl.As(&c2))) c2->put_DefaultBackgroundColor({255, GetRValue(kBg), GetGValue(kBg), GetBValue(kBg)});
  ComPtr<ICoreWebView2Controller4> c4;
  if (SUCCEEDED(g_ctl.As(&c4))) c4->put_AllowExternalDrop(FALSE);  // a dropped file would replace the page
  ComPtr<ICoreWebView2Settings> s;
  if (SUCCEEDED(g_view->get_Settings(&s))) {
    s->put_AreDevToolsEnabled(FALSE);
    s->put_IsStatusBarEnabled(FALSE);
    s->put_IsZoomControlEnabled(FALSE);
    ComPtr<ICoreWebView2Settings3> s3;  // no F5, Ctrl+F, Ctrl+P...; copy and paste still work
    if (SUCCEEDED(s.As(&s3))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
  }
  EventRegistrationToken token;
  ComPtr<ICoreWebView2_11> v11;
  if (SUCCEEDED(g_view.As(&v11)))
    v11->add_ContextMenuRequested(Callback<ICoreWebView2ContextMenuRequestedEventHandler>(OnContextMenu).Get(), &token);
  g_view->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(OnPageMessage).Get(), &token);
  g_view->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(OnNewWindow).Get(), &token);
  g_view->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(OnNavigationStarting).Get(), &token);
  RECT rc;
  GetClientRect(g_hwnd, &rc);
  g_ctl->put_Bounds(rc);
  g_view->NavigateToString(LoadUi().c_str());
  g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

void NoRuntime() {
  Fatal(g_words->needRuntime);
  DestroyWindow(g_hwnd);
}

// Makes the WebView2 (environment, then controller) unless it is there or on its way.
void StartView() {
  if (g_ctl || g_viewPending) return;
  g_viewPending = true;
  const unsigned gen = ++g_viewGen;
  const HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
      nullptr, g_dir.empty() ? nullptr : g_dir.c_str(), nullptr,
      Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
          [gen](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (gen != g_viewGen) return S_OK;  // closed meanwhile
            if (SUCCEEDED(hr) && env) {
              g_env = env;
              hr = env->CreateCoreWebView2Controller(
                  g_hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                              [gen](HRESULT hr, ICoreWebView2Controller* c) -> HRESULT {
                                if (gen != g_viewGen) {
                                  if (c) c->Close();
                                  return S_OK;
                                }
                                g_viewPending = false;
                                OnController(hr, c);
                                return S_OK;
                              })
                              .Get());
            }
            if (FAILED(hr) || !env) {
              g_viewPending = false;
              NoRuntime();
            }
            return S_OK;
          })
          .Get());
  if (FAILED(hr)) {
    g_viewPending = false;
    NoRuntime();
  }
}

// Closes the WebView2: its processes end, and the app is down to this one.
void StopView() {
  ++g_viewGen;
  g_viewPending = false;
  g_pageReady = false;
  if (g_ctl) g_ctl->Close();
  g_ctl.Reset();
  g_view.Reset();
  g_env.Reset();
}

void ShowMain() {
  if (!IsWindowVisible(g_hwnd)) {
    ShowWindow(g_hwnd, g_showMax ? SW_SHOWMAXIMIZED : SW_SHOW);
    g_showMax = false;
  }
  if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
  StartView();
}

// The close button: to the tray, where the app keeps watching. The first time, a notification
// says so.
void HideMain() {
  SavePlacement();
  ShowWindow(g_hwnd, SW_HIDE);
  StopView();
  if (!g_cfg.trayTip) {
    g_cfg.trayTip = true;
    SaveCfg();
    Notify(Utf8(g_words->hereTitle), Utf8(g_words->hereBody));
  }
}

void TrayMenu(int x, int y) {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, kMenuOpen, g_words->menuOpen);
  AppendMenuW(m, MF_STRING, kMenuRefresh, g_words->menuRefresh);
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, kMenuQuit, g_words->menuQuit);
  SetMenuDefaultItem(m, kMenuOpen, FALSE);
  SetForegroundWindow(g_hwnd);  // so the menu closes when the user clicks elsewhere
  const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
  const int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align, x, y, g_hwnd, nullptr);
  PostMessageW(g_hwnd, WM_NULL, 0, 0);
  DestroyMenu(m);
  if (cmd == kMenuOpen) ShowMain();
  if (cmd == kMenuRefresh) OnPage("refresh");
  if (cmd == kMenuQuit) DestroyWindow(g_hwnd);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  if (m == taskbarCreated && taskbarCreated) {  // Explorer restarted: the tray icon is gone
    TrayAdd();
    return 0;
  }
  switch (m) {
    case WM_APP_RUN: {
      const std::unique_ptr<std::function<void()>> f(reinterpret_cast<std::function<void()>*>(l));
      (*f)();
      return 0;
    }
    case WM_APP_TRAY:
      switch (LOWORD(l)) {
        case NIN_BALLOONUSERCLICK:
        case NIN_SELECT:
        case NIN_KEYSELECT: ShowMain(); break;
        case WM_CONTEXTMENU: TrayMenu((short)LOWORD(w), (short)HIWORD(w)); break;
      }
      return 0;
    case WM_APP_SHOW:
      ShowMain();
      return 0;
    case WM_TIMER:
      if (w == kTickTimer) Tick();
      return 0;
    case WM_SIZE:
      if (g_ctl) {
        g_ctl->put_IsVisible(w != SIZE_MINIMIZED);
        RECT rc;
        GetClientRect(h, &rc);
        g_ctl->put_Bounds(rc);
      }
      return 0;
    case WM_MOVE:  // keeps the page's popups (a select's list) by the window
      if (g_ctl) g_ctl->NotifyParentWindowPositionChanged();
      return 0;
    case WM_SETFOCUS:
      if (g_ctl) g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
      return 0;
    case WM_GETMINMAXINFO: {
      const UINT dpi = GetDpiForWindow(h);
      RECT r{0, 0, Scale(kMinW, dpi), Scale(kMinH, dpi)};
      AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {r.right - r.left, r.bottom - r.top};
      return 0;
    }
    case WM_DPICHANGED: {
      const RECT* r = reinterpret_cast<const RECT*>(l);
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE:
      HideMain();
      return 0;
    case WM_ENDSESSION:
      if (w) SavePlacement();
      return 0;
    case WM_DESTROY:
      KillTimer(h, kTickTimer);
      SavePlacement();
      StopView();
      Shell_NotifyIconW(NIM_DELETE, &g_nid);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  // --tray: started with Windows, so stay in the tray. For tests: --data <folder> keeps everything
  // there (starting with Windows too: autostart.txt), writes notifications to notified.txt, the
  // tray's tooltip to tray.txt and links to opened.txt, and runs alongside a normal copy; with
  // it, --api <url> fetches everything from a test server (a base address ending in '/').
  int argc = 0;
  bool trayOnly = false;
  std::wstring api;
  if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
    for (int i = 1; i < argc; i++)
      if (wcscmp(argv[i], L"--tray") == 0) {
        trayOnly = true;
      } else if (wcscmp(argv[i], L"--data") == 0 && i + 1 < argc) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(argv[++i], MAX_PATH, full, nullptr)) g_dir = full;
        g_test = true;
      } else if (wcscmp(argv[i], L"--api") == 0 && i + 1 < argc) {
        api = argv[++i];
      }
    LocalFree(argv);
  }
  if (g_test && !api.empty()) g_cwa = g_moenv = Utf8(api);

  // One copy at a time: a second start shows the first one's window.
  if (!g_test) {
    CreateMutexW(nullptr, FALSE, kMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
      if (HWND other = FindWindowW(kClass, nullptr)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(other, &pid);
        AllowSetForegroundWindow(pid);
        PostMessageW(other, WM_APP_SHOW, 0, 0);
      }
      return 0;
    }
  }
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

  if (g_dir.empty()) g_dir = DataDir();
  if (!g_dir.empty()) {
    g_cfg = core::LoadSettings(ReadAll(g_dir + L"\\settings.txt"));
    g_state = core::LoadState(ReadAll(g_dir + L"\\state.txt"));
  }
  g_words = &WordsFor(g_cfg.lang);

  g_iconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
  g_iconSmall =
      (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = g_iconBig;
  wc.hIconSm = g_iconSmall;
  wc.hbrBackground = CreateSolidBrush(kBg);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);

  // Centered in the primary monitor's work area, shrunk to fit it.
  const UINT dpi = GetDpiForSystem();
  RECT r{0, 0, Scale(kStartW, dpi), Scale(kStartH, dpi)};
  AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
  RECT work{0, 0, r.right - r.left, r.bottom - r.top};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  const int w = std::min<int>(r.right - r.left, work.right - work.left);
  const int h = std::min<int>(r.bottom - r.top, work.bottom - work.top);
  g_hwnd = CreateWindowExW(0, kClass, g_words->appName, WS_OVERLAPPEDWINDOW, work.left + (work.right - work.left - w) / 2,
                           work.top + (work.bottom - work.top - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
  if (!g_hwnd) return 1;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
  COLORREF caption = kBg;  // Windows 11: the title bar takes the page's color; ignored on Windows 10
  DwmSetWindowAttribute(g_hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);

  // Where it was last closed (Windows pulls it onto a screen if that one is gone), still hidden.
  const std::string place = g_dir.empty() ? std::string() : ReadAll(g_dir + L"\\window.bin");
  WINDOWPLACEMENT wp{};
  if (place.size() == sizeof wp) std::memcpy(&wp, place.data(), sizeof wp);
  if (wp.length == sizeof wp) {
    g_showMax = wp.showCmd == SW_SHOWMAXIMIZED;
    wp.showCmd = SW_HIDE;
    wp.flags = 0;
    SetWindowPlacement(g_hwnd, &wp);
  }

  TrayAdd();
  if (!g_test && Autostart()) SetAutostart(true);  // follows the exe if it was moved
  SetTimer(g_hwnd, kTickTimer, kTickMs, nullptr);
  Tick();  // the first fetches, now
  if (!trayOnly || g_cfg.cwaKey.empty()) ShowMain();  // without a key there is nothing to watch yet

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return (int)msg.wParam;
}
