'use strict';
const $ = id => document.getElementById(id);
const game = new Camp();
const draw = makeScene($('scene'));
const controls = new Set();
const token = document.querySelector('meta[name="camp"]')?.content || '';
const native = location.hostname === '127.0.0.1' && /^[a-f0-9]{32}$/.test(token);
const browserPad=native?null:new DualSenseWeb();
let pad = {on:0}, pending = 0, mic = false, sound = false, started = false;
let audio, noticeTimer, drag = null, lastPad = 0, lastTilt = 0;
const keymap = {KeyM:'switch',KeyA:'rain', KeyD:'air', Space:'wood', KeyS:'water',
  KeyF:'blow', ArrowLeft:'left', ArrowRight:'right', KeyW:'weather', KeyT:'storm',
  KeyR:'reset', KeyH:'guide', KeyB:'bell', KeyV:'vibrate', KeyG:'calibrate', KeyC:'view'};
function notify(text) {
  $('notice').textContent=text;
  $('notice').classList.add('show');
  clearTimeout(noticeTimer);
  noticeTimer=setTimeout(()=>$('notice').classList.remove('show'),2600);
}
function dialogOpen() {return $('panel').open || $('permission').open;}
function setMic(value) {
  mic=value;
  $('listen').setAttribute('aria-pressed',String(mic));
  $('listen').title=mic?tr('关闭手柄麦克风','Stop controller mic'):tr('启用手柄麦克风','Enable controller mic');
  $('listen').setAttribute('aria-label',$('listen').title);
  $('breath').hidden=!mic;
}
function help() {
  document.body.classList.remove('immersive');
  stopArcade();drag=null;setMic(false);
  if($('panel').open) $('panel').close();
  else if(!$('permission').open) $('panel').showModal();
}
function enableSound(value) {
  sound=value;
  $('audio').setAttribute('aria-pressed',String(value));
  if(sound && !(native && pad.on) && window.AudioContext) {
    audio ||= new AudioContext();
    audio.resume().catch(()=>{});
  }
}
function tone(base) {
  if(!sound || (native && pad.on) || !audio) return;
  for(const [i,factor] of [1,1.5,2].entries()) {
    const osc=audio.createOscillator(),gain=audio.createGain(), t=audio.currentTime+i*.12;
    osc.frequency.value=base*factor;
    gain.gain.setValueAtTime(.036,t);gain.gain.exponentialRampToValueAtTime(.0001,t+.64);
    osc.connect(gain).connect(audio.destination);osc.start(t);osc.stop(t+.66);
  }
}
function act(action) {
  if(action==='guide') return help();
  if(dialogOpen() || !action) return;
  if(action==='view'){document.body.classList.toggle('immersive');return;}
  if(action==='switch')return switchDemo();
  if(arcade)return arcadeAction(action);
  started=true;
  game.act(action);
  switch(action) {
    case 'wood': pending|=1;tone(220);break;
    case 'water': pending|=2;tone(154);break;
    case 'storm': pending|=4;tone(88);break;
    case 'bell': enableSound(true);pending|=8;tone(440);notify(tr('风铃叫醒了小狐狸','The chime woke the fox'));break;
    case 'vibrate': pending|=32;notify(pad.on && pad.source!=='gamepad'?tr('普通震动','Classic rumble'):tr('连接 USB 手柄体验震动','Connect a USB controller for rumble'));break;
    case 'weather': notify(tr(['晴夜','阵雨','初雪'],['Clear sky','Rain','Snow'])[game.weather]);break;
    case 'calibrate': if(native && pad.on){pending|=128;notify(tr('姿态已归零','Tilt centered'));}break;
    case 'reset': started=false;notify(tr('重新守护营火','Campfire reset'));break;
  }
}
function press(action) {
  if(!action || controls.has(action))return;
  controls.add(action);act(action);
}
$('switch').onclick=switchDemo;
$('language').onclick=changeLanguage;
$('connection').onclick=$('guide').onclick=$('close').onclick=help;
$('listen').onclick=()=>{
  if(mic) return setMic(false);
  if(!native || !pad.on) return notify(tr('请用营地程序启动，并连接 USB 手柄。按住 F 可模拟吹气。','Run dualsense_camp.exe with USB connected. Hold F to simulate a gust.'));
  controls.clear();$('permission').showModal();
};
$('cancel').onclick=()=>$('permission').close();
$('allow').onclick=()=>{ $('permission').close();if(pad.on){setMic(true);started=true;} };
$('audio').onclick=()=>{enableSound(!sound);if(sound && !arcade)act('bell');};
$('fullscreen').onclick=async()=>{
  try {if(document.fullscreenElement) await document.exitFullscreen();else await document.documentElement.requestFullscreen();}
  catch {notify(tr('浏览器未允许全屏，可使用 F11','Fullscreen unavailable. Try F11.'));}
};
addEventListener('keydown',e=>{
  if(e.code==='Escape')document.body.classList.remove('immersive');
  const action=(arcade?arcadeKeys:keymap)[e.code];
  if(!action || (dialogOpen() && action!=='guide') || e.ctrlKey || e.altKey || e.metaKey)return;
  if(e.code==='Space' && e.target.matches?.('button:focus-visible') && !arcade)return;
  e.preventDefault();if(!e.repeat)press(action);
});
addEventListener('keyup',e=>controls.delete((arcade?arcadeKeys:keymap)[e.code]));
const buttons=[...document.querySelectorAll('[data-act]')];
for(const button of buttons){
  const action=button.dataset.act;
  button.onpointerdown=e=>{button.setPointerCapture(e.pointerId);press(action);};
  button.onlostpointercapture=()=>controls.delete(action);
  button.onclick=e=>{if(e.detail===0)act(action);};
}
function point(e){drag={x:clamp(e.clientX/innerWidth*3-1.5,-1,1),y:clamp(e.clientY/innerHeight*4-2,-1,1)};}
$('scene').onpointerdown=e=>{
  if(e.button!==0)return;
  $('scene').setPointerCapture(e.pointerId);
  if(arcade){aimAt(e.clientX/innerWidth,e.clientY/innerHeight);tap=true;controls.add('mouse');}
  else {started=true;point(e);}
};
$('scene').onpointermove=e=>{
  if(arcade)aimAt(e.clientX/innerWidth,e.clientY/innerHeight);
  else if(drag!==null)point(e);
};
$('scene').onlostpointercapture=()=>{drag=null;controls.delete('mouse');};
$('breath').onclick=()=>setMic(false);
let paused=false;
function suspend(){stopArcade();drag=null;setMic(false);$('permission').close();if(browserPad)restBrowser();}
addEventListener('blur',()=>{paused=true;suspend();});
addEventListener('focus',()=>{paused=false;});
document.addEventListener('visibilitychange',()=>{if(document.hidden)suspend();});
function status(next) {
  if((!next.on && pad.on) || (next.on && next.session!==pad.session)) {stopArcade();setMic(false);lastTilt=0;$('permission').close();}
  if(next.on && !pad.on && (native || $('usb').hidden))
    notify(tr('手柄已连接 · 按 Options 查看操作','Controller connected · Press Options for controls'));
  if(!next.on && pad.on) notify(tr('手柄已断开 · 已切换键盘','Disconnected · Keyboard controls active'));
  if(next.fault && next.fault!==pad.fault) notify(['',tr('无法使用手柄麦克风，请检查录音权限','Check microphone permission for the controller'),tr('手柄音频端点不可用','Controller audio unavailable'),tr('高清触觉不可用，已改用普通震动','HD haptics unavailable. Using rumble.'),tr('陀螺仪暂不可用','Motion unavailable'),tr('反馈写入失败','Feedback failed')][next.fault]);
  if(next.fault===1) setMic(false);
  const ignoreCreate=next.session!==pad.session;
  pad=next;
  if(!pad.on || paused || document.hidden)return;
  if(native && !arcade && (pad.p & 16384)) {
    if($('permission').open)$('permission').close();
    else if(!dialogOpen())$('listen').click();
    return;
  }
  if(pad.p & 512) return help();
  if(dialogOpen())return;
  if(!ignoreCreate && (pad.p & 256))return switchDemo();
  if(arcade)return arcadePad();
  const commands=['weather','wood','water','calibrate','vibrate','bell',null,null,null,null,'reset',null,null,'storm'];
  commands.forEach((action,i)=>{if(pad.p & (1<<i))act(action);});
  if(pad.d!==8) act(['wood',null,'right',null,'water',null,'left'][pad.d]);
  if(pad.g)act([null,'wood','bell','left','right','wood','water'][pad.g]);
  if(pad.r>.06 || pad.l>.06 || pad.n>0 || axis(pad.rx) || axis(pad.ry))started=true;
  if(pad.p&2048)game.camera=game.lift=0;
}
function pollBrowser(){
  const state=browserPad.read();
  if(!state){
    if(pad.on)status({on:0});
    return;
  }
  const same=pad.session===state.session;
  const touches=state.touches||[];
  status({on:1,session:state.session,source:state.source,buttons:state.buttons,dpad:state.dpad,
    battery:state.battery,pull:state.peak>=.54,gyro:state.gyroRaw,
    p:state.pressed??(state.buttons & ~(same?pad.buttons:0)),d:same && state.dpad===pad.dpad?8:state.dpad,
    lx:state.leftX,ly:state.leftY,rx:state.rightX,ry:state.rightY,
    l:state.leftTrigger,r:state.rightTrigger,n:touches.length,x:touches[0]?.x,y:touches[0]?.y,
    level:0,tilt:0,pitch:0});
}
async function sync(){
  const active=!paused && !document.hidden && !dialogOpen();
  const values=[+active,+$('feedback').checked,+mic,+sound,Math.round(game.heat),
    Math.round(game.wind*100),game.stage,active?pending:0,Math.round(game.rain*100),pad.session||0,arcade?orbit.mode:0];
  pending=0;
  try {
    const response=await fetch('/frame',{method:'POST',headers:{'X-Camp':token,'X-Play':values.join(' ')},
      cache:'no-store',signal:AbortSignal.timeout(1200)});
    if(!response.ok)throw Error('offline');
    status(await response.json()); lastPad=performance.now();
  } catch {status({on:0});}
  setTimeout(sync,document.hidden?500:pad.on?18:250);
}

const text=(id,value)=>{if($(id).textContent!==value)$(id).textContent=value;};
function instruments(){
  $('connection').classList.toggle('online',!!pad.on);
  const basic=pad.source==='gamepad';
  text('device',basic?tr('手柄 · 基础','Gamepad'):pad.on?'USB · '+pad.battery+'%':native?tr('等待 USB','Waiting for USB'):tr('按手柄任意键','Press a pad button'));
  text('mode',basic?tr('已连接标准手柄。支持按键、摇杆和扳机输入。','Standard controller connected. Buttons, sticks and trigger input are active.'):pad.on?tr('DualSense 已连接。按 Options 可继续。','DualSense connected. Press Options to resume.'):tr('按手柄任意键，或用键鼠试玩。完整 USB 反馈请运行 dualsense_camp.exe。','Press a controller button or play with a keyboard and mouse. Run dualsense_camp.exe for full USB feedback.'));
  text('motion',pad.on && !basic?tr('倾角 ','Roll ')+Math.round(pad.tilt)+tr('°  俯仰 ','°  Pitch ')+Math.round(pad.pitch)+'°':tr('可用鼠标拖动画面','Mouse controls available'));
  text('contact',pad.on?tr('触点 ','Touches ')+pad.n+'  L2 / R2  '+Math.round(100*pad.l)+' / '+Math.round(100*pad.r):'');
  text('jack',native && pad.on?(pad.jack?tr('有线耳机','Headphones'):tr('内置扬声器','Built-in speaker')):'');
  if(browserPad)browserLabels();
  $('breath').querySelector('meter').value=pad.level||0;
}
function hud(input){
  if(arcade)return arcadeHud();
  const [lo,hi]=game.target;
  text('stage',game.won?tr('三盏天灯已升空','All lanterns released'):tr('天灯  0','Lantern  0')+(game.stage+1)+'  /  03');
  text('goal',game.won?tr('星火满天','Sky of sparks'):tr('营火热度  ','Heat  ')+Math.round(game.heat)+'°');
  const remaining=(1-game.progress)*(game.stage+3);
  const hint=!game.heat?tr('添柴重新点火','Add wood to relight'):game.balanced?tr('保持 ','Hold for ')+remaining.toFixed(1)+tr(' 秒',' s'):game.heat<lo?tr('鼓风升温','Fan to warm up'):tr('降雨降温','Rain to cool down');
  text('task',game.won?tr('继续露营，或按 L3 / R 再来一次','Keep camping or press L3 / R to restart'):lo+'–'+hi+'°   ·   '+hint);
  $('zone').style.left=lo+'%';$('zone').style.width=(hi-lo)+'%';
  $('heat').style.width=$('needle').style.left=game.heat+'%';
  [...$('lanterns').children].forEach((el,i)=>el.setAttribute('class',game.stage>i?'lit':game.stage===i?'next':''));
  buttons.forEach((button,i)=>{
    const hot=i===0?input.rain>.05:i===1?input.air>.05:controls.has(button.dataset.act);
    button.classList.toggle('active',hot);
    const key=button.querySelector('kbd');
    if(key) {
      key.className=pad.on?(['','','cross','circle'][i]):'';
      key.textContent=(pad.on?['L2','R2','×','○']:['A','D',tr('空格','Space'),'S'])[i];
    }
  });
}
function axis(x){return Math.abs(x)>.13?x:0;}
function readInput(dt) {
  const p=pad.on?pad:{lx:0,ly:0,rx:0,ry:0,tilt:0,l:0,r:0,level:0};
  const held=k=>Number(controls.has(k));
  lastTilt=ease(lastTilt,$('tilt').checked?clamp(p.tilt/42,-1,1):0,6,dt);
  const stick=axis(p.lx)||axis(p.ly)?{x:p.lx,y:p.ly}:null;
  const lure=drag??(p.n?{x:p.x*2-1,y:p.y*2-1}:stick);
  const wind=drag?.x??(p.n?lure.x:axis(p.lx)+lastTilt+held('right')-held('left'));
  return {wind,lure,air:Math.max(p.r,held('air')),rain:Math.max(p.l,held('rain')),
    blow:Math.max(held('blow'),mic?p.level:0,p.n===2?1:0),
    camera:-axis(p.rx),lift:-axis(p.ry)};
}
let prev=performance.now(),lastHud=0;
function frame(now) {
  const dt=Math.min(.08,(now-prev)/1000); prev=now;
  if(native && pad.on && now-lastPad>1500)status({on:0});
  if(browserPad)pollBrowser();
  const input=readInput(dt);
  if(!dialogOpen() && !document.hidden && !paused) {
    if(arcade)updateArcade(dt);
    else updateCamp(dt,input);
  }
  if(browserPad){
    if(browserPad.usb)browserFeedback(now);
    pending=0;
  }
  if(now-lastHud>65){instruments();hud(input);lastHud=now;}
  requestAnimationFrame(frame);
}
function updateCamp(dt,input){
    if(!started)game.time+=dt;
    else if(game.step(dt,input)) {
      pending|=16;tone(523);
      notify(game.won?tr('三盏天灯点亮了山谷','Three lanterns light up the valley'):tr('天灯升空 · 试试下一个火候','Lantern released · Try the next heat band'));
    }
    if(!started)game.wind=ease(game.wind,input.wind,6,dt);
    draw(game,input.lure);
}
if(browserPad)setupBrowser();
localize();
function followRangeLink(){
  if(location.hash==='#arcade' || location.hash==='#range')switchDemo(true);
}
addEventListener('hashchange',followRangeLink);
addEventListener('pageshow',e=>{if(e.persisted)paused=!document.hasFocus();});
followRangeLink();
instruments();hud(readInput(0));requestAnimationFrame(frame);
if(native)sync();
