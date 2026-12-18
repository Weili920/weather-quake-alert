// Tests of src/core.h. Run from the repo root: powershell -ExecutionPolicy Bypass -File build.ps1 -Test
// The JSON files in tests/ are real answers of CWA's and MOENV's open data (trimmed).
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>

#include "core.h"

static int g_fail = 0, g_pass = 0;

#define CHECK(...)                                                      \
  do {                                                                  \
    if (__VA_ARGS__) {                                                  \
      g_pass++;                                                         \
    } else {                                                            \
      g_fail++;                                                         \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
    }                                                                   \
  } while (0)

using namespace core;

static std::string ReadFile(const char* path) {
  std::string s;
  if (FILE* f = std::fopen(path, "rb")) {
    char buf[4096];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) s.append(buf, n);
    std::fclose(f);
  }
  return s;
}

// ms since 1970 of a time in Taiwan.
static long long Tw(int y, int m, int d, int hh, int mm, int ss = 0) {
  return DaysFromCivil(y, m, d) * kDay + hh * kHour + mm * kMinute + ss * kSecond - kTaiwan;
}

static void TestText() {
  CHECK(Trim("  a b \r\n") == "a b");
  CHECK(Lines("a\nb\n").size() == 2 && Lines("").empty());
  const auto parts = Split("臺北市、新北市、基隆市", "、");
  CHECK(parts.size() == 3 && parts[1] == "新北市");
  CHECK(Split("a", "、").size() == 1);
  CHECK(Squeeze("  花蓮縣政府西南西方  16.7  公里 ") == "花蓮縣政府西南西方 16.7 公里");
  CHECK(JsonStr("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\n\\u0001\"");
  CHECK(ParseNum("120", 0, 999) == 120 && ParseNum("-1", 0, 9) == -1 && ParseNum("", 0, 9) == -1 && ParseNum("1000", 0, 999) == -1);
  CHECK(ParseInt("-3", -999) == -3 && ParseInt(" 24 ", -999) == 24 && ParseInt("x", -999) == -999 && ParseInt("-", -999) == -999);
  CHECK(Fill("{1} M{2} {1}", {"a", "4.5"}) == "a M4.5 a");
  CHECK(Utf16Size("臺北") == 2 && Utf16Size("ab") == 2 && Utf16Size("\xF0\x9F\x8C\xA7") == 2);
  CHECK(CutUtf8("臺北", 4) == "臺");
  CHECK(UrlEncode("臺北市") == "%E8%87%BA%E5%8C%97%E5%B8%82" && UrlEncode("CWA-12ab_x.~") == "CWA-12ab_x.~" && UrlEncode("a b&") == "a%20b%26");
}

static void TestJson() {
  JValue v;
  CHECK(ParseJson("{\"a\":[1,\"x\",true,null],\"b\":{\"c\":\"\\u81fa\"}}", v));
  CHECK(v.Arr("a") && v.Arr("a")->a.size() == 4 && v.Get("b")->Str("c") == "臺");
  CHECK(!ParseJson("{\"a\":1", v) && !ParseJson("", v) && !ParseJson("401 Forbidden", v));
  CHECK(ParseJson("\xEF\xBB\xBF[]", v) && v.kind == JValue::kArr);
  CHECK(v.Arr("x") == nullptr);
}

static void TestTimes() {
  CHECK(ParseTime("2026-11-14 18:00:00") == Tw(2026, 11, 14, 18, 0));
  CHECK(ParseTime("2026/10/23 13:00:00") == Tw(2026, 10, 23, 13, 0));
  CHECK(ParseTime("2026-12-02T12:32:19+08:00", true) == Tw(2026, 12, 2, 12, 32, 19));
  CHECK(ParseTime("2026-12-02T04:32:19Z", true) == Tw(2026, 12, 2, 12, 32, 19));
  CHECK(ParseTime("2026-12-02T12:32:19+08:00") == 0);  // a zone only where one is expected
  CHECK(ParseTime("2026-02-30 00:00:00") == 0 && ParseTime("2026-11-14") == 0 && ParseTime("") == 0 && ParseTime("2026-11-14 25:00:00") == 0);
  CHECK(TaiwanClock(Tw(2026, 12, 18, 6, 5)) == "06:05");
  CHECK(TaiwanTimeText(Tw(2026, 12, 18, 13, 30)) == "12/18 13:30");
  CHECK(PeriodText(Tw(2026, 12, 18, 18, 0), Tw(2026, 12, 19, 6, 0)) == "12/18 18:00\xE2\x80\x93" "06:00");
  CHECK(PeriodText(Tw(2026, 12, 18, 6, 0), Tw(2026, 12, 18, 18, 0)) == "12/18 06:00\xE2\x80\x93" "18:00");
}

static void TestCounties() {
  CHECK(sizeof kCounties / sizeof kCounties[0] == 22);
  CHECK(IsCounty("臺北市") && IsCounty("連江縣") && !IsCounty("台北市") && !IsCounty("") && !IsCounty("臺北"));
}

static void TestForecast() {
  std::vector<Period> v;
  const std::string body = ReadFile("tests/cwa-forecast.json");
  CHECK(ParseForecast(body, "臺北市", v) == "");
  CHECK(v.size() == 3);
  if (v.size() == 3) {
    CHECK(v[0].start == Tw(2024, 2, 29, 18, 0) && v[0].end == Tw(2024, 3, 1, 6, 0) && v[1].start == v[0].end);
    CHECK(!v[0].wx.empty() && v[0].code > 0 && v[0].pop >= 0 && v[0].pop <= 100 && v[0].minT > -999 && v[0].maxT >= v[0].minT && !v[0].ci.empty());
  }
  std::vector<Period> h;
  CHECK(ParseForecast(body, "花蓮縣", h) == "" && h.size() == 3);
  CHECK(ParseForecast(body, "臺東縣", h) == "county" && h.empty());
  CHECK(ParseForecast("401 Forbidden: Authorization key is not correct.", "臺北市", h) == "parse");
  CHECK(ParseForecast("{\"success\":\"false\"}", "臺北市", h) == "parse");

  // The fields, from a hand-made answer: values found by start time, whatever the elements' order.
  const char* made =
      "{\"success\":\"true\",\"records\":{\"location\":[{\"locationName\":\"臺北市\",\"weatherElement\":["
      "{\"elementName\":\"MaxT\",\"time\":[{\"startTime\":\"2026-12-18 18:00:00\",\"endTime\":\"2026-12-19 06:00:00\",\"parameter\":{\"parameterName\":\"24\"}}]},"
      "{\"elementName\":\"Wx\",\"time\":[{\"startTime\":\"2026-12-18 18:00:00\",\"endTime\":\"2026-12-19 06:00:00\",\"parameter\":{\"parameterName\":\"陰時多雲短暫陣雨\",\"parameterValue\":\"10\"}}]},"
      "{\"elementName\":\"PoP\",\"time\":[{\"startTime\":\"2026-12-18 18:00:00\",\"endTime\":\"2026-12-19 06:00:00\",\"parameter\":{\"parameterName\":\"80\",\"parameterUnit\":\"百分比\"}}]},"
      "{\"elementName\":\"MinT\",\"time\":[{\"startTime\":\"2026-12-18 18:00:00\",\"endTime\":\"2026-12-19 06:00:00\",\"parameter\":{\"parameterName\":\"-2\"}}]},"
      "{\"elementName\":\"CI\",\"time\":[{\"startTime\":\"2026-12-18 18:00:00\",\"endTime\":\"2026-12-19 06:00:00\",\"parameter\":{\"parameterName\":\"寒冷\"}}]}]}]}}";
  CHECK(ParseForecast(made, "臺北市", v) == "" && v.size() == 1);
  CHECK(v.size() == 1 && v[0].wx == "陰時多雲短暫陣雨" && v[0].code == 10 && v[0].pop == 80 && v[0].minT == -2 && v[0].maxT == 24 && v[0].ci == "寒冷");
  CHECK(v.size() == 1 && Temps(v[0]) == "-2\xE2\x80\x93" "24");
  Period p;
  CHECK(Temps(p) == "-");
  p.minT = p.maxT = 20;
  CHECK(Temps(p) == "20");
}

static void TestIntensity() {
  CHECK(IntensityRank("1級") == 1 && IntensityRank("4級") == 4 && IntensityRank("5弱") == 5 && IntensityRank("5強") == 6);
  CHECK(IntensityRank("6弱") == 7 && IntensityRank("6強") == 8 && IntensityRank("7級") == 9);
  CHECK(IntensityRank("5級") == 0 && IntensityRank("8級") == 0 && IntensityRank("4弱") == 0 && IntensityRank("") == 0 && IntensityRank("0級") == 0);
  CHECK(ColorName("綠色") == "green" && ColorName("紅色") == "red" && ColorName("x") == "");
  CHECK(PlaceOf("宜蘭縣政府南南東方  38.8  公里 (位於臺灣東部海域)") == "臺灣東部海域");
  CHECK(PlaceOf("花蓮縣政府西南西方 16.7 公里") == "花蓮縣政府西南西方 16.7 公里");
}

static void TestQuakes() {
  std::vector<Quake> big, local;
  CHECK(ParseQuakes(ReadFile("tests/cwa-quakes.json"), big) == "");
  CHECK(big.size() == 3);
  if (big.size() == 3) {
    const Quake& q = big[0];
    CHECK(q.origin == Tw(2026, 12, 2, 12, 32, 19) && q.issued == Tw(2026, 12, 2, 12, 39, 58) && q.no == 115082);
    CHECK(q.place == "臺灣東部海域" && q.location == "宜蘭縣政府南南東方 38.8 公里 (位於臺灣東部海域)");
    CHECK(q.mag == "4.5" && q.depth == "15.9" && q.color == "green" && q.web == "https://scweb.cwa.gov.tw/zh-tw/earthquake/details/2026082");
    CHECK(q.areas.size() == 9);  // the "最大震度" rows left out
    const Area* top = MaxArea(q);
    CHECK(top && top->county == "宜蘭縣" && top->text == "4級" && top->rank == 4);
    const Area* tp = AreaOf(q, "臺北市");
    CHECK(tp && tp->text == "2級" && tp->rank == 2);
    CHECK(AreaOf(q, "高雄市") == nullptr);
    CHECK(big[1].color == "yellow" && big[1].mag == "5.5" && big[1].place == "臺灣東南部海域");
  }
  CHECK(ParseQuakes(ReadFile("tests/cwa-quakes-local.json"), local) == "");
  CHECK(local.size() == 2);
  if (local.size() == 2) {
    CHECK(local[0].no == 115000 && local[1].no == 115000 && local[0].origin != local[1].origin);
    CHECK(local[0].place == "花蓮縣秀林鄉" && local[0].mag == "3.4");
    CHECK(local[0].areas.size() == 2 && AreaOf(local[0], "南投縣") && AreaOf(local[0], "南投縣")->text == "2級");
  }
  // Only the summary rows: the counties come from them.
  std::vector<Quake> s;
  CHECK(ParseQuakes("{\"success\":\"true\",\"records\":{\"Earthquake\":[{\"EarthquakeNo\":115000,\"EarthquakeInfo\":{\"OriginTime\":\"2026-12-18T10:00:00+08:00\","
                    "\"FocalDepth\":10,\"Epicenter\":{\"Location\":\"x (位於y)\"},\"EarthquakeMagnitude\":{\"MagnitudeValue\":3}},"
                    "\"Web\":\"http://insecure\",\"Intensity\":{\"ShakingArea\":[{\"AreaDesc\":\"最大震度2級地區\",\"CountyName\":\"臺北市、新北市\",\"AreaIntensity\":\"2級\"},"
                    "{\"AreaDesc\":\"嘉義市地區\",\"AreaIntensity\":\"9級\"}]}},{\"EarthquakeNo\":1}]}}",
                    s) == "");
  CHECK(s.size() == 1 && s[0].areas.size() == 2 && AreaOf(s[0], "新北市") && s[0].web.empty() && s[0].mag == "3" && s[0].depth == "10");
  CHECK(ParseQuakes("401 Forbidden", s) == "parse" && s.empty());
  CHECK(ParseQuakes("{\"success\":\"true\",\"records\":{}}", s) == "parse");

  // Merged: newest first, each once.
  const std::vector<Quake> all = MergeQuakes(big, local, 30);
  CHECK(all.size() == 5 && all[0].origin == local[0].origin && all[1].origin == local[1].origin && all[2].origin == big[0].origin);
  CHECK(MergeQuakes(all, big, 30).size() == 5);
  CHECK(MergeQuakes(all, {}, 2).size() == 2);
}

static void TestAqi() {
  std::vector<Site> v;
  CHECK(ParseAqi(ReadFile("tests/moenv-aqi.json"), v) == "");
  CHECK(v.size() == 9);
  const Site* zs = PickSite(v, "臺北市", "中山");
  CHECK(zs && zs->name == "中山" && zs->aqi == 37 && zs->status == "良好" && zs->pollutant.empty());
  CHECK(zs && zs->pm25 == "9" && zs->time == Tw(2023, 8, 22, 7, 0));
  const Site* first = PickSite(v, "臺北市", "花蓮");  // not in the county: its first
  CHECK(first && first->name == "士林");
  CHECK(PickSite(v, "臺北市", "") == first);
  CHECK(PickSite(v, "高雄市", "") == nullptr);
  CHECK(ParseAqi("api_key 不存在。", v) == "key" && v.empty());
  CHECK(ParseAqi("<html>", v) == "parse");
  CHECK(ParseAqi("{\"records\":[]}", v) == "parse");
  // Numbers or strings; a station being serviced has no AQI; "-" values are none.
  CHECK(ParseAqi("[{\"sitename\":\"A\",\"county\":\"臺北市\",\"aqi\":\"\",\"status\":\"設備維護\",\"pm2.5\":\"-\"},"
                 "{\"sitename\":\"B\",\"county\":\"臺北市\",\"aqi\":120,\"pollutant\":\"細懸浮微粒\",\"pm2.5\":40},{\"sitename\":\"C\",\"county\":\"x\"}]",
                 v) == "");
  CHECK(v.size() == 2 && v[0].aqi == -1 && v[0].pm25.empty() && v[1].aqi == 120 && v[1].pm25 == "40");
  CHECK(PickSite(v, "臺北市", "") == &v[1]);  // the first with an AQI
  CHECK(AqiLevel(-1) == -1 && AqiLevel(0) == 0 && AqiLevel(50) == 0 && AqiLevel(51) == 1 && AqiLevel(101) == 2 && AqiLevel(151) == 3);
  CHECK(AqiLevel(201) == 4 && AqiLevel(300) == 4 && AqiLevel(301) == 5);
}

static void TestNotify() {
  std::vector<Quake> big, local;
  ParseQuakes(ReadFile("tests/cwa-quakes.json"), big);
  ParseQuakes(ReadFile("tests/cwa-quakes-local.json"), local);
  const std::vector<Quake> all = MergeQuakes(big, local, 30);
  const long long now = Tw(2026, 12, 17, 17, 20);

  // The first fetch only learns.
  std::vector<long long> seen;
  CHECK(NewQuakes(all, seen, true, now, 0, "臺北市").empty() && seen.size() == 5);
  CHECK(NewQuakes(all, seen, false, now, 0, "臺北市").empty());
  // A new report: told when recent and felt enough in the county.
  std::vector<long long> some(seen.begin() + 1, seen.end());  // the newest one not seen yet
  CHECK(NewQuakes(all, some, false, now, 0, "臺北市") == std::vector<size_t>{0} && some.size() == 5);
  some.assign(seen.begin() + 1, seen.end());
  CHECK(NewQuakes(all, some, false, now, 2, "花蓮縣") == std::vector<size_t>{0});  // 花蓮縣 felt 2級
  some.assign(seen.begin() + 1, seen.end());
  CHECK(NewQuakes(all, some, false, now, 3, "花蓮縣").empty());
  some.assign(seen.begin() + 1, seen.end());
  CHECK(NewQuakes(all, some, false, now, 1, "臺北市").empty());  // not felt there
  some.assign(seen.begin() + 1, seen.end());
  CHECK(NewQuakes(all, some, false, now, -1, "花蓮縣").empty() && some.size() == 5);  // off: still seen
  some.assign(seen.begin() + 1, seen.end());
  CHECK(NewQuakes(all, some, false, now + 13 * kHour, 0, "花蓮縣").empty());  // old news
  // Seen is kept newest first, at most kMaxSeen.
  std::vector<long long> many;
  for (long long i = 0; i < 300; i++) many.push_back(i + 1);
  NewQuakes(all, many, false, now, 0, "x");
  CHECK(many.size() == kMaxSeen && many[0] == all[0].origin);

  // Rain: the first period not over, once.
  std::vector<Period> p(3);
  for (int i = 0; i < 3; i++) {
    p[i].start = Tw(2026, 12, 18, 6, 0) + i * 12 * kHour;
    p[i].end = p[i].start + 12 * kHour;
    p[i].pop = 30 + i * 30;
  }
  const long long at = Tw(2026, 12, 18, 7, 0);
  CHECK(RainDue(p, at, 30, "臺北市", "") == &p[0]);
  CHECK(RainDue(p, at, 50, "臺北市", "") == nullptr);  // only the first period counts
  CHECK(RainDue(p, at, 0, "臺北市", "") == nullptr);
  CHECK(RainDue(p, at, 30, "臺北市", RainKey("臺北市", p[0])) == nullptr);
  CHECK(RainDue(p, at, 30, "新北市", RainKey("臺北市", p[0])) == &p[0]);
  CHECK(RainDue(p, Tw(2026, 12, 18, 19, 0), 50, "臺北市", RainKey("臺北市", p[0])) == &p[1]);
  CHECK(RainDue(p, Tw(2026, 12, 20, 19, 0), 30, "臺北市", "") == nullptr);
  p[0].pop = -1;
  CHECK(RainDue(p, at, 30, "臺北市", "") == nullptr);

  // AQI: once while it stays over.
  Site s;
  s.name = "中山";
  s.aqi = 120;
  std::string over;
  CHECK(AqiDue(s, 101, over) && over == "中山");
  CHECK(!AqiDue(s, 101, over));
  s.aqi = 90;
  CHECK(!AqiDue(s, 101, over) && over.empty());
  s.aqi = 160;
  CHECK(!AqiDue(s, 0, over) && AqiDue(s, 151, over));
  Site t = s;
  t.name = "萬華";
  CHECK(AqiDue(t, 151, over) && over == "萬華");
  t.aqi = -1;
  CHECK(!AqiDue(t, 101, over) && over == "萬華");
}

static std::string Same(std::string_view s) { return std::string(s); }

static void TestNotices() {
  const NoticeWords w{"Earthquake M{2}, {1}", " \xC2\xB7 {1} {2}", "{1} \xC2\xB7 depth {2} km \xC2\xB7 strongest {3} {4}",
                      "{1}: {2}% chance of rain", "{1} {2}, {3}\xC2\xB0" "C",
                      "{1}: AQI {2} ({3})", "PM2.5 {1} \xC2\xB7 {2}", " \xC2\xB7 {1}"};
  std::vector<Quake> big;
  ParseQuakes(ReadFile("tests/cwa-quakes.json"), big);
  if (big.empty()) return;
  auto n = QuakeNotice(big[0], "臺北市", w, Same, Same);
  CHECK(n.first == "Earthquake M4.5, 臺灣東部海域 \xC2\xB7 臺北市 2級");
  CHECK(n.second == "12/2 12:32 \xC2\xB7 depth 15.9 km \xC2\xB7 strongest 宜蘭縣 4級");
  n = QuakeNotice(big[0], "高雄市", w, Same, Same);
  CHECK(n.first == "Earthquake M4.5, 臺灣東部海域");

  Period p;
  p.start = Tw(2026, 12, 18, 18, 0);
  p.end = Tw(2026, 12, 19, 6, 0);
  p.wx = "陰短暫雨";
  p.pop = 80;
  p.minT = 15;
  p.maxT = 17;
  n = RainNotice(p, "Taipei City", w);
  CHECK(n.first == "Taipei City: 80% chance of rain");
  CHECK(n.second == "12/18 18:00\xE2\x80\x93" "06:00 陰短暫雨, 15\xE2\x80\x93" "17\xC2\xB0" "C");

  Site s;
  s.name = "中山";
  s.aqi = 120;
  s.pm25 = "45";
  s.time = Tw(2026, 12, 18, 13, 0);
  n = AqiNotice(s, "Unhealthy for sensitive groups", w);
  CHECK(n.first == "中山: AQI 120 (Unhealthy for sensitive groups)" && n.second == "PM2.5 45 \xC2\xB7 12/18 13:00");
  s.pollutant = "細懸浮微粒";
  s.pm25.clear();
  CHECK(AqiNotice(s, "x", w).second == "PM2.5 - \xC2\xB7 12/18 13:00 \xC2\xB7 細懸浮微粒");
}

static void TestTip() {
  CHECK(JoinTip("App", {"a", "", "b"}) == "App\na\nb");
  const std::string line(70, 'x');
  CHECK(JoinTip("App", {line, line, line}) == "App\n" + line);  // the third doesn't fit
  CHECK(Utf16Size(JoinTip(std::string(200, 'y'), {"a"})) == 127);
}

static void TestSettings() {
  Settings s;
  CHECK(s.county == "臺北市" && s.quakeMin == 1 && s.rainMin == 70 && s.aqiMin == 101 && s.quakeEvery == 120 && s.cwaKey.empty());
  s = LoadSettings(
      "lang=zh-TW\ncounty=花蓮縣\nsite=花蓮\ncwaKey=CWA-1234ABCD-5678\naqiKey=0000-1111-2222\nquakeMin=-1\nrainMin=50\naqiMin=151\n"
      "quakeEvery=300\ntrayTip=1\nunknown=1\n");
  CHECK(s.lang == "zh-TW" && s.county == "花蓮縣" && s.site == "花蓮" && s.cwaKey == "CWA-1234ABCD-5678" && s.aqiKey == "0000-1111-2222");
  CHECK(s.quakeMin == -1 && s.rainMin == 50 && s.aqiMin == 151 && s.quakeEvery == 300 && s.trayTip);
  const Settings back = LoadSettings(SaveSettings(s));
  CHECK(back.lang == s.lang && back.county == s.county && back.site == s.site && back.cwaKey == s.cwaKey && back.aqiKey == s.aqiKey);
  CHECK(back.quakeMin == s.quakeMin && back.rainMin == s.rainMin && back.aqiMin == s.aqiMin && back.quakeEvery == s.quakeEvery && back.trayTip);
  const Settings bad = LoadSettings("lang=fr\ncounty=台北市\nsite=a=b\ncwaKey=short\naqiKey=bad key!\nquakeMin=10\nquakeMin=x\nrainMin=60\naqiMin=100\nquakeEvery=30\ntrayTip=2\n");
  CHECK(bad.lang == "auto" && bad.county == "臺北市" && bad.site.empty() && bad.cwaKey.empty() && bad.aqiKey.empty());
  CHECK(bad.quakeMin == 1 && bad.rainMin == 70 && bad.aqiMin == 101 && bad.quakeEvery == 120 && !bad.trayTip);
  Settings z;
  CHECK(SetValue(z, "quakeMin", "0") && z.quakeMin == 0 && SetValue(z, "quakeMin", "9") && z.quakeMin == 9 && !SetValue(z, "quakeMin", "-2"));
  CHECK(SetValue(z, "cwaKey", "") && z.cwaKey.empty() && SetValue(z, "rainMin", "0") && z.rainMin == 0);
  CHECK(IsKeyText("CWA-12345678-ABCD-EF01-2345-6789ABCDEF01") && !IsKeyText("1234567") && !IsKeyText(std::string(81, 'a')));
  CHECK(MaskKey("") == "" && MaskKey("CWA-1234ABCD") == "\xE2\x80\xA6" "ABCD" && MaskKey("abc") == "\xE2\x80\xA6" "abc");
  const std::string js = SettingsJson(s);
  CHECK(js.find("CWA-1234") == std::string::npos && js.find("\"cwaKey\":\"\xE2\x80\xA6" "5678\"") != std::string::npos);
  CHECK(js.find("\"county\":\"花蓮縣\"") != std::string::npos && js.find("\"quakeMin\":-1") != std::string::npos);
}

static void TestState() {
  State st;
  st.seen = {300, 200, 100};
  st.quakesFetched = true;
  st.rainTold = "臺北市|1797600000000";
  st.aqiOver = "中山";
  const State back = LoadState(SaveState(st));
  CHECK(back.seen == st.seen && back.quakesFetched && back.rainTold == st.rainTold && back.aqiOver == st.aqiOver);
  const State empty = LoadState("");
  CHECK(empty.seen.empty() && !empty.quakesFetched && empty.rainTold.empty() && empty.aqiOver.empty());
  CHECK(LoadState("seen x\nseen 0\nquakes 2\nnoise\n").seen.empty());
  CHECK(!LoadState(SaveState(State{})).quakesFetched);
}

static void TestSchedule() {
  const long long now = Tw(2026, 12, 18, 10, 0);
  CHECK(NextAt(now, 0, "", kHour) == now);
  CHECK(NextAt(now, now - kMinute, "", kHour) == now - kMinute + kHour);
  CHECK(NextAt(now, now, "timeout", kHour) == now + kRetry);
  CHECK(NextAt(now, now, "timeout", 2 * kMinute) == now + 2 * kMinute);
  CHECK(NextAt(now, now, "key", 2 * kMinute) == now + kKeyRetry);
  CHECK(IsQuakeEvery(60) && IsQuakeEvery(600) && !IsQuakeEvery(30) && IsRainMin(0) && IsRainMin(90) && !IsRainMin(60));
  CHECK(IsAqiMin(101) && !IsAqiMin(100));
}

static void TestUrls() {
  CHECK(ForecastUrl("https://opendata.cwa.gov.tw/", "CWA-1", "臺北市") ==
        "https://opendata.cwa.gov.tw/api/v1/rest/datastore/F-C0032-001?Authorization=CWA-1&format=JSON&locationName=%E8%87%BA%E5%8C%97%E5%B8%82");
  CHECK(QuakeUrl("http://127.0.0.1:9320/", "E-A0016-001", "k", 2) ==
        "http://127.0.0.1:9320/api/v1/rest/datastore/E-A0016-001?Authorization=k&format=JSON&limit=2");
  CHECK(AqiUrl("https://data.moenv.gov.tw/", "u-u") == "https://data.moenv.gov.tw/api/v2/aqx_p_432?api_key=u-u&format=JSON&limit=1000");
}

static void TestPageJson() {
  std::vector<Quake> big;
  ParseQuakes(ReadFile("tests/cwa-quakes.json"), big);
  JValue v;
  CHECK(ParseJson(QuakesJson(big), v) && v.kind == JValue::kArr && v.a.size() == 3);
  if (v.a.size() == 3) {
    CHECK(v.a[0].Str("mag") == "4.5" && v.a[0].Str("place") == "臺灣東部海域" && v.a[0].Arr("areas") && v.a[0].Arr("areas")->a.size() == 9);
    CHECK(v.a[0].Arr("areas")->a[0].a[0].s == "宜蘭縣" && v.a[0].Arr("areas")->a[0].a[2].s == "4");
  }
  std::vector<Period> p;
  ParseForecast(ReadFile("tests/cwa-forecast.json"), "臺北市", p);
  CHECK(ParseJson(ForecastJson(p), v) && v.a.size() == 3 && !v.a[0].Str("wx").empty());
  std::vector<Site> s;
  ParseAqi(ReadFile("tests/moenv-aqi.json"), s);
  CHECK(ParseJson(SitesJson(s), v) && v.a.size() == 9 && v.a[1].Str("name") == "中山" && v.a[1].Str("aqi") == "37");
}

int main() {
  TestText();
  TestJson();
  TestTimes();
  TestCounties();
  TestForecast();
  TestIntensity();
  TestQuakes();
  TestAqi();
  TestNotify();
  TestNotices();
  TestTip();
  TestSettings();
  TestState();
  TestSchedule();
  TestUrls();
  TestPageJson();
  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
