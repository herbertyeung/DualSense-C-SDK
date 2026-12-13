'use strict';
const $ = id => document.getElementById(id);
const game = new Camp();
const draw = makeScene($('scene'));
const controls = new Set();
const token = document.querySelector('meta[name="camp"]')?.content || '';
const native = location.hostname === '127.0.0.1' && /^[a-f0-9]{32}$/.test(token);
let pad = {on:0}, pending = 0, mic = false, sound = false, started = false;
let audio, noticeTimer, drag = null, lastPad = 0, lastTilt = 0;
const keymap = {KeyA:'rain', KeyD:'air', Space:'wood', KeyS:'water',
  KeyF:'blow', ArrowLeft:'left', ArrowRight:'right', KeyW:'weather', KeyT:'storm',
  KeyR:'reset', KeyH:'guide', KeyB:'bell', KeyV:'vibrate', KeyG:'calibrate', KeyC:'view'};
const instructions = [
  ['L2 / A','按住降雨'],['R2 / D','按住鼓风'],['× / 空格','添柴或点火'],['○ / S','泼水降温'],
  ['左摇杆 / ← →','改变风向'],['右摇杆','环视营地'],['触摸板 / 拖画面','引萤火虫、控风'],
  ['双指触摸 / F','模拟吹气'],['倾斜 / △','控风 / 姿态归零'],['□ / W','晴夜、阵雨、雪'],
  ['触摸板按下 / T','雷暴与触觉'],['L1 / V','普通震动'],['R1 / B','风铃与声音'],
  ['方向键 ↑ ↓','添柴 / 泼水'],['方向键 ← →','阵风'],['Options / H','打开或关闭手册'],
  ['L3 / R','重新开始'],['R3','重置视角'],['轻点 / 长按','添柴 / 风铃'],
  ['上滑 / 下滑','添柴 / 泼水'],['左右滑动','阵风'],['Create / C','隐藏或显示界面'],['静音键','麦克风开关']
];
for(const [key,action] of instructions){
  const row=document.createElement('div');
  const label=document.createElement('strong');
  label.textContent=key;
  row.append(label,action);$('map').append(row);
}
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
  $('listen').title=mic?'关闭手柄麦克风':'启用手柄麦克风';
  $('breath').hidden=!mic;
}
function help() {
  document.body.classList.remove('immersive');
  controls.clear();drag=null;setMic(false);
  if($('panel').open) $('panel').close();
  else if(!$('permission').open) $('panel').showModal();
}
function enableSound(value) {
  sound=value;
  $('audio').setAttribute('aria-pressed',String(value));
  if(sound && !pad.on && window.AudioContext) {
    audio ||= new AudioContext();
    audio.resume().catch(()=>{});
  }
}
function tone(base) {
  if(!sound || pad.on || !audio) return;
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
  started=true;
  game.act(action);
  switch(action) {
    case 'wood': pending|=1;tone(220);break;
    case 'water': pending|=2;tone(154);break;
    case 'storm': pending|=4;tone(88);break;
    case 'bell': enableSound(true);pending|=8;tone(440);notify('风铃叫醒了小狐狸');break;
    case 'vibrate': pending|=32;notify(pad.on?'普通震动':'连接 USB 手柄体验震动');break;
    case 'weather': notify(['晴夜','阵雨','初雪'][game.weather]);break;
    case 'calibrate': if(pad.on){pending|=128;notify('姿态已归零');}break;
    case 'reset': started=false;notify('重新守护营火');break;
  }
}
function press(action) {
  if(!action || controls.has(action))return;
  controls.add(action);act(action);
}
$('connection').onclick=$('guide').onclick=$('close').onclick=help;
$('listen').onclick=()=>{
  if(mic) return setMic(false);
  if(!pad.on) return notify('请用营地程序启动，并连接 USB 手柄。按住 F 可模拟吹气。');
  controls.clear();$('permission').showModal();
};
$('cancel').onclick=()=>$('permission').close();
$('allow').onclick=()=>{ $('permission').close();if(pad.on){setMic(true);started=true;} };
$('audio').onclick=()=>{enableSound(!sound);if(sound)act('bell');};
$('fullscreen').onclick=async()=>{
  try {if(document.fullscreenElement) await document.exitFullscreen();else await document.documentElement.requestFullscreen();}
  catch {notify('浏览器未允许全屏，可使用 F11');}
};
addEventListener('keydown',e=>{
  if(e.code==='Escape')document.body.classList.remove('immersive');
  const action=keymap[e.code];
  if(!action || (dialogOpen() && action!=='guide') || e.ctrlKey || e.altKey || e.metaKey)return;
  if(e.code==='Space' && e.target.matches('button:focus-visible'))return;
  e.preventDefault();if(!e.repeat)press(action);
});
addEventListener('keyup',e=>controls.delete(keymap[e.code]));
const buttons=[...document.querySelectorAll('[data-act]')];
for(const button of buttons){
  const action=button.dataset.act;
  button.onpointerdown=e=>{button.setPointerCapture(e.pointerId);press(action);};
  button.onlostpointercapture=()=>controls.delete(action);
  button.onclick=e=>{if(e.detail===0)act(action);};
}
function point(e){drag={x:clamp(e.clientX/innerWidth*3-1.5,-1,1),y:clamp(e.clientY/innerHeight*4-2,-1,1)};}
$('scene').onpointerdown=e=>{started=true;$('scene').setPointerCapture(e.pointerId);point(e);};
$('scene').onpointermove=e=>{if(drag!==null)point(e);};
$('scene').onlostpointercapture=()=>drag=null;
$('breath').onclick=()=>setMic(false);
function suspend(){controls.clear();drag=null;pending=0;setMic(false);$('permission').close();}
addEventListener('blur',suspend);
document.addEventListener('visibilitychange',()=>{if(document.hidden)suspend();});
function status(next) {
  if(!next.on || next.session!==pad.session) {setMic(false);lastTilt=0;$('permission').close();}
  if(next.on && !pad.on) notify('USB 手柄已连接 · 按 Options 查看操作');
  if(!next.on && pad.on) notify('手柄已断开 · 已切换键盘');
  if(next.fault && next.fault!==pad.fault) notify(['','无法使用手柄麦克风，请检查录音权限','手柄音频端点不可用','高清触觉不可用，已改用普通震动','陀螺仪暂不可用','反馈写入失败'][next.fault]);
  if(next.fault===1) setMic(false);
  pad=next;
  if(!pad.on || document.hidden)return;
  if(pad.p & 16384) {
    if($('permission').open)$('permission').close();
    else if(!dialogOpen())$('listen').click();
    return;
  }
  if(pad.p & 512) help();
  if(dialogOpen())return;
  const commands=['weather','wood','water','calibrate','vibrate','bell',null,null,'view',null,'reset',null,null,'storm'];
  commands.forEach((action,i)=>{if(pad.p & (1<<i))act(action);});
  if(pad.d!==8) act(['wood',null,'right',null,'water',null,'left'][pad.d]);
  if(pad.g)act([null,'wood','bell','left','right','wood','water'][pad.g]);
  if(pad.r>.06 || pad.l>.06 || pad.n>0 || axis(pad.rx) || axis(pad.ry))started=true;
  if(pad.p&2048)game.camera=game.lift=0;
}
async function sync(){
  const active=!document.hidden && !dialogOpen();
  const values=[+active,+$('feedback').checked,+mic,+sound,Math.round(game.heat),
    Math.round(game.wind*100),game.stage,active?pending:0,Math.round(game.rain*100),pad.session||0];
  pending=0;
  try {
    const response=await fetch('/frame',{method:'POST',headers:{'X-Camp':token,'X-Play':values.join(' ')},
      cache:'no-store',signal:AbortSignal.timeout(1200)});
    if(!response.ok)throw Error('offline');
    status(await response.json()); lastPad=performance.now();
  } catch {status({on:0});}
  setTimeout(sync,document.hidden?500:pad.on?18:250);
}
if(native)sync();
const text=(id,value)=>{if($(id).textContent!==value)$(id).textContent=value;};
function instruments(){
  $('connection').classList.toggle('online',!!pad.on);
  text('device',pad.on?'USB · '+pad.battery+'%':native?'等待 USB':'键盘试玩');
  text('mode',pad.on?'DualSense 已连接。按 Options 可返回营地。':'键盘和鼠标可直接试玩。启动 dualsense_camp.exe 并连接 USB 手柄可体验全部反馈。');
  text('motion',pad.on?'倾角 '+Math.round(pad.tilt)+'°  俯仰 '+Math.round(pad.pitch)+'°':'可用鼠标拖动画面');
  text('contact',pad.on?'触点 '+pad.n+'  L2 / R2  '+Math.round(100*pad.l)+' / '+Math.round(100*pad.r):'');
  text('jack',pad.on?(pad.jack?'有线耳机':'内置扬声器'):'');
  $('breath').querySelector('meter').value=pad.level||0;
}
function hud(input){
  const [lo,hi]=game.target;
  text('stage',game.won?'三盏天灯已升空':'天灯  0'+(game.stage+1)+'  /  03');
  text('goal',game.won?'星火满天':'营火热度  '+Math.round(game.heat)+'°');
  const remaining=(1-game.progress)*(game.stage+3);
  const hint=!game.heat?'添柴重新点火':game.balanced?'保持 '+remaining.toFixed(1)+' 秒':game.heat<lo?'鼓风升温':'降雨降温';
  text('task',game.won?'继续露营，或按 L3 / R 再来一次':lo+'–'+hi+'°   ·   '+hint);
  $('zone').style.left=lo+'%';$('zone').style.width=(hi-lo)+'%';
  $('heat').style.width=$('needle').style.left=game.heat+'%';
  [...$('lanterns').children].forEach((el,i)=>el.setAttribute('class',game.stage>i?'lit':game.stage===i?'next':''));
  buttons.forEach((button,i)=>{
    const hot=i===0?input.rain>.05:i===1?input.air>.05:controls.has(button.dataset.act);
    button.classList.toggle('active',hot);
    const key=button.querySelector('kbd');
    if(key) {
      key.className=pad.on?(['','','cross','circle'][i]):'';
      key.textContent=(pad.on?['L2','R2','×','○']:['A','D','空格','S'])[i];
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
  if(pad.on && now-lastPad>1500)status({on:0});
  const input=readInput(dt);
  if(!dialogOpen() && !document.hidden) {
    if(!started)game.time+=dt;
    else if(game.step(dt,input)) {
      pending|=16;tone(523);
      notify(game.won?'三盏天灯点亮了山谷':'天灯升空 · 试试下一个火候');
    }
    if(!started)game.wind=ease(game.wind,input.wind,6,dt);
    draw(game,input.lure);
  }
  if(now-lastHud>65){instruments();hud(input);lastHud=now;}
  requestAnimationFrame(frame);
}
instruments();hud(readInput(0));requestAnimationFrame(frame);
