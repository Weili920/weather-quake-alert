// Weather & Quake Alert's logic that needs no Windows: reading JSON, the Central Weather
// Administration's (CWA) 36-hour forecast and earthquake reports, the Ministry of Environment's
// (MOENV) air quality, which of them to notify about and the words for it, the tray's tooltip,
// settings.txt, state.txt, when to fetch and the JSON the page gets.
// tests/core_test.cpp checks it; keep anything testable here.
#pragma once
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core {

inline bool IsWs(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
inline bool IsDigit(char c) { return c >= '0' && c <= '9'; }
inline bool IsAlnum(char c) { return IsDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

inline std::string_view Trim(std::string_view s) {
  while (!s.empty() && IsWs(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsWs(s.back())) s.remove_suffix(1);
  return s;
}

inline std::vector<std::string_view> Lines(std::string_view s) {
  std::vector<std::string_view> v;
  while (!s.empty()) {
    const size_t nl = s.find('\n');
    v.push_back(s.substr(0, nl));
    if (nl == std::string_view::npos) break;
    s.remove_prefix(nl + 1);
  }
  return v;
}

// `s` split at `sep` (a character or a longer separator such as "、").
inline std::vector<std::string_view> Split(std::string_view s, std::string_view sep) {
  std::vector<std::string_view> v;
  for (;;) {
    const size_t at = s.find(sep);
    v.push_back(s.substr(0, at));
    if (at == std::string_view::npos) return v;
    s.remove_prefix(at + sep.size());
  }
}

// Runs of spaces as one, trimmed: CWA writes "花蓮縣政府西南西方  16.7  公里".
inline std::string Squeeze(std::string_view s) {
  std::string o;
  for (const char c : Trim(s)) {
    if (IsWs(c)) {
      if (!o.empty() && o.back() != ' ') o += ' ';
    } else {
      o += c;
    }
  }
  return o;
}

// Appends `s` as a JSON string. Bytes that aren't UTF-8 pass as they are; control characters
// are escaped.
inline void Json(std::string& o, std::string_view s) {
  static const char hex[] = "0123456789abcdef";
  o += '"';
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (c == '"' || c == '\\') {
      o += '\\';
      o += ch;
    } else if (c == '\n') {
      o += "\\n";
    } else if (c == '\r') {
      o += "\\r";
    } else if (c == '\t') {
      o += "\\t";
    } else if (c < 0x20) {
      o += "\\u00";
      o += hex[c >> 4];
      o += hex[c & 15];
    } else {
      o += ch;
    }
  }
  o += '"';
}
inline std::string JsonStr(std::string_view s) {
  std::string o;
  Json(o, s);
  return o;
}

// A whole number from `lo` to `hi` written in plain digits (no sign, at most 15 digits), or -1.
inline long long ParseNum(std::string_view v, long long lo, long long hi) {
  if (v.empty() || v.size() > 15) return -1;
  long long n = 0;
  for (const char c : v) {
    if (!IsDigit(c)) return -1;
    n = n * 10 + (c - '0');
  }
  return n >= lo && n <= hi ? n : -1;
}
// A whole number with an optional '-', from -999 to 9999; `bad` if it isn't one.
inline int ParseInt(std::string_view v, int bad) {
  v = Trim(v);
  const bool neg = !v.empty() && v[0] == '-';
  const long long n = ParseNum(neg ? v.substr(1) : v, 0, neg ? 999 : 9999);
  return n < 0 ? bad : (int)(neg ? -n : n);
}

// `pattern` with {1}, {2}... replaced by `args`.
inline std::string Fill(std::string_view pattern, std::initializer_list<std::string> args) {
  std::string s(pattern);
  int i = 0;
  for (const auto& a : args) {
    const std::string key = "{" + std::to_string(++i) + "}";
    for (size_t at = 0; (at = s.find(key, at)) != std::string::npos; at += a.size()) s.replace(at, key.size(), a);
  }
  return s;
}

inline void AppendUtf8(std::string& o, unsigned cp) {
  if (cp < 0x80) {
    o += (char)cp;
  } else if (cp < 0x800) {
    o += (char)(0xC0 | (cp >> 6));
    o += (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    o += (char)(0xE0 | (cp >> 12));
    o += (char)(0x80 | ((cp >> 6) & 0x3F));
    o += (char)(0x80 | (cp & 0x3F));
  } else {
    o += (char)(0xF0 | (cp >> 18));
    o += (char)(0x80 | ((cp >> 12) & 0x3F));
    o += (char)(0x80 | ((cp >> 6) & 0x3F));
    o += (char)(0x80 | (cp & 0x3F));
  }
}

// How many UTF-16 units `s` (UTF-8) takes: what a Windows string limit counts.
inline size_t Utf16Size(std::string_view s) {
  size_t n = 0;
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if ((c & 0xC0) != 0x80) n += c >= 0xF0 ? 2 : 1;  // a lead byte; 4-byte sequences need a surrogate pair
  }
  return n;
}

// `s` cut to at most `max` bytes without splitting a UTF-8 character.
inline std::string_view CutUtf8(std::string_view s, size_t max) {
  if (s.size() <= max) return s;
  size_t n = max;
  while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
  return s.substr(0, n);
}

// `s` (UTF-8) for a URL's query: unreserved characters as they are, every other byte as %XX.
inline std::string UrlEncode(std::string_view s) {
  static const char hex[] = "0123456789ABCDEF";
  std::string o;
  for (const char ch : s) {
    const unsigned char c = (unsigned char)ch;
    if (IsAlnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
      o += ch;
    } else {
      o += '%';
      o += hex[c >> 4];
      o += hex[c & 15];
    }
  }
  return o;
}

// ---------- JSON (reading) ----------
// Enough of JSON for CWA's and MOENV's answers. Numbers are kept as written (`s`); an object's
// keys are in `keys`, its values in `a`, in the same order.
struct JValue {
  enum Kind { kNull, kBool, kNum, kStr, kArr, kObj } kind = kNull;
  bool b = false;
  std::string s;
  std::vector<std::string> keys;
  std::vector<JValue> a;

  const JValue* Get(std::string_view key) const {
    if (kind != kObj) return nullptr;
    for (size_t i = 0; i < keys.size(); i++)
      if (keys[i] == key) return &a[i];
    return nullptr;
  }
  // A string's or a number's text; empty for anything else.
  std::string_view Str(std::string_view key) const {
    const JValue* v = Get(key);
    return v && (v->kind == kStr || v->kind == kNum) ? std::string_view(v->s) : std::string_view();
  }
  // The array at `key`, or null.
  const JValue* Arr(std::string_view key) const {
    const JValue* v = Get(key);
    return v && v->kind == kArr ? v : nullptr;
  }
};

class JsonReader {
 public:
  bool Parse(std::string_view text, JValue& out) {
    s_ = text;
    i_ = 0;
    depth_ = 0;
    if (s_.substr(0, 3) == "\xEF\xBB\xBF") i_ = 3;
    if (!Value(out)) return false;
    Ws();
    return i_ == s_.size();
  }

 private:
  std::string_view s_;
  size_t i_ = 0;
  int depth_ = 0;

  void Ws() {
    while (i_ < s_.size() && IsWs(s_[i_])) i_++;
  }
  bool Lit(std::string_view w) {
    if (s_.substr(i_, w.size()) != w) return false;
    i_ += w.size();
    return true;
  }
  bool Hex4(unsigned& u) {
    if (i_ + 4 > s_.size()) return false;
    u = 0;
    for (int k = 0; k < 4; k++) {
      const char c = s_[i_++];
      u <<= 4;
      if (IsDigit(c)) u |= (unsigned)(c - '0');
      else if (c >= 'a' && c <= 'f') u |= (unsigned)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') u |= (unsigned)(c - 'A' + 10);
      else return false;
    }
    return true;
  }
  bool String(std::string& out) {  // at the opening quote
    i_++;
    while (i_ < s_.size()) {
      const char c = s_[i_++];
      if (c == '"') return true;
      if ((unsigned char)c < 0x20) return false;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i_ >= s_.size()) return false;
      switch (s_[i_++]) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          unsigned u = 0;
          if (!Hex4(u)) return false;
          if (u >= 0xD800 && u < 0xDC00) {
            unsigned lo = 0;
            if (!Lit("\\u") || !Hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
            u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
          } else if (u >= 0xDC00 && u < 0xE000) {
            return false;
          }
          AppendUtf8(out, u);
          break;
        }
        default: return false;
      }
    }
    return false;
  }
  bool Value(JValue& v) {
    Ws();
    if (i_ >= s_.size()) return false;
    const char c = s_[i_];
    if (c == '{' || c == '[') {
      if (++depth_ > 64) return false;
      i_++;
      v.kind = c == '{' ? JValue::kObj : JValue::kArr;
      const char close = c == '{' ? '}' : ']';
      Ws();
      if (i_ < s_.size() && s_[i_] == close) {
        i_++;
        depth_--;
        return true;
      }
      for (;;) {
        if (v.kind == JValue::kObj) {
          Ws();
          if (i_ >= s_.size() || s_[i_] != '"') return false;
          std::string key;
          if (!String(key)) return false;
          Ws();
          if (i_ >= s_.size() || s_[i_] != ':') return false;
          i_++;
          v.keys.push_back(std::move(key));
        }
        v.a.emplace_back();
        if (!Value(v.a.back())) return false;
        Ws();
        if (i_ < s_.size() && s_[i_] == ',') {
          i_++;
          continue;
        }
        if (i_ < s_.size() && s_[i_] == close) {
          i_++;
          depth_--;
          return true;
        }
        return false;
      }
    }
    if (c == '"') {
      v.kind = JValue::kStr;
      return String(v.s);
    }
    if (Lit("true")) {
      v.kind = JValue::kBool;
      v.b = true;
      return true;
    }
    if (Lit("false")) {
      v.kind = JValue::kBool;
      return true;
    }
    if (Lit("null")) return true;
    const size_t at = i_;
    while (i_ < s_.size() && (IsDigit(s_[i_]) || s_[i_] == '-' || s_[i_] == '+' || s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E')) i_++;
    if (i_ == at) return false;
    v.kind = JValue::kNum;
    v.s = std::string(s_.substr(at, i_ - at));
    return true;
  }
};

inline bool ParseJson(std::string_view text, JValue& out) {
  JsonReader r;
  out = JValue();
  return r.Parse(text, out);
}

// ---------- dates and times ----------
// Days since 1970-01-01 of a Gregorian date, and back (Howard Hinnant's civil-date algorithms).
inline long long DaysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const long long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long long)doe - 719468;
}
struct Date {
  int y, m, d;
};
inline Date CivilFromDays(long long z) {
  z += 719468;
  const long long era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const long long y = (long long)yoe + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp < 10 ? mp + 3 : mp - 9;
  return {(int)(y + (m <= 2)), (int)m, (int)d};
}

constexpr long long kSecond = 1000, kMinute = 60 * kSecond, kHour = 60 * kMinute, kDay = 24 * kHour;
constexpr long long kTaiwan = 8 * kHour;  // Taiwan time is UTC+8 all year

inline std::string Two(long long n) { return std::string(n < 10 ? "0" : "") + std::to_string(n); }

// "2026-11-14 18:00:00" or "2026/10/23 13:00:00" (Taiwan time) as ms since 1970, or 0. With
// `withZone`, also "2026-12-02T12:32:19+08:00" (any offset, or Z).
inline long long ParseTime(std::string_view s, bool withZone = false) {
  s = Trim(s);
  if (s.size() < 19 || (s[4] != '-' && s[4] != '/') || s[7] != s[4] || (s[10] != ' ' && s[10] != 'T') || s[13] != ':' || s[16] != ':') return 0;
  const long long y = ParseNum(s.substr(0, 4), 1990, 2200), mo = ParseNum(s.substr(5, 2), 1, 12), d = ParseNum(s.substr(8, 2), 1, 31);
  const long long h = ParseNum(s.substr(11, 2), 0, 23), mi = ParseNum(s.substr(14, 2), 0, 59), se = ParseNum(s.substr(17, 2), 0, 60);
  if (y < 0 || mo < 0 || d < 0 || h < 0 || mi < 0 || se < 0) return 0;
  const long long day = DaysFromCivil((int)y, (int)mo, (int)d);
  const Date back = CivilFromDays(day);
  if (back.m != mo || back.d != d) return 0;  // not 2026-02-30
  long long offset = kTaiwan;
  const std::string_view zone = s.substr(19);
  if (!zone.empty()) {
    if (!withZone) return 0;
    if (zone == "Z") {
      offset = 0;
    } else {
      const long long zh = zone.size() == 6 && zone[3] == ':' ? ParseNum(zone.substr(1, 2), 0, 14) : -1;
      const long long zm = zh >= 0 ? ParseNum(zone.substr(4, 2), 0, 59) : -1;
      if (zm < 0 || (zone[0] != '+' && zone[0] != '-')) return 0;
      offset = (zone[0] == '-' ? -1 : 1) * (zh * kHour + zm * kMinute);
    }
  }
  return day * kDay + h * kHour + mi * kMinute + se * kSecond - offset;
}

inline long long TaiwanDay(long long ms) { return (ms + kTaiwan) / kDay; }
// "13:30" in Taiwan.
inline std::string TaiwanClock(long long ms) {
  const long long tod = (ms + kTaiwan) % kDay;
  return Two(tod / kHour) + ":" + Two(tod / kMinute % 60);
}
// "12/18 13:30" in Taiwan.
inline std::string TaiwanTimeText(long long ms) {
  const Date d = CivilFromDays(TaiwanDay(ms));
  return std::to_string(d.m) + "/" + std::to_string(d.d) + " " + TaiwanClock(ms);
}
// "12/18 18:00–06:00", or with the end's date when it is two days on.
inline std::string PeriodText(long long start, long long end) {
  const std::string to = TaiwanDay(end) - TaiwanDay(start) > 1 ? TaiwanTimeText(end) : TaiwanClock(end);
  return TaiwanTimeText(start) + "\xE2\x80\x93" + to;  // en dash
}

// ---------- counties ----------
// Taiwan's 22 counties and cities as CWA and MOENV write them (臺, not 台), north to south, then
// the east and the islands. src/ui.html's COUNTIES has the same list with English names.
inline constexpr std::string_view kCounties[] = {
    "基隆市", "臺北市", "新北市", "桃園市", "新竹市", "新竹縣", "苗栗縣", "臺中市", "彰化縣", "南投縣", "雲林縣",
    "嘉義市", "嘉義縣", "臺南市", "高雄市", "屏東縣", "宜蘭縣", "花蓮縣", "臺東縣", "澎湖縣", "金門縣", "連江縣"};
inline bool IsCounty(std::string_view s) {
  for (const auto c : kCounties)
    if (c == s) return true;
  return false;
}

// What an answer said, beside the data: "" fine, "parse" not readable, "key" the key was refused,
// "county" no forecast for the county.
using Error = std::string;

// ---------- the 36-hour forecast (CWA F-C0032-001) ----------
// {"success":"true","records":{"location":[{"locationName":"臺北市","weatherElement":[
//   {"elementName":"Wx","time":[{"startTime":"2026-11-14 18:00:00","endTime":"...",
//     "parameter":{"parameterName":"陰時多雲短暫陣雨","parameterValue":"10"}}, ...]},
//   PoP (%), MinT, MaxT (°C), CI (comfort, words)]}]}}: three 12-hour periods.
struct Period {
  long long start = 0, end = 0;
  std::string wx;      // the weather, in CWA's words
  int code = 0;        // CWA's weather code (1 clear ... 41): the page's picture
  int pop = -1;        // chance of rain in percent; -1 not given
  int minT = -999, maxT = -999;  // °C; -999 not given
  std::string ci;      // comfort ("舒適", "稍有寒意")
};

inline Error ParseForecast(std::string_view body, std::string_view county, std::vector<Period>& out) {
  out.clear();
  JValue root;
  if (!ParseJson(body, root) || root.kind != JValue::kObj) return "parse";
  const JValue* rec = root.Get("records");
  const JValue* locs = rec ? rec->Arr("location") : nullptr;
  if (root.Str("success") != "true" || !locs) return "parse";
  const JValue* loc = nullptr;
  for (const JValue& l : locs->a)
    if (l.Str("locationName") == county) loc = &l;
  const JValue* els = loc ? loc->Arr("weatherElement") : nullptr;
  if (!els) return "county";
  // The Wx element's periods first, then the others' values by start time.
  for (int pass = 0; pass < 2; pass++)
    for (const JValue& e : els->a) {
      const std::string_view name = e.Str("elementName");
      const JValue* times = e.Arr("time");
      if (!times || (pass == 0) != (name == "Wx")) continue;
      for (const JValue& t : times->a) {
        const long long start = ParseTime(t.Str("startTime")), end = ParseTime(t.Str("endTime"));
        const JValue* p = t.Get("parameter");
        if (!start || end <= start || !p) continue;
        const std::string_view v = p->Str("parameterName");
        if (pass == 0) {
          Period per;
          per.start = start;
          per.end = end;
          per.wx = Squeeze(v);
          per.code = (int)std::max(0LL, ParseNum(p->Str("parameterValue"), 0, 99));
          out.push_back(std::move(per));
          continue;
        }
        for (Period& per : out) {
          if (per.start != start) continue;
          if (name == "PoP") per.pop = (int)ParseNum(Trim(v), 0, 100);
          else if (name == "MinT") per.minT = ParseInt(v, -999);
          else if (name == "MaxT") per.maxT = ParseInt(v, -999);
          else if (name == "CI") per.ci = Squeeze(v);
        }
      }
    }
  std::sort(out.begin(), out.end(), [](const Period& a, const Period& b) { return a.start < b.start; });
  return out.empty() ? "county" : "";
}

// ---------- earthquake reports (CWA E-A0015-001 numbered, E-A0016-001 small-area) ----------
// {"success":"true","records":{"Earthquake":[{"EarthquakeNo":115082,"ReportColor":"綠色",
//   "ReportContent":"12/02-12:32臺灣東部海域發生規模4.5有感地震，最大震度宜蘭縣南澳4級。",
//   "Web":"https://scweb.cwa.gov.tw/...","IssueTime":"2026-12-02T12:39:58+08:00",
//   "EarthquakeInfo":{"OriginTime":"2026-12-02T12:32:19+08:00","FocalDepth":15.9,
//     "Epicenter":{"Location":"宜蘭縣政府南南東方  38.8  公里 (位於臺灣東部海域)",...},
//     "EarthquakeMagnitude":{"MagnitudeValue":4.5,...}},
//   "Intensity":{"ShakingArea":[{"AreaDesc":"宜蘭縣地區","CountyName":"宜蘭縣","AreaIntensity":"4級",...},
//     ..., {"AreaDesc":"最大震度2級地區","CountyName":"桃園市、臺北市、新北市","AreaIntensity":"2級"}]}}]}}
// Small-area reports all have the number <year>000 (115000), so a report is known by its origin time.
struct Area {
  std::string county;
  std::string text;  // as CWA writes it: "4級", "5弱"
  int rank = 0;      // IntensityRank
};
struct Quake {
  long long origin = 0;  // when it happened (ms since 1970): its id
  long long issued = 0;
  long long no = 0;
  std::string place;     // "臺灣東部海域", "花蓮縣秀林鄉": the location's "(位於 ...)"
  std::string location;  // "宜蘭縣政府南南東方 38.8 公里 (位於臺灣東部海域)"
  std::string mag, depth;  // as written: "4.5", "15.9"
  std::string color;     // ReportColor as green, yellow, orange or red; "" otherwise
  std::string web;       // CWA's page of the report (https only)
  std::vector<Area> areas;  // each county that felt it
};

// Taiwan's intensity scale as an order: 1級..4級 1..4, 5弱 5, 5強 6, 6弱 7, 6強 8, 7級 9; 0 if not one.
inline int IntensityRank(std::string_view s) {
  s = Trim(s);
  if (s.size() < 4 || s[0] < '1' || s[0] > '7') return 0;
  const std::string_view rest = s.substr(1);
  const int n = s[0] - '0';
  if (rest == "級") return n <= 4 ? n : n == 7 ? 9 : 0;
  if (n == 5 || n == 6) {
    if (rest == "弱") return n == 5 ? 5 : 7;
    if (rest == "強") return n == 5 ? 6 : 8;
  }
  return 0;
}

inline std::string ColorName(std::string_view s) {
  if (s == "綠色") return "green";
  if (s == "黃色") return "yellow";
  if (s == "橙色") return "orange";
  if (s == "紅色") return "red";
  return "";
}

// The "(位於臺灣東部海域)" part of a location, or the whole location without it.
inline std::string PlaceOf(std::string_view loc) {
  const std::string s = Squeeze(loc);
  const size_t at = s.find("(位於");
  if (at != std::string::npos) {
    const size_t from = at + std::string_view("(位於").size(), close = s.find(')', from);
    if (close != std::string::npos && close > from) return Squeeze(std::string_view(s).substr(from, close - from));
  }
  return s;
}

inline Error ParseQuakes(std::string_view body, std::vector<Quake>& out) {
  out.clear();
  JValue root;
  if (!ParseJson(body, root) || root.kind != JValue::kObj) return "parse";
  const JValue* rec = root.Get("records");
  const JValue* list = rec ? rec->Arr("Earthquake") : nullptr;
  if (root.Str("success") != "true" || !list) return "parse";
  for (const JValue& e : list->a) {
    const JValue* info = e.Get("EarthquakeInfo");
    if (!info) continue;
    Quake q;
    q.origin = ParseTime(info->Str("OriginTime"), true);
    if (!q.origin) continue;
    q.issued = ParseTime(e.Str("IssueTime"), true);
    q.no = std::max(0LL, ParseNum(e.Str("EarthquakeNo"), 0, 999999999));
    if (const JValue* ep = info->Get("Epicenter")) q.location = Squeeze(ep->Str("Location"));
    q.place = PlaceOf(q.location);
    if (const JValue* m = info->Get("EarthquakeMagnitude")) q.mag = std::string(Trim(m->Str("MagnitudeValue")));
    q.depth = std::string(Trim(info->Str("FocalDepth")));
    q.color = ColorName(e.Str("ReportColor"));
    const std::string_view web = e.Str("Web");
    if (web.substr(0, 8) == "https://") q.web = std::string(web);
    std::vector<Area> summary;  // the "最大震度N級地區" rows: used only when there are no county rows
    if (const JValue* in = e.Get("Intensity"))
      if (const JValue* areas = in->Arr("ShakingArea"))
        for (const JValue& a : areas->a) {
          const std::string_view desc = a.Str("AreaDesc"), text = Trim(a.Str("AreaIntensity"));
          const int rank = IntensityRank(text);
          if (!rank) continue;
          const bool isSummary = desc.substr(0, std::string_view("最大震度").size()) == "最大震度";
          std::string_view county = Trim(a.Str("CountyName"));
          if (county.empty() && desc.size() > 6 && desc.substr(desc.size() - 6) == "地區") county = desc.substr(0, desc.size() - 6);
          for (const auto c : Split(county, "、"))
            if (IsCounty(Trim(c))) (isSummary ? summary : q.areas).push_back({std::string(Trim(c)), std::string(text), rank});
        }
    if (q.areas.empty()) q.areas = std::move(summary);
    out.push_back(std::move(q));
  }
  return "";
}

// Both datasets' reports, newest first, each once, at most `max`.
inline std::vector<Quake> MergeQuakes(std::vector<Quake> a, const std::vector<Quake>& b, size_t max) {
  for (const Quake& q : b)
    if (std::none_of(a.begin(), a.end(), [&](const Quake& x) { return x.origin == q.origin; })) a.push_back(q);
  std::stable_sort(a.begin(), a.end(), [](const Quake& x, const Quake& y) { return x.origin > y.origin; });
  if (a.size() > max) a.resize(max);
  return a;
}

// The strongest intensity a county felt (null: not felt there, as far as the report says).
inline const Area* AreaOf(const Quake& q, std::string_view county) {
  const Area* best = nullptr;
  for (const Area& a : q.areas)
    if (a.county == county && (!best || a.rank > best->rank)) best = &a;
  return best;
}
// The strongest of all (the first such county).
inline const Area* MaxArea(const Quake& q) {
  const Area* best = nullptr;
  for (const Area& a : q.areas)
    if (!best || a.rank > best->rank) best = &a;
  return best;
}

// ---------- air quality (MOENV aqx_p_432) ----------
// {"fields":[...],"records":[{"sitename":"中山","county":"臺北市","aqi":"37","pollutant":"",
//   "status":"良好","pm2.5":"9","pm10":"15","o3":"4.6","publishtime":"2026/10/23 13:00:00",...}]}
// A wrong key gets a 200 with the text "api_key 不存在。".
struct Site {
  std::string name, county;
  int aqi = -1;  // -1: not given (a station being serviced)
  std::string status, pollutant;
  std::string pm25, pm10, o3;  // as written; "" not given
  long long time = 0;
};

inline Error ParseAqi(std::string_view body, std::vector<Site>& out) {
  out.clear();
  JValue root;
  if (!ParseJson(body, root)) return body.find("api_key") != std::string_view::npos ? "key" : "parse";
  const JValue* list = root.kind == JValue::kArr ? &root : root.Arr("records");
  if (!list) return "parse";
  for (const JValue& r : list->a) {
    Site s;
    s.name = Squeeze(r.Str("sitename"));
    s.county = Squeeze(r.Str("county"));
    if (s.name.empty() || !IsCounty(s.county)) continue;
    s.aqi = (int)ParseNum(Trim(r.Str("aqi")), 0, 999);
    s.status = Squeeze(r.Str("status"));
    s.pollutant = Squeeze(r.Str("pollutant"));
    auto num = [&](std::string_view k) {
      const std::string v(Trim(r.Str(k)));
      return v == "-" || v == "ND" ? std::string() : v;
    };
    s.pm25 = num("pm2.5");
    s.pm10 = num("pm10");
    s.o3 = num("o3");
    s.time = ParseTime(r.Str("publishtime"));
    out.push_back(std::move(s));
  }
  return out.empty() ? "parse" : "";
}

// The AQI's level: 0 good (0-50), 1 moderate (51-100), 2 unhealthy for sensitive groups (101-150),
// 3 unhealthy (151-200), 4 very unhealthy (201-300), 5 hazardous (301 up); -1 none.
inline int AqiLevel(int aqi) {
  if (aqi < 0) return -1;
  if (aqi <= 50) return 0;
  if (aqi <= 100) return 1;
  if (aqi <= 150) return 2;
  if (aqi <= 200) return 3;
  if (aqi <= 300) return 4;
  return 5;
}

// The station shown: `name` if it is in `county`, else the county's first with an AQI, else its
// first; null when the county has none.
inline const Site* PickSite(const std::vector<Site>& v, std::string_view county, std::string_view name) {
  const Site *first = nullptr, *withAqi = nullptr;
  for (const Site& s : v) {
    if (s.county != county) continue;
    if (s.name == name) return &s;
    if (!first) first = &s;
    if (!withAqi && s.aqi >= 0) withAqi = &s;
  }
  return withAqi ? withAqi : first;
}

// ---------- what to notify about ----------
// Reports to tell about: not seen before, from the last 12 hours (not old news after the PC was
// off), and for `min` 0 every one, for 1..9 those the county felt at least that strongly, for -1
// none. Every report in `list` becomes seen (the newest 200 are kept). The first fetch ever
// (`first`) only learns what is there.
constexpr size_t kMaxSeen = 200;
inline std::vector<size_t> NewQuakes(const std::vector<Quake>& list, std::vector<long long>& seen, bool first, long long now, int min,
                                     std::string_view county) {
  std::vector<size_t> out;
  for (size_t i = 0; i < list.size(); i++) {
    const Quake& q = list[i];
    if (std::find(seen.begin(), seen.end(), q.origin) != seen.end()) continue;
    seen.push_back(q.origin);
    if (first || min < 0 || now - q.origin > 12 * kHour) continue;
    const Area* here = AreaOf(q, county);
    if (min == 0 || (here && here->rank >= min)) out.push_back(i);
  }
  std::sort(seen.begin(), seen.end(), [](long long a, long long b) { return a > b; });
  if (seen.size() > kMaxSeen) seen.resize(kMaxSeen);
  return out;
}

// The period to tell about rain in: the first not yet over, if its chance of rain is at least `min`
// (0: off) and it wasn't told already (`told`: RainKey of the last told). Null otherwise.
inline std::string RainKey(std::string_view county, const Period& p) { return std::string(county) + "|" + std::to_string(p.start); }
inline const Period* RainDue(const std::vector<Period>& v, long long now, int min, std::string_view county, std::string_view told) {
  for (const Period& p : v) {
    if (p.end <= now) continue;
    if (min > 0 && p.pop >= min && RainKey(county, p) != told) return &p;
    return nullptr;
  }
  return nullptr;
}

// Whether to tell about the air at `s`: its AQI reached `min` (0: off) and it wasn't over already.
// `over` names the station last told about while it stays over; it clears when the AQI drops.
inline bool AqiDue(const Site& s, int min, std::string& over) {
  if (min <= 0 || s.aqi < 0) return false;
  if (s.aqi < min) {
    if (over == s.name) over.clear();
    return false;
  }
  if (over == s.name) return false;
  over = s.name;
  return true;
}

// ---------- the words of a notification ----------
// main.cpp gives the patterns in the UI language, and the county and intensity names as shown.
struct NoticeWords {
  const char* quakeTitle;  // {1} the place, {2} the magnitude
  const char* quakeHere;   // added to the title when the county felt it: {1} the county, {2} the intensity
  const char* quakeBody;   // {1} the time, {2} the depth, {3} the strongest county, {4} its intensity
  const char* rainTitle;   // {1} the county, {2} the chance
  const char* rainBody;    // {1} the period, {2} the weather, {3} the temperatures ("21–24", Temps)
  const char* aqiTitle;    // {1} the station, {2} the AQI, {3} the status
  const char* aqiBody;     // {1} PM2.5, {2} the time
  const char* aqiCause;    // added to the body when there is a main pollutant: {1} it
};
using NameFn = std::string (*)(std::string_view);  // a county or an intensity as shown

inline std::pair<std::string, std::string> QuakeNotice(const Quake& q, std::string_view county, const NoticeWords& w, NameFn countyName,
                                                       NameFn intensityName) {
  std::string title = Fill(w.quakeTitle, {q.place, q.mag});
  if (const Area* here = AreaOf(q, county)) title += Fill(w.quakeHere, {countyName(county), intensityName(here->text)});
  const Area* top = MaxArea(q);
  return {title, Fill(w.quakeBody, {TaiwanTimeText(q.origin), q.depth, top ? countyName(top->county) : "-", top ? intensityName(top->text) : "-"})};
}
inline std::string Temps(const Period& p) {
  if (p.minT == -999 || p.maxT == -999) return "-";
  return p.minT == p.maxT ? std::to_string(p.minT) : std::to_string(p.minT) + "\xE2\x80\x93" + std::to_string(p.maxT);
}
inline std::pair<std::string, std::string> RainNotice(const Period& p, std::string_view countyShown, const NoticeWords& w) {
  return {Fill(w.rainTitle, {std::string(countyShown), std::to_string(p.pop)}), Fill(w.rainBody, {PeriodText(p.start, p.end), p.wx, Temps(p)})};
}
inline std::pair<std::string, std::string> AqiNotice(const Site& s, std::string_view status, const NoticeWords& w) {
  std::string body = Fill(w.aqiBody, {s.pm25.empty() ? std::string("-") : s.pm25, s.time ? TaiwanTimeText(s.time) : std::string("-")});
  if (!s.pollutant.empty()) body += Fill(w.aqiCause, {s.pollutant});
  return {Fill(w.aqiTitle, {s.name, std::to_string(s.aqi), std::string(status)}), body};
}

// ---------- the tray's tooltip ----------
// The tooltip: `head`, then as many `lines` as fit in `max` UTF-16 units (Windows keeps 127).
inline std::string JoinTip(const std::string& head, const std::vector<std::string>& lines, size_t max = 127) {
  std::string s(CutUtf8(head, max));
  while (Utf16Size(s) > max) s = std::string(CutUtf8(s, s.size() - 1));
  for (const std::string& l : lines) {
    if (l.empty()) continue;
    if (Utf16Size(s) + 1 + Utf16Size(l) > max) break;
    s += '\n' + l;
  }
  return s;
}

// ---------- settings.txt ----------
// key=value lines. Unknown keys are ignored, so an older app reads a newer file.
// A new setting: add it to Settings, SetValue, SaveSettings and SettingsJson (and the page).
struct Settings {
  std::string lang = "auto";      // auto (follow Windows), en or zh-TW
  std::string county = "臺北市";  // kCounties
  std::string site;               // the AQI station; "" or not in the county: PickSite's
  std::string cwaKey, aqiKey;     // the user's own keys; "" none
  int quakeMin = 1;               // NewQuakes' min: -1 off, 0 every report, 1..9 felt in the county at least
  int rainMin = 70;               // RainDue's min: 0 off, 30, 50, 70, 90
  int aqiMin = 101;               // AqiDue's min: 0 off, 101, 151, 201
  long long quakeEvery = 120;     // seconds between looks for earthquake reports: IsQuakeEvery
  bool trayTip = false;           // the "still in the tray" notification was shown once
};

inline bool IsQuakeEvery(long long s) { return s == 60 || s == 120 || s == 300 || s == 600; }
inline bool IsRainMin(long long n) { return n == 0 || n == 30 || n == 50 || n == 70 || n == 90; }
inline bool IsAqiMin(long long n) { return n == 0 || n == 101 || n == 151 || n == 201; }
// A key as the user pasted it: 8 to 80 letters, digits, '-' or '_' (CWA's "CWA-1234ABCD-...", MOENV's
// UUID); "" clears it.
inline bool IsKeyText(std::string_view s) {
  if (s.empty()) return true;
  if (s.size() < 8 || s.size() > 80) return false;
  return std::all_of(s.begin(), s.end(), [](char c) { return IsAlnum(c) || c == '-' || c == '_'; });
}
// A station's name: 1 to 30 bytes, no control characters or '='.
inline bool IsSiteText(std::string_view s) {
  return s.size() <= 30 && std::none_of(s.begin(), s.end(), [](char c) { return (unsigned char)c < 0x20 || c == '='; });
}

inline bool SetValue(Settings& s, std::string_view k, std::string_view v) {
  k = Trim(k);
  v = Trim(v);
  if (k == "lang") {
    s.lang = v == "en" || v == "zh-TW" ? std::string(v) : "auto";
    return true;
  }
  if (k == "county") {
    if (!IsCounty(v)) return false;
    s.county = std::string(v);
    return true;
  }
  if (k == "site") {
    if (!IsSiteText(v)) return false;
    s.site = std::string(v);
    return true;
  }
  if (k == "cwaKey" || k == "aqiKey") {
    if (!IsKeyText(v)) return false;
    (k == "cwaKey" ? s.cwaKey : s.aqiKey) = std::string(v);
    return true;
  }
  if (k == "quakeMin") {
    const long long n = v == "-1" ? -1 : ParseNum(v, 0, 9);
    if (n < -1 || (n < 0 && v != "-1")) return false;
    s.quakeMin = (int)n;
    return true;
  }
  if (k == "rainMin" || k == "aqiMin") {
    const long long n = ParseNum(v, 0, 999);
    if (k == "rainMin" ? !IsRainMin(n) : !IsAqiMin(n)) return false;
    (k == "rainMin" ? s.rainMin : s.aqiMin) = (int)n;
    return true;
  }
  if (k == "quakeEvery") {
    const long long n = ParseNum(v, 1, 3600);
    if (!IsQuakeEvery(n)) return false;
    s.quakeEvery = n;
    return true;
  }
  if (k == "trayTip") {
    if (v != "0" && v != "1") return false;
    s.trayTip = v == "1";
    return true;
  }
  return false;
}

inline Settings LoadSettings(std::string_view text) {
  Settings s;
  for (auto line : Lines(text)) {
    const size_t eq = line.find('=');
    if (eq != std::string_view::npos) SetValue(s, line.substr(0, eq), line.substr(eq + 1));
  }
  return s;
}

inline std::string SaveSettings(const Settings& s) {
  return "lang=" + s.lang + "\ncounty=" + s.county + "\nsite=" + s.site + "\ncwaKey=" + s.cwaKey + "\naqiKey=" + s.aqiKey +
         "\nquakeMin=" + std::to_string(s.quakeMin) + "\nrainMin=" + std::to_string(s.rainMin) + "\naqiMin=" + std::to_string(s.aqiMin) +
         "\nquakeEvery=" + std::to_string(s.quakeEvery) + "\ntrayTip=" + (s.trayTip ? "1" : "0") + "\n";
}

// A key as the page shows it: its last 4 characters ("…ABCD"); "" for none. The page never gets
// the whole key.
inline std::string MaskKey(std::string_view k) {
  if (k.empty()) return "";
  return "\xE2\x80\xA6" + std::string(k.substr(k.size() > 4 ? k.size() - 4 : 0));
}

inline std::string SettingsJson(const Settings& s) {
  return "{\"lang\":" + JsonStr(s.lang) + ",\"county\":" + JsonStr(s.county) + ",\"site\":" + JsonStr(s.site) +
         ",\"cwaKey\":" + JsonStr(MaskKey(s.cwaKey)) + ",\"aqiKey\":" + JsonStr(MaskKey(s.aqiKey)) +
         ",\"quakeMin\":" + std::to_string(s.quakeMin) + ",\"rainMin\":" + std::to_string(s.rainMin) +
         ",\"aqiMin\":" + std::to_string(s.aqiMin) + ",\"quakeEvery\":" + std::to_string(s.quakeEvery) + "}";
}

// ---------- state.txt ----------
// What the app has told about, so a restart doesn't tell again: "seen <origin ms>" per earthquake
// report seen, "rain <RainKey>", "aqi <station>", and "quakes 1" once the reports were fetched.
struct State {
  std::vector<long long> seen;
  bool quakesFetched = false;
  std::string rainTold, aqiOver;
};

inline State LoadState(std::string_view text) {
  State st;
  for (auto line : Lines(text)) {
    line = Trim(line);
    const size_t sp = line.find(' ');
    if (sp == std::string_view::npos) continue;
    const std::string_view k = line.substr(0, sp), v = Trim(line.substr(sp + 1));
    if (k == "seen") {
      const long long ms = ParseNum(v, 1, 999999999999999LL);
      if (ms > 0 && st.seen.size() < kMaxSeen) st.seen.push_back(ms);
    } else if (k == "quakes") {
      st.quakesFetched = v == "1";
    } else if (k == "rain") {
      st.rainTold = std::string(v);
    } else if (k == "aqi") {
      st.aqiOver = std::string(v);
    }
  }
  return st;
}

inline std::string SaveState(const State& st) {
  std::string s = "# weather-quake-alert: what has been told about\nquakes " + std::string(st.quakesFetched ? "1" : "0") + "\n";
  if (!st.rainTold.empty()) s += "rain " + st.rainTold + "\n";
  if (!st.aqiOver.empty()) s += "aqi " + st.aqiOver + "\n";
  for (const long long ms : st.seen) s += "seen " + std::to_string(ms) + "\n";
  return s;
}

// ---------- when to fetch ----------
// The forecast every hour (CWA updates it four times a day), the air every 30 minutes (hourly
// data), the earthquake reports every `quakeEvery` seconds. A failure tries again in 5 minutes
// (or sooner, at the usual pace); a refused key waits an hour, or until the user changes it.
constexpr long long kWeatherEvery = kHour, kAqiEvery = 30 * kMinute, kRetry = 5 * kMinute, kKeyRetry = kHour;
inline long long NextAt(long long now, long long last, const Error& error, long long every) {
  if (!last) return now;
  if (error == "key") return last + kKeyRetry;
  return last + (error.empty() ? every : std::min(every, kRetry));
}

// ---------- the data's URLs ----------
// `cwa` and `moenv` are base addresses ending in '/'.
constexpr char kCwaPath[] = "api/v1/rest/datastore/";
inline std::string ForecastUrl(const std::string& cwa, std::string_view key, std::string_view county) {
  return cwa + kCwaPath + "F-C0032-001?Authorization=" + UrlEncode(key) + "&format=JSON&locationName=" + UrlEncode(county);
}
// `dataset` E-A0015-001 (numbered reports) or E-A0016-001 (small-area ones), the newest `limit`.
inline std::string QuakeUrl(const std::string& cwa, std::string_view dataset, std::string_view key, int limit) {
  return cwa + kCwaPath + std::string(dataset) + "?Authorization=" + UrlEncode(key) + "&format=JSON&limit=" + std::to_string(limit);
}
inline std::string AqiUrl(const std::string& moenv, std::string_view key) {
  return moenv + "api/v2/aqx_p_432?api_key=" + UrlEncode(key) + "&format=JSON&limit=1000";
}

// ---------- JSON for the page ----------
inline std::string ForecastJson(const std::vector<Period>& v) {
  std::string o = "[";
  for (const Period& p : v) {
    if (o.size() > 1) o += ',';
    o += "{\"start\":" + std::to_string(p.start) + ",\"end\":" + std::to_string(p.end) + ",\"wx\":" + JsonStr(p.wx) +
         ",\"code\":" + std::to_string(p.code) + ",\"pop\":" + std::to_string(p.pop) + ",\"min\":" + std::to_string(p.minT) +
         ",\"max\":" + std::to_string(p.maxT) + ",\"ci\":" + JsonStr(p.ci) + "}";
  }
  return o + "]";
}
// Each report with its counties ([county, intensity, rank]): the page works out the user's county.
inline std::string QuakesJson(const std::vector<Quake>& v) {
  std::string o = "[";
  for (const Quake& q : v) {
    if (o.size() > 1) o += ',';
    o += "{\"origin\":" + std::to_string(q.origin) + ",\"no\":" + std::to_string(q.no) + ",\"place\":" + JsonStr(q.place) +
         ",\"loc\":" + JsonStr(q.location) + ",\"mag\":" + JsonStr(q.mag) + ",\"depth\":" + JsonStr(q.depth) + ",\"color\":" + JsonStr(q.color) +
         ",\"web\":" + JsonStr(q.web) + ",\"areas\":[";
    for (size_t i = 0; i < q.areas.size(); i++)
      o += (i ? ",[" : "[") + JsonStr(q.areas[i].county) + "," + JsonStr(q.areas[i].text) + "," + std::to_string(q.areas[i].rank) + "]";
    o += "]}";
  }
  return o + "]";
}
inline std::string SitesJson(const std::vector<Site>& v) {
  std::string o = "[";
  for (const Site& s : v) {
    if (o.size() > 1) o += ',';
    o += "{\"name\":" + JsonStr(s.name) + ",\"county\":" + JsonStr(s.county) + ",\"aqi\":" + std::to_string(s.aqi) +
         ",\"status\":" + JsonStr(s.status) + ",\"pollutant\":" + JsonStr(s.pollutant) + ",\"pm25\":" + JsonStr(s.pm25) +
         ",\"pm10\":" + JsonStr(s.pm10) + ",\"o3\":" + JsonStr(s.o3) + ",\"time\":" + std::to_string(s.time) + "}";
  }
  return o + "]";
}

}  // namespace core
