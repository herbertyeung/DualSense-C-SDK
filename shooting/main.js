import {Range,weapons} from './game.js';
import {Scene} from './scene.js';
import {InputManager} from './input.js';
import {OutputManager,unit} from './feedback.js';
import {Sound} from './audio.js';

const $=id=>document.getElementById(id);
function text(id,value){
  const el=$(id);
  if(el.textContent!==String(value))el.textContent=value;
}
const sdk=new DualSenseWeb(),input=new InputManager(sdk),game=new Range(),sound=new Sound();
const output=new OutputManager(sdk,error=>{
  console.error(error);
  pause(tr('USB 写入失败，请重新连接。','USB write failed. Reconnect to retry.'));
});
const reduced=matchMedia('(prefers-reduced-motion: reduce)').matches;
const settings={level:.7,volume:.45,rumble:.8,trigger:.8,lights:true,shake:!reduced,flash:!reduced,reduced};
let english=false,playing=false,connecting=false,scene,frame,previous=0,started=false;
let status='',pad,disposed=false,outputTimer;
const tr=(zh,en)=>english?en:zh;
const storage='ds5RangeSettings';
function save(){
  try {localStorage.setItem(storage,JSON.stringify(settings));}catch{}
}
try {
  english=location.hostname==='127.0.0.1'?document.cookie.split('; ').includes('ds5CampLang=en'):
    localStorage.getItem('ds5CampLang')==='en';
  const saved=JSON.parse(localStorage.getItem(storage));
  for(const key in settings){
    if(typeof saved?.[key]===typeof settings[key])
      settings[key]=typeof settings[key]==='number'?unit(saved[key]):saved[key];
  }
}catch{}
function sync(key){
  const el=$(key);
  if(el.type==='range'){
    el.value=Math.round(settings[key]*100);
    el.title=el.value+'%';
  }else el.checked=settings[key];
}
for(const key in settings){
  const el=$(key);
  sync(key);
  el.oninput=()=>{
    settings[key]=el.type==='range'?el.valueAsNumber/100:el.checked;
    sync(key);save();
    if(key==='volume')labels();
  };
}

function labels(){
  const usb=input.capabilities.adaptiveTriggers;
  const battery=usb && pad?.battery?' · '+pad.battery+'%':'';
  text('device',usb?'DualSense USB'+battery:pad?tr('手柄 · 仅输入','Gamepad · input only'):tr('键鼠试玩','Keyboard & mouse'));
  for(const id of ['usb','connect']){
    text(id,connecting?tr('连接中…','Connecting…'):usb?tr('断开 USB','Disconnect USB'):tr('连接 USB','Connect USB'));
    $(id).disabled=connecting || !navigator.hid;
  }
  $('usb').hidden=!navigator.hid;
  $('usb').classList.toggle('available',!usb);
  $('connection').classList.toggle('online',usb);
  $('audio').setAttribute('aria-pressed',String(settings.volume>0));
  text('pauseLabel',playing?tr('暂停','Pause'):tr('操作指南','Controls'));
  for(const [id,label] of Object.entries({
    exit:tr('返回营地','Return to Camp')+' (Create / M)',
    full:tr('切换全屏','Toggle fullscreen')+' (F)',
    audio:tr('切换声音','Toggle sound'),
    connection:$('device').textContent,
    pause:$('pauseLabel').textContent+' (H)'
  })){
    $(id).title=label;
    $(id).setAttribute('aria-label',label);
  }
  text('title',started?tr('训练已暂停','Paused'):tr('射击训练场','Shooting range'));
  $('usbHint').hidden=usb || connecting;
  text('usbTitle',pad?.source==='gamepad'
    ?tr('已检测到手柄 · 仅基础输入','Controller detected · Input only')
    :tr('尚未连接 PS5 手柄','PS5 controller not connected'));
  text('usbHelp',navigator.hid
    ?tr('用数据线接好 DualSense，点击「连接 USB」，在浏览器中选择手柄并授权，才能启用扳机阻力、震动和灯光。','Plug in your DualSense, click Connect USB and select the controller to enable adaptive triggers, rumble and lights.')
    :tr('此浏览器不支持 WebHID。请使用桌面版 Chrome 或 Edge 开启手柄反馈。','WebHID unavailable. Use desktop Chrome or Edge for controller feedback.'));
  const demo=pad?.source==='gamepad'?tr('仅用基础输入试玩','Try input only'):tr('键鼠试玩','Try keyboard & mouse');
  text('resume',usb?(started?tr('继续训练','Resume'):tr('进入训练场','Enter range')):demo);
  text('info',status || (usb?tr('DualSense USB 已连接','DualSense USB connected'):
    connecting?tr('请在浏览器中选择 DualSense。','Select DualSense in the browser prompt.'):''));
  $('connect').hidden=!navigator.hid || usb;
  $('entry').classList.toggle('demo',!usb && !!navigator.hid);
  $('resume').disabled=!scene || connecting;
}
function localize(){
  document.documentElement.lang=english?'en':'zh-CN';
  text('lang',tr('EN','中文'));
  for(const el of document.querySelectorAll('[data-en]')){
    el.dataset.zh??=el.textContent;
    el.textContent=tr(el.dataset.zh,el.dataset.en);
  }
  labels();
}
$('lang').onclick=()=>{
  english=!english;
  localize();
  const code=tr('zh','en');
  try{
    if(location.hostname==='127.0.0.1')document.cookie='ds5CampLang='+code+'; SameSite=Strict; Path=/; Max-Age=31536000';
    else localStorage.setItem('ds5CampLang',code);
  }catch{}
};
let previousVolume=.45;
$('audio').onclick=()=>{
  if(settings.volume){
    previousVolume=settings.volume;
    settings.volume=0;
  }else settings.volume=previousVolume;
  sync('volume');save();labels();
  if(playing)sound.start(settings.volume);
};

function pause(reason=''){
  playing=false;
  clearInterval(outputTimer);
  status=reason;
  const reset=output.stop();
  game.cancel();input.reset();sound.stop();
  if(document.pointerLockElement)document.exitPointerLock();
  $('menu').open=true;
  labels();
  return reset;
}
function resume(){
  if(!scene || playing || connecting || document.hidden || !document.hasFocus())return;
  void sound.unlock().catch(console.warn);
  sound.start(settings.volume);
  $('menu').open=false;
  document.activeElement?.blur();
  input.reset();
  output.start();
  if(sdk.usb)outputTimer=setInterval(()=>output.update(game,settings,performance.now()),16);
  status='';
  playing=started=true;
  labels();
}
$('resume').onclick=resume;
$('pause').onclick=()=>{
  if(playing)pause();
  $('menu').querySelector('details').open=false;
  $('controls').open=true;
};
$('connection').onclick=()=>{
  if(playing)pause();
  $('menu').querySelector('details').open=true;
  ($('connect').hidden?$('resume'):$('connect')).focus();
};
$('stop').onclick=()=>pause(tr('已停止反馈。选择继续才会恢复。','Feedback stopped. Select Resume to reactivate.'));
async function returnToCamp(){
  await pause();
  await sdk.disconnect();
  location.assign($('exit').href);
}
$('exit').onclick=e=>{
  e.preventDefault();
  void returnToCamp();
};
$('usb').onclick=$('connect').onclick=async()=>{
  if(connecting)return;
  connecting=true;
  void pause();
  try{
    if(sdk.usb)await sdk.disconnect();
    else if(await sdk.connect('../dualsense.wasm')){
      if(disposed)await sdk.disconnect();
      else await output.stop();
    }else status=tr('未选择设备，可重试或直接试玩。','No device selected. Retry or play without USB.');
  }catch(error){
    console.warn(error);
    status=tr('连接未完成，请检查 USB 数据线和浏览器授权。','Check the USB cable and device permission, then retry.');
  }finally{
    connecting=false;
    labels();
  }
};
$('full').onclick=async()=>{
  try{
    if(document.fullscreenElement)await document.exitFullscreen();
    else await document.documentElement.requestFullscreen();
  }catch{pause(tr('此浏览器无法切换全屏。','Fullscreen unavailable.'));}
};

function action(event){
  if(!event)return;
  if(event.name==='switch' || event.name==='reload'){
    sound.start(settings.volume);
    output.update(game,settings,event.time,true);
  }
  sound.play(event);
}
function select(index){
  if(playing)action(game.select(index,performance.now()));
}
function cycle(delta){
  select(((game.switching?.index??game.index)+delta+weapons.length)%weapons.length);
}
const buttons=weapons.map((weapon,i)=>{
  const button=document.createElement('button');
  button.textContent=(i+1)+'　'+weapon.name;
  button.onclick=()=>select(i);
  $('weapons').append(button);
  return button;
});

addEventListener('keydown',e=>{
  if(e.repeat)return;
  if(e.code==='KeyM' && !e.ctrlKey && !e.altKey && !e.metaKey)return void returnToCamp();
  if(e.code==='KeyH' && !e.ctrlKey && !e.altKey && !e.metaKey)return $('pause').click();
  if(e.code==='Escape' && playing)return void pause();
  if(e.code==='KeyF')return $('full').click();
  if(!playing)return;
  if(e.code==='KeyP' && canvas.requestPointerLock){
    if(document.pointerLockElement)document.exitPointerLock();
    else canvas.requestPointerLock()?.catch(console.warn);
  }
  if(e.code==='Space'){e.preventDefault();input.tap=true;}
  input.keys.add(e.code);
  if(e.code==='KeyR')action(game.load(performance.now()));
  if(e.code==='KeyQ')cycle(-1);
  if(e.code==='KeyE')cycle(1);
  if(/^Digit[123]$/.test(e.code))select(Number(e.key)-1);
});
addEventListener('keyup',e=>input.keys.delete(e.code));
const canvas=$('world');
canvas.oncontextmenu=e=>e.preventDefault();
canvas.onpointerdown=e=>{
  if(!playing)return;
  if(e.button===0){input.keys.add('fire');input.tap=true;}
  if(e.button===2)input.keys.add('aim');
};
addEventListener('pointerup',e=>input.keys.delete(e.button===2?'aim':'fire'));
canvas.onpointercancel=()=>pause();
canvas.onmousemove=e=>{
  if(playing && e.buttons!==4){
    const k=.0017*(1-.5*game.aim);
    scene.look(e.movementX*k,e.movementY*k);
  }
};
canvas.ondblclick=e=>e.preventDefault();

function hud(now,controls){
  const w=game.weapon;
  buttons.forEach((b,i)=>b.classList.toggle('active',i===game.index));
  const age=now-game.effect?.time;
  text('hits',game.hits+' / '+game.shots);
  text('destroyed',tr('击破 ','BROKEN ')+game.destroyed);
  text('rounds',String(game.ammo).padStart(2,'0'));
  text('size',' / '+w.size);
  text('mode',[tr('单发','SEMI'),tr('全自动','AUTO'),tr('蓄力释放','CHARGE')][game.index]);
  text('message',game.reload?tr('换弹中…','RELOADING'):game.switching?weapons[game.switching.index].name:
    game.effect?.destroyed && age<560?tr('靶标击破','TARGET DOWN'):
    !game.ammo?tr('空仓 · □ / R 换弹','EMPTY · □ / R RELOAD'):
    game.charge?tr('蓄力 ','CHARGE ')+Math.round(game.charge*100)+'%':
    game.effect?.hit && age<280?tr('命中','HIT'):'');
  $('marker').style.opacity=game.effect?.hit?unit(1-age/270):0;
  $('reticle').style.setProperty('--gap',(12-6*game.aim+(game.effect?.shot?unit(1-age/170)*12:0))+'px');
  $('bar').style.setProperty('--progress',100*(game.charge || game.ammo/w.size)+'%');
  document.body.style.setProperty('--accent',game.ammo?w.color:'#ff6374');
  $('l').value=controls.l;$('r').value=controls.r;
}
function update(){
  const now=performance.now();
  const dt=Math.min(.05,(now-previous)/1000);
  previous=now;
  const c=input.read();
  pad=c.pad;
  if(c.pressed&256 && document.hasFocus() && !document.hidden)void returnToCamp();
  if(c.lost && playing)pause(tr('设备已断开，可重新连接或继续试玩。','Controller lost. Reconnect or continue without USB.'));
  if(c.pressed & 516 && playing)pause();
  else if(!playing && c.pressed&2)resume();
  if(playing){
    if(c.pressed&1)action(game.load(now));
    if(c.pressed&16 || c.direction===6)cycle(-1);
    if(c.pressed&40 || c.direction===2)cycle(1);
    if(c.direction===0 || c.direction===4){
      settings.level=unit(settings.level+(c.direction===0?.1:-.1));
      sync('level');save();
    }
    const speed=dt*(1.45-.85*game.aim);
    scene.look(c.x*speed,c.y*speed);
    scene.x=Math.max(-1.4,Math.min(1.4,scene.x+c.move*dt*2));
    const event=game.step(now,dt,c,scene,settings.shake && !settings.reduced);
    action(event);
    sound.charge(game.charge);
    output.update(game,settings,now,!!event);
    hud(now,c);
  }
  const source=pad?.source || '';
  if(source!==lastSource || pad?.battery!==lastBattery){
    lastSource=source;
    lastBattery=pad?.battery;
    labels();
  }
  if(playing || dirty){
    scene.render(game,settings,now);
    dirty=false;
  }
  frame=requestAnimationFrame(update);
}
let dirty=true,lastSource='',lastBattery;
addEventListener('resize',()=>{dirty=true;});
addEventListener('blur',()=>{if(playing)pause();});
document.addEventListener('visibilitychange',()=>{if(document.hidden)pause();});
addEventListener('pagehide',e=>{
  void pause();
  void sdk.disconnect();
  if(!e.persisted){
    disposed=true;
    cancelAnimationFrame(frame);
    scene?.dispose();
    void sound.dispose();
  }
});
addEventListener('error',()=>pause(tr('运行错误，反馈已暂停。请刷新。','Runtime error. Refresh to retry.')));
addEventListener('unhandledrejection',()=>pause(tr('操作失败，反馈已暂停。','Operation failed. Feedback paused.')));
canvas.addEventListener('webglcontextlost',()=>pause(tr('图形上下文丢失，请刷新。','Graphics context lost. Refresh to retry.')));
try{
  scene=new Scene(canvas);
  frame=requestAnimationFrame(update);
}catch(error){
  console.error(error);
  status=tr('需要 WebGL 2。请启用图形加速或返回营地。','Enable WebGL 2 or return to Camp.');
}
localize();
