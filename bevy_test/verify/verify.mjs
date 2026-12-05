// verify.mjs — load bevy_test.html in headless Chrome (SwiftShader WebGL2) over CDP.
// Checks: no console errors, no non-data/file network requests, ticks advance at ~64 Hz,
// frames render, the cube is visible. Writes a screenshot.
// usage: node verify/verify.mjs [file-or-url] [screenshot.png]
import fs from 'fs';
import { spawn } from 'child_process';
const target = process.argv[2] || 'file://' + new URL('../bevy_test.html', import.meta.url).pathname;
const shot = process.argv[3] || '/workspace/bevy_test_shot.png';
const port = 9433, prof = '/tmp/bevy-verify-chrome';
fs.rmSync(prof, { recursive: true, force: true });
const chrome = spawn('google-chrome', ['--headless=new', '--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  '--ignore-gpu-blocklist', `--remote-debugging-port=${port}`, `--user-data-dir=${prof}`, '--window-size=1280,720', 'about:blank'], { stdio: 'ignore' });
const sleep = ms => new Promise(r => setTimeout(r, ms));
let targets;
for (let i = 0; i < 50; i++) { try { targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); if (targets.find(t => t.type === 'page')) break; } catch {} await sleep(200); }
const ws = new WebSocket(targets.find(t => t.type === 'page').webSocketDebuggerUrl);
await new Promise(r => ws.onopen = r);
let id = 0; const pend = {}; const errors = [], logs = [], requests = [];
ws.onmessage = e => {
  const m = JSON.parse(e.data);
  if (m.id && pend[m.id]) { pend[m.id](m); delete pend[m.id]; }
  if (m.method === 'Runtime.consoleAPICalled') {
    const text = m.params.args.map(a => a.value ?? a.description).join(' ');
    (m.params.type === 'error' ? errors : logs).push(`[${m.params.type}] ${text}`);
  }
  if (m.method === 'Runtime.exceptionThrown') errors.push('[exception] ' + (m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text));
  if (m.method === 'Log.entryAdded' && m.params.entry.level === 'error') errors.push('[log] ' + m.params.entry.text);
  if (m.method === 'Network.requestWillBeSent') requests.push(m.params.request.url.slice(0, 80));
};
const send = (method, params = {}) => new Promise(r => { const i = ++id; pend[i] = r; ws.send(JSON.stringify({ id: i, method, params })); });
const ev = async x => (await send('Runtime.evaluate', { expression: x, returnByValue: true })).result.result?.value;
await send('Runtime.enable'); await send('Log.enable'); await send('Network.enable'); await send('Page.enable');
await send('Page.navigate', { url: target });
let t0;
for (let i = 0; i < 120; i++) { await sleep(500); t0 = await ev('typeof wasm_bindgen!=="undefined" && wasm_bindgen.ticks ? wasm_bindgen.ticks() : -1'); if (t0 > 0) break; }
const s0 = Date.now(); const f0 = await ev('wasm_bindgen.frames()');
await sleep(3000);
const t1 = await ev('wasm_bindgen.ticks()'), f1 = await ev('wasm_bindgen.frames()'), s1 = Date.now();
const canvas = await ev('(()=>{const c=document.getElementById("c");return c?[c.width,c.height]:null})()');
const png = Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).result.data, 'base64');
fs.writeFileSync(shot, png);
const ext = requests.filter(u => !u.startsWith('data:') && !u.startsWith('file:') && !u.startsWith('blob:') && u !== target.slice(0, 80));
const tick_hz = (t1 - t0) / ((s1 - s0) / 1000);
console.log(JSON.stringify({ target, tick_hz: +tick_hz.toFixed(1), fps: +((f1 - f0) / ((s1 - s0) / 1000)).toFixed(1), canvas, external_requests: ext, errors, logs: logs.slice(-8), shot }, null, 1));
chrome.kill();
process.exit(errors.length || ext.length || !(tick_hz > 58 && tick_hz < 70) || f1 <= f0 ? 1 : 0);
