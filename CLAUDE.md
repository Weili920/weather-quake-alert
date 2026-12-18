# 天氣地震通知（weather-quake-alert）

系統匣的天氣、空品、地震報告通知：中央氣象署（CWA）的 36 小時預報和地震報告、環境部（MOENV）的空氣品質，用使用者自己申請的免費授權碼抓。地震報告不是地震速報。功能與規則見 [docs/PLAN.md](docs/PLAN.md)。共用規則在上層的 `CLAUDE.md`，並行開發規則在 `../.automation/README.md`；這裡只寫本專案的結構和例外。

## 結構
- `src/core.h`：純邏輯，`tests/core_test.cpp` 測
  - 自寫的 JSON 解析（`ParseJson`／`JValue`），預報 `ParseForecast`、地震 `ParseQuakes`／`MergeQuakes`、空品 `ParseAqi`／`PickSite`
  - 通知判斷 `NewQuakes`（看過的發震時間存在 `state.txt`，第一次抓只記錄）、`RainDue`、`AqiDue`，通知文字 `QuakeNotice`／`RainNotice`／`AqiNotice`
  - `settings.txt`（`Settings`）、`state.txt`（`State`）、排程 `NextAt`、網址 `ForecastUrl`／`QuakeUrl`／`AqiUrl`
  - 縣市 `kCounties`：頁面的 `COUNTIES` 和 main.cpp 的 `Words::counties` 要同順序（頁面測試會比對）
- `src/main.cpp`：從 tw-stock-tray 改來；三個來源（`g_weather`、`g_quake`、`g_aqi`）各自一條執行緒、各自排程
- `src/ui.html`：純函式區 `// ---------- core (pure: no DOM) ----------` 到 `// ---------- page ----------`，`tests/core.test.js` 測（別改這兩行）
  - `aqiLevel`、`pickSite`、`intensityRank`、`areaOf`／`maxArea` 要和 core.h 一致
  - 設定在右側抽屜（`#drawer`）；沒有氣象署授權碼時第一次開啟會自動打開
- `tests/*.json`：CWA、MOENV 的真實回應（裁剪過；MOENV 檔裡別人的 api_key 已換成全 0）
- `tools/fake-api.mjs`：本機假的 CWA 和 MOENV，測實際 exe 用
- 資料在 `%LOCALAPPDATA%\WeatherQuakeAlert`：`settings.txt`（含授權碼）、`state.txt`、`window.bin`、`EBWebView\`

## 資料來源
- 兩邊都要授權碼：CWA 不帶或錯誤回 401 `Authorization key is not correct.`；MOENV 錯誤回 200 純文字 `api_key 不存在。`（2026-12-18 實測）。這台沒有真的授權碼，正確授權碼的實際請求沒測過；格式依 GitHub 上別人存下的真實回應（`tests/` 的檔案）
- 小區域地震報告（E-A0016-001）的編號都是 `<年>000`（115000），所以用發震時間當識別
- `ShakingArea` 最後幾列是「最大震度N級地區」，`CountyName` 是用「、」接起來的多個縣市：只在沒有逐縣市資料時才用
- 地震報告一則連測站約 20 KB：平常只抓最新 2 則，第一次、出錯或隔 30 分鐘以上才抓 10 則

## 建置與驗證
- 建置 → `out\weather-quake-alert.exe`（約 390 KB）；視窗類別 `Weili920.WeatherQuakeAlert`
- 測試：`build.ps1 -Test`、`node tests/core.test.js`；整套 `tools/verify.ps1 -Name weather-quake-alert`
- `WM_CLOSE` 只縮到系統匣：用系統匣的「結束」、頁面的「結束程式」、遠端除錯 `send('quit')` 或結束行程
- 實際 exe 測試：`--data <暫存資料夾>`（`notified.txt`、`tray.txt`、`opened.txt`、`autostart.txt`）、`--api http://127.0.0.1:<port>/`（`node tools/fake-api.mjs <port> <state.json> [log]`，金鑰用 state.json 的 `cwaKey`／`aqiKey`；加 `quakes`、改 `pop`、`aqi` 再 `send('refresh')` 就能觸發通知）、遠端除錯。頁面狀態在 `B`（設定）、`WX`、`QK`、`AQ`
- 視窗隱藏後再顯示：`PostMessage(hwnd, WM_APP + 3)`
- 遠端除錯的連接埠若 IPv4 已被別的程式占用，WebView2 只會聽 `[::1]`：`/json/list` 回 `not found` 時換個埠（tw-stock-tray 測試踩過）

## 慣例
- 介面語言：英文和繁體中文（預設跟隨 Windows 慣用語言清單第一個，可切換）。頁面的字放 `WORDS`（兩種語言鍵要一致，測試會查頁面和 main.cpp 用到的字都在），main.cpp 的放 `Words`。CWA／MOENV 的資料文字（天氣、地名、污染物）維持中文
- 頁面不拿完整授權碼：只給 `MaskKey`（…＋末 4 碼）
- 介面和 README 要保留「地震報告不是地震速報，請以手機警報為準」
