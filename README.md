# weather-quake-alert

A small Windows tray app with the 36-hour forecast and the air quality of your county in Taiwan,
and the Central Weather Administration's earthquake reports. It tells you when a report says your
county felt a quake, when rain is likely and when the air turns bad. The interface is in English
or Traditional Chinese (天氣地震通知), following Windows.

- **One exe, nothing installed.** About 390 KB, using the WebView2 that ships with Windows 11.
- **Earthquake reports.** CWA's numbered and small-area reports, newest first, with the intensity
  in your county and the strongest; a notification when your county felt it (or every report, or
  only from intensity 2, 3, 4 or 5-). Reports come minutes after a quake: for early warnings, rely
  on your phone.
- **The forecast.** CWA's 36-hour forecast for your county: weather, temperatures, chance of rain
  and comfort, and a notification when rain is likely (30 to 90 %, your choice).
- **Air quality.** The AQI of a station in your county with PM2.5, PM10 and ozone, and a
  notification when it reaches "unhealthy for sensitive groups" (or a level you pick).
- **In the tray.** Hover for the weather, the air and the latest report; closing the window keeps
  it there, still watching. It can start with Windows.
- **Your own free keys.** The data is CWA's and MOENV's open data, fetched with keys you get for
  free; nothing else is sent anywhere.

## Use

1. Download `weather-quake-alert.exe` from [Releases](../../releases) and run it.
2. Get a free authorization key from CWA: sign up at
   [CWA's open data platform](https://opendata.cwa.gov.tw/user/authkey), sign in, and copy the
   key under 取得授權碼 ("get authorization key"). Paste it in the settings that open on first
   start, and pick your county at the top.
3. Optional, for air quality: get a free API key from
   [MOENV's environmental data platform](https://data.moenv.gov.tw/api-term) and paste it too.
4. Pick which notifications you want in Settings. Click a report to open its page on CWA's site.
5. Close the window to keep it in the tray. Right-click the tray icon to quit.

Windows SmartScreen may warn about an unknown publisher the first time, because the exe isn't
signed. Click "More info", then "Run anyway".

The settings (with your keys) and what it has told you about are kept in
`%LOCALAPPDATA%\WeatherQuakeAlert`. To uninstall, turn off "Start with Windows" (or quit the app
from its tray icon), then delete the exe and that folder.

**Requirements:** Windows 10 or 11 (x64) with the
[Microsoft Edge WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/).
Windows 11 already has it.

## How it works

The forecast comes from CWA's open data `F-C0032-001` (asked every hour), the earthquake reports
from `E-A0015-001` and `E-A0016-001` (every 2 minutes by default, only the newest few), and the
air quality from MOENV's `aqx_p_432` (every 30 minutes). Each report, rain period and bad-air spell
is told once, also across restarts; reports older than 12 hours (after the PC was off) are not.
See [docs/PLAN.md](docs/PLAN.md) for the details.

## Build

You need Visual Studio 2022 or later, or just the Build Tools, with the
**Desktop development with C++** workload. Then run:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1        # out\weather-quake-alert.exe
powershell -ExecutionPolicy Bypass -File build.ps1 -Test  # tests of src\core.h
node tests/core.test.js                                   # tests of the page's logic
```

The script downloads the WebView2 SDK from nuget.org into `third_party\` the first time. The icon
is drawn by `tools\make-icon.ps1`. `node tools/fake-api.mjs` stands in for CWA and MOENV when
testing the exe (see the comment at its top); the JSON files in `tests\` are real answers of
their open data.

## Disclaimer

This is an unofficial tool, not made or endorsed by the Central Weather Administration or the
Ministry of Environment. The data comes from their open data and may lag or be missing.
Earthquake reports are not early warnings: rely on your phone's alerts (國家級警報) for those.
