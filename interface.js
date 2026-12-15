'use strict';
let english=false;
try {
  // The native launcher chooses a new loopback port each run.
  english=location.hostname==='127.0.0.1'
    ? document.cookie.split('; ').includes('ds5CampLang=en')
    : localStorage.getItem('ds5CampLang')==='en';
} catch {}
const tr=(zh,en)=>english?en:zh;
const guideRows=[
  ['Create / M','切换演示','Switch demo'],
  ['Options / H','打开或关闭手册','Toggle controls'],
  ['L3 / R','重新开始','Restart'],
  ['C','隐藏或显示界面','Toggle interface']
];
const campRows=[
  ['L2 / A','按住降雨','Hold for rain'],['R2 / D','按住鼓风','Fan the fire'],
  ['× / 空格|× / Space','添柴或点火','Add wood or relight'],['○ / S','泼水降温','Splash water'],
  ['左摇杆 / ← →|Left stick / ← →','改变风向','Steer wind'],['右摇杆|Right stick','环视营地','Look around'],
  ['触摸板 / 拖画面|Touch / drag','引萤火虫、控风','Lure fireflies, steer wind'],
  ['双指 / F|Two fingers / F','模拟吹气','Simulate a gust'],['倾斜 / △|Tilt / △','控风 / 姿态归零','Steer / recenter','native'],
  ['□ / W','晴夜、阵雨、雪','Clear, rain, snow'],['触摸板按下 / T|Pad click / T','雷暴与触觉','Thunderstorm'],
  ['L1 / V','普通震动','Classic rumble'],['R1 / B','风铃与声音','Chime and audio'],
  ['↑ ↓','添柴 / 泼水','Wood / water'],['← →','阵风','Gust'],
  ['R3','重置视角','Center camera'],['轻点 / 长按|Tap / hold','添柴 / 风铃','Wood / chime','native'],
  ['上滑 / 下滑|Swipe ↑ ↓','添柴 / 泼水','Wood / water','native'],['左右滑动|Swipe ← →','阵风','Gust','native'],
  ['静音键|Mute','麦克风开关','Microphone','native']
];
const arcadeRows=[
  ['R2 / 空格|R2 / Space','发射光束','Fire beam'],['L2 / Shift','精细瞄准','Fine aim'],
  ['摇杆 / 方向键|Sticks / arrows','移动准星','Aim'],['触摸板 / 鼠标|Touchpad / mouse','直接瞄准','Point to aim'],
  ['L1 / R1','切换模式','Change mode'],['1 / 2 / 3','单发 / 三连发 / 机枪','Single / burst / auto'],
  ['△ / G','姿态归零','Recenter tilt','native'],['鼠标左键|Left click','发射光束','Fire beam']
];

function localize() {
  document.documentElement.lang=english?'en':'zh-CN';
  for(const el of document.querySelectorAll('[data-en]')){
    el.dataset.zh??=el.textContent;
    el.textContent=tr(el.dataset.zh,el.dataset.en);
  }
  const title=arcade?tr('星环射击','Orbit Arcade'):tr('萤火营地','Firefly Camp');
  document.title=title+' · DualSense';
  document.querySelector('h1').textContent=title;
  document.querySelector('.brand small').textContent=english?'DUALSENSE  /  USB':arcade?'ORBIT ARCADE':'FIREFLY CAMP';
  document.querySelector('.brand use').setAttribute('href',arcade?'#orbit':'#flame');
  $('language').textContent=tr('EN','中文');
  $('switch').textContent=arcade?tr('← 营地','← Camp'):tr('星环射击 →','Arcade →');
  $('switch').title=tr('切换演示','Switch demo')+' (Create / M)';
  $('book').textContent=arcade?tr('射击手册','Arcade controls'):tr('营地手册','Camp controls');
  $('tiltText').textContent=arcade?tr('按住 L2 倾斜微调','Tilt with L2'):tr('倾斜控风','Tilt for wind');
  $('rules').textContent=arcade
    ? tr('击中移动光环，2 秒内再次命中即可连击，最高 9 倍。单发每次按下发射一次，三连发每次发射三次，机枪按住连续发射。','Hit another ring within two seconds to build a combo up to 9×. Single fires once per press. Burst sends three pulses. Hold for full auto.')
    : tr('保持金色区间的火候，依次放飞三盏天灯。熄火后按 × 重新点火。热度达到 90° 时，R2 会振动。灯条反映火候和雨势，玩家灯表示已放飞的天灯数量。','Stay inside the gold band to release three lanterns. Press × to relight the fire. R2 vibrates at 90°. The lightbar tracks heat and rain, and player LEDs count lanterns.');
  $('map').replaceChildren();
  for(const [keys,zh,en,requires] of [...(arcade?arcadeRows:campRows),...guideRows]){
    if(requires==='native' && !native)continue;
    const row=document.createElement('div'), key=document.createElement('strong');
    const [cnKey,enKey=cnKey]=keys.split('|');
    key.textContent=tr(cnKey,enKey);
    row.append(key,tr(zh,en));$('map').append(row);
  }
  localizeLabels();
  setMic(mic);
  $('notice').classList.remove('show');
}

function localizeLabels(){
  const labels={audio:['切换声音','Toggle sound'],guide:['操作指南 (H)','Controls (H)'],
    github:['在新标签页打开 GitHub 项目','Open the project on GitHub in a new tab'],
    fullscreen:['切换全屏','Toggle fullscreen'],connection:['查看控制方式','Show controls'],
    language:['切换到英文','Switch to Chinese'],close:['关闭','Close'],again:['重新开始','Restart'],
    breath:['点击关闭手柄麦克风','Click to stop controller mic']};
  for(const [id,words] of Object.entries(labels)){
    $(id).title=tr(...words);
    $(id).setAttribute('aria-label',$(id).title);
  }
  const reset=document.querySelector('[data-act="reset"]');
  reset.title=$('again').title;reset.setAttribute('aria-label',reset.title);
  $('scene').setAttribute('aria-label',arcade?tr('瞄准发光圆环','Aim at the glowing rings'):tr('湖畔夜营，滑动可以吹动火焰','Drag to steer the campfire'));
}

function changeLanguage(){
  english=!english;
  const code=tr('zh','en');
  try{
    if(location.hostname==='127.0.0.1')document.cookie='ds5CampLang='+code+'; SameSite=Strict; Path=/; Max-Age=31536000';
    else localStorage.setItem('ds5CampLang',code);
  }catch{}
  localize();
  instruments();hud(readInput(0));
}
