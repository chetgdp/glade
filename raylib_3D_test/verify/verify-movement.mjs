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

// Jump height
await tap('SP'); let o=await watch(900);
R.jump={maxEyeY:Math.max(...o.map(p=>p.y)), rise:Math.max(...o.map(p=>p.y))-R.spawn.y, end:o.at(-1).y, stamina:o.at(-1).st};
// Air jump + down dash
await sleep(300);
await tap('SP'); await sleep(250); await tap('SP'); o=await watch(350);
const ajMax=Math.max(...o.map(p=>p.y)); await tap('CT',30); await sleep(60); await tap('CT',30); const o2=await watch(600);
R.airJump={maxEyeY:ajMax, staminaAfter:o2[0].st, downDashMinVy:Math.min(...o2.map(p=>p.vy)), landedGrounded:flags(o2.at(-1).s).grounded};
await sleep(5000); // regen

// Walk speed
await down('W'); o=await watch(1200); await up('W'); await sleep(600);
R.walk={hspeedMax:Math.max(...o.map(p=>p.hs)), eyeY:o.at(-1).y, z:o.at(-1).z};
// Dash
let p0=await pose(); await down('W'); await tap('SH'); o=await watch(800); await up('W'); await sleep(500);
const dashSamples=o.filter(p=>flags(p.s).dash);
R.dash={hspeedMax:Math.max(...o.map(p=>p.hs)), dashTimeMs:dashSamples.length?dashSamples.at(-1).t-dashSamples[0].t:0,
  distDuringDash: dashSamples.length? Math.abs(dashSamples.at(-1).z-p0.z):0, zEnd:(await pose()).z, staminaUsed:p0.st-o.at(-1).st};
await sleep(4600);
// Dash slide (Shift, then hold Ctrl)
await down('S'); await until(p=>p.z>-14); await up('S'); await sleep(900);
p0=await pose(); await down('W'); await tap('SH'); await sleep(120); await down('CT'); o=await watch(1200); await up('CT'); await up('W');
R.dashSlide={sawSlide:o.some(p=>flags(p.s).slide), minEyeAboveFeet:Math.min(...o.map(p=>p.y-p.fy)), hsAtSlideStart:(o.find(p=>flags(p.s).slide)||{}).hs, endState:flags(o.at(-1).s), z:o.at(-1).z};
await sleep(800);
// Collision into barn front face (z = -26): walk, then dash
await down('W'); o=await watch(3500); await tap('SH'); o=o.concat(await watch(1000)); await up('W');
R.barn={minZ:Math.min(...o.map(p=>p.z)), expected:-26+0.4, x:o.at(-1).x};
await shot('shot-move-barn-wall.png');
await sleep(300);
// Wall jump off the barn face (W held toward the wall)
p0=await pose(); await down('W'); await tap('SP'); await sleep(250); await tap('SP'); o=await watch(900); await up('W');
R.wallJump={stBefore:p0.st, stAfter:o[3].st, maxEyeY:Math.max(...o.map(p=>p.y)), vyAfter:Math.max(...o.slice(0,6).map(p=>p.vy))};
await sleep(4000);

// Mantle onto the hut (4 m tall, south face z = -15)
await down('S'); await until(p=>p.z>-12); await up('S'); await sleep(300);
await down('D'); await until(p=>p.x>3.8); await up('D'); await sleep(500);
await down('W'); await down('SP'); o=await watch(1500); await up('SP'); await up('W'); await sleep(300);
R.mantle={sawMantleMode:o.some(p=>(p.s>>8)===1), feetY:(await pose()).fy, eyeY:(await pose()).y};
await shot('shot-move-hut-roof.png');

// Jump pad onto the barn roof
await down('S'); await until(p=>p.z>-13.5 && p.fy<0.01); await up('S'); await sleep(800);
R.padApproach=await nudge('z',-10,'S','W',0.4);
await down('A'); o=await until(p=>p.vy>5 || p.x<-6, 6000); await up('A');
const o0=o; o=await watch(3000);
const f=await pose();
R.pad={launched:o0.vy>5, apexFeet:Math.max(...o.map(p=>p.fy)), endFeetY:f.fy, x:f.x, z:f.z, grounded:flags(f.s).grounded};
await shot('shot-move-barn-roof.png');

// Zipline: walk west off the barn to under the line at x = -12
await down('A'); await until(p=>p.x<-10.5, 6000); await up('A'); await sleep(800);
await nudge('x',-12,'D','A',0.5);
await ev('window["__lookY"]=-3400');   // look up ~75 deg
await sleep(300);
const under=await pose();
await down('SP'); o=await watch(1500); await up('SP');
R.zip={under, sawAttach:o.some(p=>(p.s>>8)===2), sawRide:o.some(p=>(p.s>>8)===3), rideHs:(o.filter(p=>(p.s>>8)===3).at(-1)||{}).hs, eyeY:o.at(-1).y};
await shot('shot-move-zipline-ride.png');
await tap('CT',30); o=await watch(1000);
R.zip.drop={hsAfter:o.slice(0,5).map(p=>p.hs.toFixed(2)), hs1s:o.at(-1).hs, mode:o.at(-1).s>>8};
await ev('window["__lookY"]=3400');
await sleep(2000);
await shot('shot-move-after-zip.png');
console.log(JSON.stringify({R,logs},null,1));
chrome.kill(); process.exit(0);
