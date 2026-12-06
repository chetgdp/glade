// Headless check of cave_test.html: loads offline with no console errors, ticks at ~64 Hz,
// scrolls with the wheel (and touch on the phone viewport) from the top to the end, and the
// flicker changes between two screenshots 0.5 s apart.
// usage: node verify/verify.mjs [outdir] [desktop|phone]
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { spawn } from 'child_process';
const dir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..') + path.sep;
const out = (process.argv[2] || dir).replace(/\/?$/, '/');
const mode = process.argv[3] || 'desktop';
const phone = mode === 'phone';
const W = phone ? 390 : 1280, H = phone ? 844 : 800;
const pre = phone ? 'cave_article_phone' : 'cave_article';
const port = 9352;
try { fs.rmSync('/tmp/cave-test-chrome', { recursive: true, force: true }); } catch {}
const chrome = spawn('google-chrome', [
  '--headless=new', '--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  `--remote-debugging-port=${port}`, '--user-data-dir=/tmp/cave-test-chrome',
  `--window-size=${W},${H}`, 'about:blank'
], { stdio: 'ignore' });
const sleep = ms => new Promise(r => setTimeout(r, ms));
let targets;
for (let i = 0; i < 50; i++) {
  try { targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); if (targets.find(t => t.type === 'page')) break; } catch {}
  await sleep(200);
}
const ws = new WebSocket(targets.find(t => t.type === 'page').webSocketDebuggerUrl);
await new Promise(r => ws.onopen = r);
let id = 0; const pend = {}; const logs = []; const reqs = [];
ws.onmessage = e => {
  const m = JSON.parse(e.data);
  if (m.id && pend[m.id]) { pend[m.id](m); delete pend[m.id]; }
  if (m.method === 'Runtime.consoleAPICalled') logs.push(['console.' + m.params.type, m.params.args.map(a => a.value ?? a.description).join(' ').slice(0, 400)]);
  if (m.method === 'Runtime.exceptionThrown') logs.push(['exception', JSON.stringify(m.params.exceptionDetails).slice(0, 500)]);
  if (m.method === 'Log.entryAdded') logs.push(['log.' + m.params.entry.level, m.params.entry.text]);
  if (m.method === 'Network.requestWillBeSent') reqs.push(m.params.request.url.slice(0, 80));
};
const send = (method, params = {}) => new Promise(r => { const i = ++id; pend[i] = r; ws.send(JSON.stringify({ id: i, method, params })); });
const ev = async expr => (await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true })).result.result.value;
const shot = async f => fs.writeFileSync(out + f, Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).result.data, 'base64'));
const st = async () => JSON.parse(await ev('JSON.stringify({frames:__M._cv_frames(),ticks:__M._cv_ticks(),light:__M._cv_light(),scroll:__M._cv_scroll(),max:__M._cv_scroll_max(),lines:__M._cv_lines(),col:__M._cv_col_em(),t:performance.now()})'));
const wheel = dy => send('Input.dispatchMouseEvent', { type: 'mouseWheel', x: W / 2, y: H / 3, deltaX: 0, deltaY: dy });
const touch = async (y0, y1, steps) => {
  await send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: W / 2, y: y0 }] });
  for (let i = 1; i <= steps; i++) { await send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [{ x: W / 2, y: y0 + (y1 - y0) * i / steps }] }); await sleep(16); }
  await send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
};
// scroll down with the wheel until the position passes goal (em), then let it settle
const scrollTo = async goal => {
  for (let i = 0; i < 400; i++) {
    const s = await st();
    if (s.scroll >= goal - 0.05) break;
    await wheel(300); await sleep(80);
  }
  await sleep(1200);
};

await send('Runtime.enable'); await send('Log.enable'); await send('Network.enable'); await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride', { width: W, height: H, deviceScaleFactor: 1, mobile: phone });
if (phone) await send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 1 });
await send('Page.navigate', { url: 'file://' + dir + 'cave_test.html' });
await sleep(3000);
const res = { mode, W, H };
res.top = await st();
await shot(pre + '_top.png');
await sleep(500);
res.flick = await st();
await shot(pre + '_top_b.png');                    // flicker pair: _top.png and _top_b.png, 0.5 s apart
if (phone) {                                     // finger up 300 px: the text should follow it down the article
  await touch(H * 0.7, H * 0.7 - 300, 15);
  await sleep(1200);
  res.afterTouch = await st();
}
await scrollTo(res.top.max / 2);
res.mid = await st();
await shot(pre + '_mid.png');
await scrollTo(res.top.max + 10);
for (let i = 0; i < 20; i++) await wheel(400);   // push past the end: must clamp
await sleep(1500);
res.end = await st();
await shot(pre + '_end.png');
res.tick_hz = ((res.flick.ticks - res.top.ticks) / ((res.flick.t - res.top.t) / 1000)).toFixed(1);
res.light_delta = Math.abs(res.flick.light - res.top.light).toFixed(3);
res.nonFile = reqs.filter(u => !u.startsWith('file:') && !u.startsWith('data:'));
res.logs = logs;
console.log(JSON.stringify(res, null, 1));
chrome.kill();
const bad = logs.filter(([k]) => k === 'exception' || k.endsWith('error'));
const clamped = Math.abs(res.end.scroll - res.end.max) < 0.05 && res.top.scroll === 0;
process.exit(bad.length || res.nonFile.length || !clamped || !(res.top.frames > 0) ? 1 : 0);
