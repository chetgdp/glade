import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { spawn } from 'child_process';
const port = 9342, dir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..') + path.sep;
const SENS = 1.0, MYAW = 0.022, DEG = Math.PI / 180;
const radPerCount = SENS * MYAW * DEG;
function scaleFOVByWidthRatio(fovDegrees, ratio) {
  const half = fovDegrees * (0.5 * Math.PI / 180);
  let t = Math.tan(half);
  t *= ratio;
  return (180 / Math.PI) * Math.atan(t) * 2;
}
try { fs.rmSync('/tmp/raylib-3d-test-chrome', { recursive: true, force: true }); } catch {}
const chrome = spawn('google-chrome', [
  '--headless=new', '--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  `--remote-debugging-port=${port}`, '--user-data-dir=/tmp/raylib-3d-test-chrome',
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
  if (m.method === 'Log.entryAdded') logs.push(['log.' + m.params.entry.level, m.params.entry.text + ' ' + (m.params.entry.url || '')]);
  if (m.method === 'Network.requestWillBeSent') reqs.push(m.params.request.url.slice(0, 80));
};
const send = (method, params = {}) => new Promise(r => { const i = ++id; pend[i] = r; ws.send(JSON.stringify({ id: i, method, params })); });
const ev = async expr => (await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true })).result.result.value;
const shot = async n => fs.writeFileSync(dir + n, Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).result.data, 'base64'));
const pose = async () => ev('JSON.stringify({x:__M._rl_x(),y:__M._rl_y(),z:__M._rl_z(),pitch:__M._rl_pitch(),yaw:__M._rl_yaw(),locked:__M._rl_locked(),frames:__M._rl_frames(),fovx:__M._rl_fovx(),fovy:__M._rl_fovy(),aspect:__M._rl_aspect()})').then(JSON.parse);
const mouseMoved = (x, y) => send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y, buttons: 0 });

await send('Runtime.enable'); await send('Log.enable'); await send('Network.enable'); await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 720, deviceScaleFactor: 1, mobile: false });
await send('Page.navigate', { url: 'file://' + dir + 'index.html' });
await sleep(2500);

const info = JSON.parse(await ev(`JSON.stringify({
  c:(()=>{const r=document.getElementById('c').getBoundingClientRect();return [r.x,r.y,r.width,r.height]})(),
  buf:[document.getElementById('c').width,document.getElementById('c').height],
  body:document.body.innerText,
  children:[...document.body.children].map(e=>e.tagName)
})`));

const start = await pose();
await shot('shot-1-source-fov.png');

const aspect = 1280 / 720;
const expH = scaleFOVByWidthRatio(90, aspect / (4 / 3));
const expV = 2 * Math.atan(Math.tan(expH * 0.5 * DEG) / aspect) / DEG;

// lock
await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 640, y: 360, button: 'left', buttons: 1, clickCount: 1 });
await sleep(30);
await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 640, y: 360, button: 'left', buttons: 0, clickCount: 1 });
await sleep(300);
const lockInfo = JSON.parse(await ev(`JSON.stringify({el:document.pointerLockElement&&document.pointerLockElement.id,locked:__M._rl_locked()})`));
await ev('window["__lookX"]=0; window["__lookY"]=0');
await mouseMoved(640, 360);
await ev('window["__lookX"]=0; window["__lookY"]=0');
const afterClick = await pose();

const COUNTS = 400;
for (let i = 1; i <= COUNTS; i++) await mouseMoved(640 + i, 360);
await sleep(200);
const afterRight = await pose();

await ev('window["__lookX"]=0; window["__lookY"]=0');
await mouseMoved(640 + COUNTS, 360);
await ev('window["__lookX"]=0; window["__lookY"]=0');
for (let i = 1; i <= 200; i++) await mouseMoved(640 + COUNTS, 360 - i);
await sleep(200);
const afterUp = await pose();

const ext = await ev(`JSON.stringify([...document.querySelectorAll('[src],[href]')].map(e=>e.src||e.href))`);
const yawExp = COUNTS * radPerCount;
const yawGot = afterRight.yaw - afterClick.yaw;
const pitchExp = 200 * radPerCount;
const pitchGot = afterUp.pitch - afterRight.pitch;

console.log(JSON.stringify({
  info,
  fov: { aspect: start.aspect, fovx: start.fovx, fovy: start.fovy, expH, expV, oldFovy: 60 },
  fovHClose: Math.abs(start.fovx - expH) < 0.01,
  fovVClose: Math.abs(start.fovy - expV) < 0.01,
  aspectClose: Math.abs(start.aspect - aspect) < 0.001,
  lockInfo, afterClick, afterRight, afterUp,
  yawExp, yawGot, yawErr: yawGot - yawExp,
  pitchExp, pitchGot, pitchErr: pitchGot - pitchExp,
  yawClose: Math.abs(yawGot - yawExp) < 0.002,
  pitchClose: Math.abs(pitchGot - pitchExp) < 0.002,
  lookRight: yawGot > 0,
  lookUp: pitchGot > 0,
  canvasOnly: info.body === '' && info.children[0] === 'CANVAS',
  ext: JSON.parse(ext), logs, reqs
}, null, 1));
chrome.kill();
process.exit(0);
