import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { spawn } from 'child_process';
const port = 9344, dir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..') + path.sep;
try { fs.rmSync('/tmp/raylib-3d-test-chrome3', { recursive: true, force: true }); } catch {}
const chrome = spawn('google-chrome', ['--headless=new','--no-sandbox','--use-angle=swiftshader','--enable-unsafe-swiftshader',
  `--remote-debugging-port=${port}`,'--user-data-dir=/tmp/raylib-3d-test-chrome3','--window-size=1280,720','about:blank'],{stdio:'ignore'});
const sleep = ms => new Promise(r => setTimeout(r, ms));
let targets;
for (let i=0;i<50;i++){ try{ targets=await (await fetch(`http://127.0.0.1:${port}/json`)).json(); if(targets.find(t=>t.type==='page'))break;}catch{} await sleep(200); }
const ws = new WebSocket(targets.find(t=>t.type==='page').webSocketDebuggerUrl);
await new Promise(r=>ws.onopen=r);
let id=0; const pend={}; const logs=[];
ws.onmessage = e => { const m=JSON.parse(e.data); if(m.id&&pend[m.id]){pend[m.id](m);delete pend[m.id];}
  if(m.method==='Runtime.exceptionThrown') logs.push(JSON.stringify(m.params.exceptionDetails).slice(0,300)); };
const send=(method,params={})=>new Promise(r=>{const i=++id;pend[i]=r;ws.send(JSON.stringify({id:i,method,params}));});
const ev=async x=>(await send('Runtime.evaluate',{expression:x,returnByValue:true})).result.result.value;
const shot=async n=>fs.writeFileSync(dir+n,Buffer.from((await send('Page.captureScreenshot',{format:'png'})).result.data,'base64'));
const pose=async()=>JSON.parse(await ev('JSON.stringify({x:__M._rl_x(),y:__M._rl_y(),z:__M._rl_z(),fy:__M._rl_feet_y(),hs:__M._rl_hspeed(),vy:__M._rl_vy(),st:__M._rl_stamina(),s:__M._rl_state(),p:__M._rl_pitch()})'));
const KEYS={W:['KeyW',87,'w'],A:['KeyA',65,'a'],S:['KeyS',83,'s'],D:['KeyD',68,'d'],SP:['Space',32,' '],SH:['ShiftLeft',16,'Shift'],CT:['ControlLeft',17,'Control'],F:['KeyF',70,'f']};
const down=k=>send('Input.dispatchKeyEvent',{type:'rawKeyDown',code:KEYS[k][0],key:KEYS[k][2],windowsVirtualKeyCode:KEYS[k][1]});
const up=k=>send('Input.dispatchKeyEvent',{type:'keyUp',code:KEYS[k][0],key:KEYS[k][2],windowsVirtualKeyCode:KEYS[k][1]});
const tap=async (k,ms=40)=>{ await down(k); await sleep(ms); await up(k); };
const watch=async (ms, cond=()=>false)=>{ const t0=Date.now(); const out=[]; while(Date.now()-t0<ms){ const p=await pose(); p.t=Date.now()-t0; out.push(p); if(cond(p))break; await sleep(8);} return out; };
const until=async (cond, ms=8000)=>{ const o=await watch(ms,cond); return o[o.length-1]; };
const flags=s=>({grounded:!!(s&1),crouch:!!(s&2),slide:!!(s&4),dash:!!(s&8),mode:s>>8});
const R={};
// Nudge one axis to a target with short key taps (walking overshoots by ~2-3 m under CDP latency).
const nudge=async (axis,target,keyPlus,keyMinus,tol=0.5)=>{ for(let i=0;i<40;i++){ const p=await pose(); const d=target-p[axis];
  if(Math.abs(d)<tol) return p; const k=d>0?keyPlus:keyMinus; await down(k); await sleep(Math.min(120,40+Math.abs(d)*40)); await up(k); await sleep(450);} return pose(); };
await send('Runtime.enable'); await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride',{width:1280,height:720,deviceScaleFactor:1,mobile:false});
await send('Page.navigate',{url:'file://'+dir+'index.html'});
await sleep(2500);
await shot('shot-move-spawn.png');
await send('Input.dispatchMouseEvent',{type:'mousePressed',x:640,y:360,button:'left',buttons:1,clickCount:1});
await send('Input.dispatchMouseEvent',{type:'mouseReleased',x:640,y:360,button:'left',buttons:0,clickCount:1});
await sleep(400);
await ev('window["__lookX"]=0; window["__lookY"]=0');
R.spawn=await pose();

// Dash-jump: Shift, then Space ~0.4 s later (window 0.30-0.55 s)
let p0=await pose(); await down('W'); await tap('SH',30); await sleep(370); await tap('SP',30); let o=await watch(1600); await up('W');
R.dashJump={hsMax:Math.max(...o.map(p=>p.hs)), vyMax:Math.max(...o.map(p=>p.vy)), apexEye:Math.max(...o.map(p=>p.y)), staminaUsed:p0.st-Math.min(...o.map(p=>p.st)), travel:Math.hypot(o.at(-1).x-p0.x,o.at(-1).z-p0.z)};
await sleep(4000);
// Early Space locks the dash-jump out
p0=await pose(); await down('S'); await tap('SH',30); await sleep(100); await tap('SP',30); o=await watch(900); await up('S');
R.earlySpace={vyMax:Math.max(...o.map(p=>p.vy)), hsMax:Math.max(...o.map(p=>p.hs))};
console.log(JSON.stringify({R,logs},null,1));
chrome.kill(); process.exit(0);
