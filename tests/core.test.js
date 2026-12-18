// Checks the pure functions of src/ui.html: the code between its "core" and "page" marker lines.
// Run: node tests/core.test.js
'use strict';
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert/strict');

const root = path.join(__dirname, '..');
const html = fs.readFileSync(path.join(root, 'src', 'ui.html'), 'utf8').replace(/\r\n/g, '\n');  // CRLF on a Windows checkout
const from = html.indexOf('// ---------- core (pure: no DOM) ----------');
const to = html.indexOf('// ---------- page ----------');
assert.ok(from > 0 && to > from, 'marker lines not found in src/ui.html');
const ctx = vm.createContext({});
vm.runInContext(html.slice(from, to), ctx);
const get = name => vm.runInContext(name, ctx);

let failed = 0, passed = 0;
function test(name, fn) {
  try {
    fn();
    passed++;
  } catch (e) {
    failed++;
    console.log(`FAIL ${name}\n  ${e.message.split('\n').join('\n  ')}`);
  }
}
const plain = v => JSON.parse(JSON.stringify(v));

const WORDS = get('WORDS'), setLanguage = get('setLanguage'), tr = get('tr'), COUNTIES = get('COUNTIES'), countyName = get('countyName');
const taiwanDay = get('taiwanDay'), taiwanClock = get('taiwanClock'), taiwanDate = get('taiwanDate'), periodLabel = get('periodLabel');
const wxIcon = get('wxIcon'), isNight = get('isNight'), tempText = get('tempText'), aqiLevel = get('aqiLevel'), aqiStatus = get('aqiStatus');
const sitesIn = get('sitesIn'), pickSite = get('pickSite'), intensityRank = get('intensityRank'), intensityText = get('intensityText');
const areaOf = get('areaOf'), maxArea = get('maxArea'), reportUrl = get('reportUrl'), keyOk = get('keyOk'), errorText = get('errorText');
const sourceStatus = get('sourceStatus');

// ms since 1970 of a time in Taiwan.
const tw = (y, m, d, hh, mm, ss = 0) => Date.UTC(y, m - 1, d, hh, mm, ss) - 8 * 3600000;

test('both languages have the same words', () => {
  const en = Object.keys(WORDS.en).sort(), zh = Object.keys(WORDS['zh-TW']).sort();
  assert.deepEqual(zh, en);
  for (const l of ['en', 'zh-TW']) for (const k of en) assert.ok(WORDS[l][k].length > 0, `${l}.${k}`);
});

test('every word the page and main.cpp ask for exists', () => {
  const page = html.slice(to);
  const used = new Set();
  for (const m of page.matchAll(/tr\('([A-Za-z_0-9]+)'/g)) used.add(m[1]);
  for (const m of html.matchAll(/data-t="([A-Za-z_0-9]+)"/g)) used.add(m[1]);
  assert.ok(used.size > 50, 'found too few words: ' + used.size);
  for (const k of used) assert.ok(WORDS.en[k] !== undefined, 'missing word ' + k);
  // Built names: the period labels, the AQI levels, the error codes.
  for (const d of ['0', '1', 'x']) for (const p of ['dawn', 'day', 'noon', 'night']) assert.ok(WORDS.en[`pl_${d}_${p}`], `pl_${d}_${p}`);
  for (let i = 0; i < 6; i++) assert.ok(WORDS.en['lv' + i], 'lv' + i);
  const cpp = fs.readFileSync(path.join(root, 'src', 'main.cpp'), 'utf8');
  for (const m of cpp.matchAll(/Toast\("([A-Za-z]+)"/g)) assert.ok(WORDS.en[m[1]] !== undefined, 'missing toast word ' + m[1]);
  for (const code of ['key', 'county', 'timeout', 'dns', 'connect', 'tls', 'http', 'net', 'parse', 'badurl']) assert.ok(WORDS.en['e_' + code], code);
});

test('the counties match core.h and main.cpp', () => {
  const core = fs.readFileSync(path.join(root, 'src', 'core.h'), 'utf8');
  const list = /kCounties\[\] = \{([^}]*)\}/.exec(core)[1].match(/"([^"]+)"/g).map(s => s.slice(1, -1));
  assert.deepEqual(plain(COUNTIES.map(c => c[0])), list);
  const cpp = fs.readFileSync(path.join(root, 'src', 'main.cpp'), 'utf8');
  const en = /\{"Keelung City"[^}]*\}/.exec(cpp)[0].match(/"([^"]+)"/g).map(s => s.slice(1, -1));
  assert.deepEqual(plain(COUNTIES.map(c => c[1])), en);
  setLanguage('en');
  assert.equal(countyName('臺北市'), 'Taipei City');
  assert.equal(countyName('火星'), '火星');
  setLanguage('zh-TW');
  assert.equal(countyName('臺北市'), '臺北市');
});

test('tr fills in and falls back to English', () => {
  setLanguage('zh-TW');
  assert.equal(tr('rain', 80), '降雨 80%');
  assert.equal(tr('nope'), 'nope');
  setLanguage('fr');
  assert.equal(tr('stOk', 'Air', '10:05'), 'Air 10:05');
});

test('Taiwan time and the periods’ names', () => {
  const t = tw(2026, 12, 18, 18, 0);
  assert.equal(taiwanClock(t), '18:00');
  assert.equal(taiwanDate(t), '12/18');
  assert.equal(taiwanDay(tw(2026, 12, 19, 0, 0)) - taiwanDay(tw(2026, 12, 18, 23, 59)), 1);
  const now = tw(2026, 12, 18, 17, 10);
  setLanguage('zh-TW');
  assert.equal(periodLabel(tw(2026, 12, 18, 18, 0), now), '今晚');
  assert.equal(periodLabel(tw(2026, 12, 19, 6, 0), now), '明天白天');
  assert.equal(periodLabel(tw(2026, 12, 19, 18, 0), now), '明晚');
  assert.equal(periodLabel(tw(2026, 12, 19, 0, 0), now), '明天凌晨');
  assert.equal(periodLabel(tw(2026, 12, 18, 12, 0), now), '今天下午');
  assert.equal(periodLabel(tw(2026, 12, 20, 6, 0), now), '12/20 白天');
  setLanguage('en');
  assert.equal(periodLabel(tw(2026, 12, 18, 18, 0), now), 'Tonight');
  assert.equal(periodLabel(tw(2026, 12, 20, 18, 0), now), '12/20 night');
  assert.ok(isNight(tw(2026, 12, 18, 18, 0)) && isNight(tw(2026, 12, 19, 0, 0)) && !isNight(tw(2026, 12, 19, 6, 0)));
});

test('weather pictures and temperatures', () => {
  assert.equal(wxIcon('晴天', false), '☀️');
  assert.equal(wxIcon('晴天', true), '🌙');
  assert.equal(wxIcon('晴時多雲', false), '🌤️');
  assert.equal(wxIcon('多雲', false), '⛅');
  assert.equal(wxIcon('陰天', false), '☁️');
  assert.equal(wxIcon('陰時多雲短暫陣雨', false), '🌧️');
  assert.equal(wxIcon('晴午後短暫雷陣雨', false), '⛈️');
  assert.equal(wxIcon('多雲時晴短暫陣雨', false), '🌦️');
  assert.equal(wxIcon('晴有霧', false), '🌫️');
  assert.equal(wxIcon('', false), '🌡️');
  assert.equal(tempText({ min: 21, max: 24 }), '21–24°');
  assert.equal(tempText({ min: 20, max: 20 }), '20°');
  assert.equal(tempText({ min: -2, max: 5 }), '-2–5°');
  assert.equal(tempText({ min: -999, max: 5 }), '—');
});

test('air quality levels and stations, as core.h', () => {
  assert.deepEqual([-1, 0, 50, 51, 100, 101, 150, 151, 200, 201, 300, 301].map(aqiLevel), [-1, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5]);
  assert.equal(aqiLevel(undefined), -1);
  const list = [{ name: 'A', county: '臺北市', aqi: -1, status: '設備維護' }, { name: 'B', county: '臺北市', aqi: 120, status: '對敏感族群不健康' },
                { name: 'C', county: '花蓮縣', aqi: 20, status: '良好' }];
  assert.equal(sitesIn(list, '臺北市').length, 2);
  assert.equal(pickSite(list, '臺北市', '').name, 'B');
  assert.equal(pickSite(list, '臺北市', 'A').name, 'A');
  assert.equal(pickSite(list, '臺北市', 'C').name, 'B');
  assert.equal(pickSite(list, '高雄市', ''), null);
  setLanguage('en');
  assert.equal(aqiStatus(list[1]), 'Unhealthy for sensitive groups');
  assert.equal(aqiStatus(list[0]), '設備維護');
  setLanguage('zh-TW');
  assert.equal(aqiStatus(list[1]), '對敏感族群不健康');
  assert.equal(aqiStatus({ aqi: 30, status: '' }), '良好');
  assert.equal(aqiStatus({ aqi: 130, status: '良好' }), '對敏感族群不健康');  // the number decides
  assert.equal(aqiStatus({ aqi: -1, status: '' }), '沒有數值');
});

test('intensities and a report’s counties, as core.h', () => {
  assert.deepEqual(['1級', '4級', '5弱', '5強', '6弱', '6強', '7級', '5級', ''].map(intensityRank), [1, 4, 5, 6, 7, 8, 9, 0, 0]);
  setLanguage('en');
  assert.equal(intensityText('5弱'), '5-');
  assert.equal(intensityText('2級'), '2');
  setLanguage('zh-TW');
  assert.equal(intensityText('5弱'), '5弱');
  const q = { areas: [['宜蘭縣', '4級', 4], ['臺北市', '2級', 2], ['臺北市', '3級', 3]] };
  assert.deepEqual(plain(areaOf(q, '臺北市')), ['臺北市', '3級', 3]);
  assert.equal(areaOf(q, '高雄市'), null);
  assert.deepEqual(plain(maxArea(q)), ['宜蘭縣', '4級', 4]);
  assert.equal(maxArea({ areas: [] }), null);
});

test('only CWA’s report pages open', () => {
  assert.equal(reportUrl({ web: 'https://scweb.cwa.gov.tw/zh-tw/earthquake/details/2026082' }), 'https://scweb.cwa.gov.tw/zh-tw/earthquake/details/2026082');
  assert.equal(reportUrl({ web: 'https://example.com/' }), '');
  assert.equal(reportUrl({ web: 'https://scweb.cwa.gov.tw/a b' }), '');
  assert.equal(reportUrl({}), '');
});

test('keys, errors and the status line', () => {
  assert.ok(keyOk('') && keyOk('CWA-12345678-ABCD') && !keyOk('1234567') && !keyOk('bad key!') && !keyOk('x'.repeat(81)));
  setLanguage('en');
  assert.equal(errorText('key'), 'key refused');
  assert.equal(errorText('http:500'), 'server answered 500');
  assert.equal(errorText('net:12002'), 'network error 12002');
  assert.equal(errorText('weird'), 'network error weird');
  const clock = () => '10:05';
  assert.equal(sourceStatus('Air', { busy: true }, clock), 'Air updating…');
  assert.equal(sourceStatus('Air', { busy: false, error: 'timeout', lastEnd: 1 }, clock), 'Air: timed out');
  assert.equal(sourceStatus('Air', { busy: false, error: '', lastEnd: 1 }, clock), 'Air 10:05');
  assert.equal(sourceStatus('Air', { busy: false, error: '', lastEnd: 0 }, clock), '');
  assert.equal(sourceStatus('Air', null, clock), '');
});

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
