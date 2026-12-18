# AGENTS.md

Project notes for coding agents. The full notes (in Traditional Chinese) are in [CLAUDE.md](CLAUDE.md);
the shared rules for every project here are in the parent folder's `CLAUDE.md`, and the rules for
parallel Codex/Claude work in `../.automation/README.md`.

- A C++ Win32 + WebView2 tray app: `build.ps1` -> `out\weather-quake-alert.exe`; `build.ps1 -Test` runs `tests/core_test.cpp`.
- `src/core.h` (no Windows API): a small JSON reader; CWA's forecast (`ParseForecast`) and
  earthquake reports (`ParseQuakes`, `MergeQuakes`, intensities), MOENV's air quality
  (`ParseAqi`, `PickSite`, `AqiLevel`), what to notify about (`NewQuakes`, `RainDue`, `AqiDue`) and
  its words, `settings.txt`, `state.txt`, the schedule (`NextAt`) and the URLs.
- `src/main.cpp`: window, tray, three sources (forecast, reports, air) fetched by WinHTTP on
  threads, notifications, start with Windows. The WebView2 exists only while the window is open,
  so scheduling and notifications stay in C++.
- `src/ui.html` is the whole window; its pure section (`periodLabel`, `wxIcon`, `aqiLevel`,
  `pickSite`, `intensityText`, `areaOf`...) is tested by `node tests/core.test.js`. The settings
  are a drawer (`#drawer`). The page never gets a whole key, only `MaskKey`'s `…ABCD`.
- Every word is in `WORDS.en` and `WORDS['zh-TW']` (page) and `kEnglish` / `kChinese` (main.cpp);
  error codes sent to the page need an `e_<code>` word. `COUNTIES` (page), `core::kCounties` and
  `Words::counties` keep the same order.
- UI language: English and Traditional Chinese, following Windows, switchable. CWA's and MOENV's
  own words stay in Chinese.
- `tests/*.json` are real answers of CWA's and MOENV's open data, trimmed.
- Real-exe tests: `--data <folder>` (notifications also logged to notified.txt, the tooltip to
  tray.txt, links to opened.txt instead of the browser, autostart.txt instead of the Run key),
  `--api <base url>` with `node tools/fake-api.mjs`, remote debugging. WM_CLOSE only hides to the
  tray: quit from the tray, the page's Quit or `send('quit')`.
