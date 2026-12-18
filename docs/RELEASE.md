First release of Weather & Quake Alert (天氣地震通知), a small Windows tray app with Taiwan's weather, air quality and earthquake reports.

- The Central Weather Administration's earthquake reports, newest first, with the intensity in your county; a notification when your county felt one (or every report, or from intensity 2, 3, 4 or 5-)
- CWA's 36-hour forecast for your county, and a notification when rain is likely (30 to 90 %)
- The air quality of a station in your county (AQI, PM2.5, PM10, ozone), and a notification when it turns unhealthy
- A tray icon whose tooltip has the weather, the air and the latest report; closing the window keeps it watching; it can start with Windows
- English or Traditional Chinese, following Windows
- One exe of about 390 KB, nothing installed

It needs your own free keys: a CWA authorization key (https://opendata.cwa.gov.tw/user/authkey) for the forecast and the reports, and optionally a MOENV API key (https://data.moenv.gov.tw/api-term) for the air quality. Earthquake reports come minutes after a quake: they are not early warnings.

Download `weather-quake-alert.exe` and run it. It needs Windows 10 or 11 (x64) with the Microsoft Edge WebView2 Runtime, which Windows 11 already has. Windows SmartScreen may warn about an unknown publisher because the exe isn't signed: click "More info", then "Run anyway".
