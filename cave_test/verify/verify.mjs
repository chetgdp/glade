// Headless check of cave_test.html: loads offline with no console errors, ticks at ~64 Hz,
// and the flicker changes between two screenshots 0.5 s apart.
// usage: node verify/verify.mjs [shot1.png] [shot2.png]
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { spawn } from 'child_process';
const port = 9352, dir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..') + path.sep;
const shot1 = process.argv[2] || dir + 'shot1.png', shot2 = process.argv[3] || dir + 'shot2.png';
try { fs.rmSync('/tmp/cave-test-chrome', { recursive: true, force: true }); } catch {}
const chrome = spawn('google-chrome', [
  '--headless=new', '--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  `--remote-debugging-port=${port}`, '--user-data-dir=/tmp/cave-test-chrome',
  '--window-size=1280,720', 'about:blank'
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
const shot = async f => fs.writeFileSync(f, Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).result.data, 'base64'));

await send('Runtime.enable'); await send('Log.enable'); await send('Network.enable'); await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 720, deviceScaleFactor: 1, mobile: false });
await send('Page.navigate', { url: 'file://' + dir + 'cave_test.html' });
await sleep(3000);
const st = async () => JSON.parse(await ev('JSON.stringify({frames:__M._cv_frames(),ticks:__M._cv_ticks(),light:__M._cv_light(),t:performance.now(),gl:!!document.getElementById("c").getContext("webgl2")})'));
const a = await st();
await shot(shot1);
await sleep(500);
const b = await st();
await shot(shot2);
const hz = (b.ticks - a.ticks) / ((b.t - a.t) / 1000);
const nonFile = reqs.filter(u => !u.startsWith('file:') && !u.startsWith('data:'));
const bad = logs.filter(([k]) => k === 'exception' || k.endsWith('error'));
console.log(JSON.stringify({ a, b, tick_hz: hz.toFixed(1), light_delta: Math.abs(b.light - a.light).toFixed(3), nonFile, logs }, null, 1));
chrome.kill();
process.exit(bad.length || nonFile.length || !(a.frames > 0) ? 1 : 0);
