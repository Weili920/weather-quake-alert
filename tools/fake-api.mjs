// A stand-in for CWA's and MOENV's open data, for testing the real exe without the network or
// real keys:   node tools/fake-api.mjs <port> <state.json> [log.txt]
// Then start the exe with --data <folder> --api http://127.0.0.1:<port>/
//
// The answers are the real ones in tests/ (cwa-forecast.json, cwa-quakes.json,
// cwa-quakes-local.json, moenv-aqi.json), changed by state.json, which is read again on every
// request so a test can change things while it runs:
//   { "cwaKey": "TEST-CWA-KEY", "aqiKey": "TEST-AQI-KEY",       keys taken; others get the real refusals
//     "pop": 80, "wx": "陰短暫雨",                                 the forecast's first period (now)
//     "quakes": [{ "time": "2026-12-18T11:30:00+08:00", "mag": 5.1, "depth": 10,
//                  "place": "花蓮縣秀林鄉", "areas": [["花蓮縣", "4級"], ["臺北市", "3級"]] }],
//                                                                  reports put before the real ones
//     "aqi": { "中山": 130 } }                                     a station's AQI
// The forecast's periods are moved to now: the first starts at the last 06:00 or 18:00 in Taiwan.
// Every request is appended to the log, if given.
import { createServer } from 'node:http';
import { readFileSync, appendFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const [port, stateFile, logFile] = process.argv.slice(2);
if (!port || !stateFile) {
  console.error('usage: node tools/fake-api.mjs <port> <state.json> [log.txt]');
  process.exit(1);
}
const tests = join(dirname(dirname(fileURLToPath(import.meta.url))), 'tests');
const read = f => JSON.parse(readFileSync(join(tests, f), 'utf8'));
const H = 3600000, TW = 8 * H;
const two = n => String(n).padStart(2, '0');
// "2026-12-18 18:00:00" (or with sep '/') in Taiwan.
function twText(ms, sep = '-') {
  const t = new Date(ms + TW);
  return t.getUTCFullYear() + sep + two(t.getUTCMonth() + 1) + sep + two(t.getUTCDate()) + ' ' + two(t.getUTCHours()) + ':' + two(t.getUTCMinutes()) + ':' + two(t.getUTCSeconds());
}

function forecast(county, state) {
  const j = read('cwa-forecast.json');
  const loc = j.records.location.find(l => l.locationName === '臺北市');
  loc.locationName = county;
  const now = Date.now(), tod = (now + TW) % (24 * H);
  const first = now - tod + (tod >= 18 * H ? 18 * H : tod >= 6 * H ? 6 * H : -6 * H);
  for (const e of loc.weatherElement)
    e.time.forEach((t, i) => {
      t.startTime = twText(first + i * 12 * H);
      t.endTime = twText(first + (i + 1) * 12 * H);
      if (i === 0 && e.elementName === 'PoP' && state.pop !== undefined) t.parameter.parameterName = String(state.pop);
      if (i === 0 && e.elementName === 'Wx' && state.wx !== undefined) t.parameter.parameterName = state.wx;
    });
  j.records.location = [loc];
  return j;
}

function quakes(file, limit, state) {
  const j = read(file);
  const made = file === 'cwa-quakes.json' ? (state.quakes || []).map(q => {
    const e = JSON.parse(JSON.stringify(j.records.Earthquake[0]));
    e.EarthquakeInfo.OriginTime = q.time;
    e.IssueTime = q.time;
    e.EarthquakeNo = 115900 + Math.floor(Math.random() * 99);
    e.EarthquakeInfo.EarthquakeMagnitude.MagnitudeValue = q.mag;
    e.EarthquakeInfo.FocalDepth = q.depth || 10;
    e.EarthquakeInfo.Epicenter.Location = `測試地點 (位於${q.place})`;
    e.ReportColor = q.mag >= 6 ? '橙色' : q.mag >= 5 ? '黃色' : '綠色';
    e.Intensity.ShakingArea = (q.areas || []).map(a => ({ AreaDesc: a[0] + '地區', CountyName: a[0], InfoStatus: 'observe', AreaIntensity: a[1], EqStation: [] }));
    return e;
  }) : [];
  j.records.Earthquake = made.concat(j.records.Earthquake).slice(0, limit > 0 ? limit : undefined);
  return j;
}

function aqi(state) {
  const j = read('moenv-aqi.json');
  const at = twText(Math.floor(Date.now() / H) * H, '/');
  for (const r of j.records) {
    r.publishtime = at;
    if (state.aqi && state.aqi[r.sitename] !== undefined) r.aqi = String(state.aqi[r.sitename]);
  }
  return j;
}

createServer((req, res) => {
  const url = new URL(req.url, 'http://localhost');
  if (logFile) appendFileSync(logFile, new Date().toISOString() + ' ' + req.url + '\n');
  const state = JSON.parse(readFileSync(stateFile, 'utf8').replace(/^\uFEFF/, ''));
  const send = (code, type, body) => { res.writeHead(code, { 'Content-Type': type }); res.end(body); };
  const json = body => send(200, 'application/json; charset=utf-8', JSON.stringify(body));
  const m = /^\/api\/v1\/rest\/datastore\/([A-Z0-9-]+)$/.exec(url.pathname);
  if (m) {
    if (url.searchParams.get('Authorization') !== state.cwaKey) return send(401, 'application/octet-stream', '401 Forbidden: Authorization key is not correct.');
    if (m[1] === 'F-C0032-001') return json(forecast(url.searchParams.get('locationName') || '臺北市', state));
    const limit = Number(url.searchParams.get('limit') || 0);
    if (m[1] === 'E-A0015-001') return json(quakes('cwa-quakes.json', limit, state));
    if (m[1] === 'E-A0016-001') return json(quakes('cwa-quakes-local.json', limit, state));
  }
  if (url.pathname === '/api/v2/aqx_p_432') {
    if (url.searchParams.get('api_key') !== state.aqiKey) return send(200, 'text/plain; charset=utf-8', 'api_key 不存在。');
    return json(aqi(state));
  }
  send(404, 'text/plain', 'not found');
}).listen(+port, '127.0.0.1', () => console.log('fake API on http://127.0.0.1:' + port + '/'));
