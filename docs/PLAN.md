# weather-quake-alert — plan

A Windows tray app with the 36-hour forecast and the air quality of the user's county, and the
Central Weather Administration's (CWA) earthquake reports, with a notification for a report the
county felt, a likely rain and bad air. Reports, not early warnings: those come to phones. The
data is CWA's and the Ministry of Environment's (MOENV) open data, fetched with the user's own
free keys. Fetching, the schedule, the tray and the notifications are in C++ (`src/main.cpp`,
`src/core.h`); the window is a WebView2 page (`src/ui.html`) that exists only while it is open.

## v0.1 (2026-12-18)

### Keys
- CWA's open data needs an authorization key (`CWA-…`): free, from
  <https://opendata.cwa.gov.tw/user/authkey> after signing up. The forecast and the earthquake
  reports need it. MOENV's needs an API key (a UUID): free, from
  <https://data.moenv.gov.tw/api-term>. Only the air quality needs it; it is optional.
- Without the CWA key the window opens on first start with the settings drawer showing, its key
  box focused; the forecast and report cards say what is missing, with a button to the box.
- A key is 8–80 letters, digits, `-` or `_` (`core::IsKeyText`). Saved, it is kept in
  `settings.txt` and its sources are fetched at once. The page only ever gets `…` and the last 4
  characters (`core::MaskKey`); "Remove" clears a key and its data.
- Under the box: "Not set", "Saved: …ABCD", "Saved …ABCD: it works" after a good fetch, or "The
  key was refused" (CWA answers 401 `Authorization key is not correct.`; MOENV answers 200 with
  the text `api_key 不存在。`). A refused key is asked again after an hour, or when it changes.

### The county
- The 22 counties and cities as CWA and MOENV write them (臺, not 台), `core::kCounties`, shown
  in English or Chinese (`COUNTIES` in the page, `Words::counties` in main.cpp). Default 臺北市.
- Changing it fetches its forecast at once, picks its first air station, and marks the earthquake
  reports by its intensity. Its rain then shows on screen without a notification.

### The forecast (CWA F-C0032-001)
- `api/v1/rest/datastore/F-C0032-001?Authorization=<key>&format=JSON&locationName=<county>`:
  three 12-hour periods, each with `Wx` (weather words and a code), `PoP` (chance of rain, %),
  `MinT` / `MaxT` (°C) and `CI` (comfort words). `core::ParseForecast` takes the `Wx` periods
  and the other elements' values by start time (`"2026-11-14 18:00:00"`, Taiwan time).
- Fetched every hour (CWA updates it four times a day). The window shows the periods not over
  yet: a name by the start ("Tonight" / 今晚, "Tomorrow" / 明天白天, "12/20 night"), a picture from
  the weather words (`wxIcon`: snow, thunder, rain, fog, clear, overcast, cloudy; the moon on a
  clear night), the words, `12–18°`, the chance of rain with a bar, and the comfort words.

### Earthquake reports (CWA E-A0015-001 and E-A0016-001)
- `E-A0015-001` (numbered reports) and `E-A0016-001` (small-area ones, all numbered `<year>000`)
  with `&limit=N`: 10 the first time, after an error or after 30 minutes without a fetch (the PC
  slept), 2 otherwise, to keep the traffic small (a report with its stations is ~20 KB).
- `core::ParseQuakes` keeps the origin time (the report's id), magnitude, depth, the location
  (spaces squeezed) and its place (the `(位於…)` part: 臺灣東部海域, 花蓮縣秀林鄉), the report
  color, CWA's page (https only) and each county's intensity from `Intensity.ShakingArea`. The
  "最大震度N級地區" rows (counties joined with 、) are used only when a report has no county rows.
- Intensities rank 1級..4級, 5弱, 5強, 6弱, 6強, 7級 (`core::IntensityRank`: 1–9). English shows
  them as 1–4, 5-, 5+, 6-, 6+, 7.
- The list keeps the newest 30 of both, newest first: the magnitude in a box edged with the report
  color, the depth, time, place, the county's intensity ("臺北市 2級", amber from 3, red from 5弱,
  or "not felt") and the strongest. A click opens the report's page on `scweb.cwa.gov.tw`.
- Looked for every 1, 2 (default), 5 or 10 minutes.

### Air quality (MOENV aqx_p_432)
- `https://data.moenv.gov.tw/api/v2/aqx_p_432?api_key=<key>&format=JSON&limit=1000`: every
  station's latest hour (`{"records":[{"sitename","county","aqi","status","pollutant","pm2.5",
  "pm10","o3","publishtime":"2026/10/23 13:00:00",...}]}`). Fetched every 30 minutes.
- The station shown: the one picked if it is in the county, else the county's first with an AQI,
  else its first (`core::PickSite`); the card has a list of the county's stations.
- The AQI in a ring colored by its level (`core::AqiLevel`: good 0–50, moderate –100, unhealthy
  for sensitive groups –150, unhealthy –200, very unhealthy –300, hazardous), the level's name
  (MOENV's words only when there is no AQI, such as 設備維護), PM2.5, PM10, O₃, the main
  pollutant and when it was measured.

### Notifications
- Earthquake reports (`core::NewQuakes`): off, every report, or the county felt it at least 1級
  (default), 2級, 3級, 4級 or 5弱. A report is told once (`state.txt` keeps the newest 200 origin
  times seen), only if it happened in the last 12 hours, oldest first. The first fetch ever only
  learns what is there. Title "地震 規模 5.1・花蓮縣秀林鄉・臺北市 3級" / "Earthquake M5.1,
  花蓮縣秀林鄉 · Taipei City: intensity 3"; text: time, depth, the strongest county.
- Rain (`core::RainDue`): when the period going on (or next) has a chance of rain of at least
  30, 50, 70 (default) or 90 %, once per county and period. Off possible.
- Air (`core::AqiDue`): when the shown station's AQI reaches 101 (default), 151 or 201; once
  while it stays there, again after it drops below. Off possible.
- "Try" in the settings shows a sample notification. Notifications are tray balloons (Windows
  shows them as toasts); clicking one opens the window.

### The tray
- The app's icon (a white cloud over an amber seismograph line, `tools/make-icon.ps1`).
- The tooltip: the app's name, the county's weather now ("臺北市 陰短暫陣雨 12–18°C 降雨 80%"),
  the air ("AQI 45 良好・中山") and the newest report ("地震 12/18 11:25 規模 5.1 花蓮縣秀林鄉"),
  as many as fit in 127 characters; without keys, a line asking for the CWA key.
- Click: the window. Right-click: Open, Refresh now, Quit. Closing the window hides it to the
  tray and closes the WebView2; the first time a notification says the app is still there.
- `--tray` (starting with Windows) stays in the tray, unless there is no CWA key yet.

### Settings and files
- `%LOCALAPPDATA%\WeatherQuakeAlert`: `settings.txt` (`lang`, `county`, `site`, `cwaKey`,
  `aqiKey`, `quakeMin`, `rainMin`, `aqiMin`, `quakeEvery`, `trayTip`; unknown keys are ignored),
  `state.txt` (`quakes 1` once reports were fetched, `seen <ms>`, `rain <county>|<start ms>`,
  `aqi <station>`), `window.bin` and WebView2's `EBWebView\`.
- Language: Same as Windows (the first of the preferred languages: Traditional Chinese for
  zh-Hant, zh-TW, zh-HK, zh-MO), English or 繁體中文. CWA's and MOENV's own words (weather,
  places, pollutants) stay in Chinese.
- Start with Windows: `HKCU\…\Run\WeatherQuakeAlert` = `"<exe>" --tray`, moved along if the exe
  moves.
- A failed fetch is tried again after 5 minutes (or at its usual pace if sooner). Refresh asks
  everything again (not within 3 seconds of the last).

### For tests
- `--data <folder>` keeps everything there and runs beside a normal copy; notifications are also
  written to `notified.txt`, the tooltip to `tray.txt`, links to `opened.txt` (not opened), and
  starting with Windows to `autostart.txt` (not the registry).
- `--api <base url>` (with `--data`) fetches everything from `node tools/fake-api.mjs <port>
  <state.json> [log]`, which answers with the real answers in `tests/` and refuses other keys as
  CWA and MOENV do; state.json adds reports, sets the first period's rain and stations' AQI.
- Not checked against the live services with a real key (none was available): the formats come
  from real answers (forecast 2026-11, reports 2026-12, air 2023 and 2026-10) and both services'
  refusals were seen live.

### Messages between the page and main.cpp
Page → main.cpp (strings, `verb:arg`):
- `ready`, `lang:<auto|en|zh-TW>`, `county:<county>`, `site:<station>`
- `cwaKey:<key>`, `aqiKey:<key>` (empty: remove)
- `quakeMin:<-1..5>`, `rainMin:<0|30|50|70|90>`, `aqiMin:<0|101|151|201>`, `quakeEvery:<60|120|300|600>`
- `refresh`, `notifyTest`, `autostart:<0|1>`, `quit`
- `open:<cwaKey|aqiKey|cwa|aqi|https://scweb.cwa.gov.tw/…>`

main.cpp → page (JSON):
- `{"t":"boot","ui","version","settings":{lang,county,site,cwaKey,aqiKey (masked),quakeMin,rainMin,aqiMin,quakeEvery},"autostart","test"}`
- `{"t":"weather","county","list":[{start,end,wx,code,pop,min,max,ci}],"st"}`
- `{"t":"quakes","list":[{origin,no,place,loc,mag,depth,color,web,areas:[[county,text,rank]]}],"st"}`
- `{"t":"aqi","list":[{name,county,aqi,status,pollutant,pm25,pm10,o3,time}],"st"}`
- `st` = `{"busy","lastEnd","error","next"}`; `error` is "" or `key`, `parse`, `county`,
  `timeout`, `dns`, `connect`, `tls`, `http:<status>`, `net:<code>`
- `{"t":"toast","key","arg"}`: `keyBad`, `autostartFail`, `notifyFail`
