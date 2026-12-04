import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { spawn } from 'child_process';
const port = 9343, dir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..') + path.sep;
const B = [[-4,3.5,-34,10,7,16],[10,2.5,-30,8,5,7],[-15,1.75,-24,5,3.5,5],[7,5,-44,4,10,4],[4,2,-17,4,4,4]];
const R = 0.4;
const sd = (x,y,z) => Math.min(...B.map(([cx,cy,cz,w,h,l]) => {
  const dx=Math.max(Math.abs(x-cx)-w/2,0), dy=Math.max(Math.abs(y-cy)-h/2,0), dz=Math.max(Math.abs(z-cz)-l/2,0);
  return Math.hypot(dx,dy,dz); }));
try { fs.rmSync('/tmp/raylib-3d-test-chrome2', { recursive: true, force: true }); } catch {}
const chrome = spawn('google-chrome', ['--headless=new','--no-sandbox','--use-angle=swiftshader','--enable-unsafe-swiftshader',
  `--remote-debugging-port=${port}`,'--user-data-dir=/tmp/raylib-3d-test-chrome2','--window-size=1280,720','about:blank'],{stdio:'ignore'});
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
const pose=async()=>JSON.parse(await ev('JSON.stringify({x:__M._rl_x(),y:__M._rl_y(),z:__M._rl_z(),f:__M._rl_frames()})'));
const key=(type,code,vk,text)=>send('Input.dispatchKeyEvent',{type,code,key:text,windowsVirtualKeyCode:vk});
const KEYS={W:['KeyW',87,'w'],SP:['Space',32,' '],SH:['ShiftLeft',16,'Shift']};
const down=k=>key('rawKeyDown',KEYS[k][0],KEYS[k][1],KEYS[k][2]);
const up=k=>key('keyUp',KEYS[k][0],KEYS[k][1],KEYS[k][2]);
await send('Runtime.enable'); await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride',{width:1280,height:720,deviceScaleFactor:1,mobile:false});
await send('Page.navigate',{url:'file://'+dir+'index.html'});
await sleep(2500);
await shot('shot-buildings-spawn.png');
const start=await pose();
// lock pointer
await send('Input.dispatchMouseEvent',{type:'mousePressed',x:640,y:360,button:'left',buttons:1,clickCount:1});
await send('Input.dispatchMouseEvent',{type:'mouseReleased',x:640,y:360,button:'left',buttons:0,clickCount:1});
await sleep(300);
await send('Input.dispatchMouseEvent',{type:'mouseMoved',x:640,y:360,buttons:0});
await ev('window["__lookX"]=0; window["__lookY"]=0');
for (let i=1;i<=260;i++) await send('Input.dispatchMouseEvent',{type:'mouseMoved',x:640,y:360+i,buttons:0});
await sleep(300);
const lvl=JSON.parse(await ev('JSON.stringify({pitch:__M._rl_pitch(),locked:__M._rl_locked()})'));
let minSd=1e9, maxDt=0, prev=await pose(), maxStep=0, samples=0;
const watch=async (cond, ms)=>{ const t0=Date.now(); let p;
  while(Date.now()-t0<ms){ p=await pose(); samples++; const d=sd(p.x,p.y,p.z); if(d<minSd)minSd=d;
    const st=Math.hypot(p.x-prev.x,p.y-prev.y,p.z-prev.z); if(st>maxStep)maxStep=st; prev=p; if(cond(p))break; await sleep(15);} return p; };
// A: fast forward into the barn
await down('W'); await down('SP');
const A=await watch(p=>false, 5000);
await up('SP'); await up('W'); await sleep(200);
const afterA=await pose();
await shot('shot-buildings-blocked.png');
// B: fly up over the barn and across it
await down('SH'); const up1=await watch(p=>p.y>9, 15000); await up('SH');
await down('W'); await down('SP'); const B2=await watch(p=>p.z<-50, 15000); await up('SP'); await up('W'); await sleep(200);
const afterB=await pose();
await shot('shot-buildings-over.png');
console.log(JSON.stringify({lvl,start,afterA,barnFrontZ:-26,minZExpected:-26+R,up1,afterB,minSignedDistToBoxes:minSd,radius:R,maxStepPerSample:maxStep,samples,logs},null,1));
chrome.kill(); process.exit(0);
