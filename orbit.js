'use strict';

function makeOrbitScene(canvas) {
  const ctx=canvas.getContext('2d',{alpha:false});
  const sky=document.createElement('canvas');
  const ink=sky.getContext('2d');
  const tau=2*Math.PI, {cos,sin}=Math;
  const palette=['','#50f9ff','#cf89ff','#ff8054'];
  let w,h;
  function gradient(c,y0,y1,colors) {
    const g=c.createLinearGradient(0,y0,0,y1);
    colors.forEach((v,i)=>g.addColorStop(i/(colors.length-1),v));
    return g;
  }
  function glow(c,x,y,r,color) {
    const g=c.createRadialGradient(x,y,0,x,y,r);
    g.addColorStop(0,color);g.addColorStop(1,color.slice(0,7)+'00');
    c.fillStyle=g;c.fillRect(x-r,y-r,2*r,2*r);
  }
  function ring(c,x,y,r,color,weight=0,a=0,b=tau) {
    c.beginPath();c.arc(x,y,r,a,b);
    if(weight){c.lineWidth=weight;c.strokeStyle=color;c.stroke();}
    else {c.fillStyle=color;c.fill();}
  }
  function line(c,x,y,u,v,color,weight) {
    c.beginPath();c.moveTo(x,y);c.lineTo(u,v);c.strokeStyle=color;c.lineWidth=weight;c.stroke();
  }
  function planet(x,y,r) {
    ink.save();ink.translate(x,y);ink.rotate(-.28);
    glow(ink,0,0,r*1.7,'#ff78cbb5');
    for(const front of [false,true]){
      for(let i=0;i<24;i++){
        ink.strokeStyle=i%6===0?'#ffe1cdc0':'#f590d363';ink.lineWidth=i%6===0?2:1.3;
        ink.beginPath();ink.ellipse(0,0,r*(1.22+i*.032),r*(.24+i*.006),0,
          front?0:Math.PI,front?Math.PI:tau);ink.stroke();
      }
      if(front)break;
      const fill=ink.createRadialGradient(-r*.54,-r*.89,r*.05,0,0,r*1.28);
      ['#fff7c1','#ff906d','#cf4e92','#662783','#2e205b'].forEach((v,i)=>fill.addColorStop(i/4,v));
      ring(ink,0,0,r,fill);
      ink.save();ink.clip();
      for(let i=0;i<90;i++){
        const dy=r*(sin(34*i)*.94);
        ink.beginPath();ink.moveTo(-r,dy);ink.quadraticCurveTo(0,dy+r*.32,r,dy);
        ink.lineWidth=1+i%7;ink.strokeStyle=i%3?'#ffffff0a':'#46197017';ink.stroke();
      }
      ink.restore();
      ring(ink,0,0,r,'#ffd5bf',2.3,3,5.5);
    }
    ink.restore();
  }
  function terrain() {
    for(let k=0;k<3;k++) {
      ink.fillStyle=['#71419f','#3c327b','#171b49'][k];
      for(let i=0;i<w;i+=11+k*8){
        const height=34+Math.abs(sin(i*82+k*35))*80+Math.pow(2*i/w-1,2)*160;
        const y=620+k*42-height;
        ink.fillRect(i,y,12+k*8,height+60);
        if(sin(i*20)>.6)line(ink,i+4,y-26,i+4,y,'#572e72',2);
        ink.save();ink.fillStyle='#ffafaa95';
        for(let j=4;j<height-5;j+=9)if(sin(j*i+7)>0)ink.fillRect(i+3,y+j,5,2);
        ink.restore();
      }
    }
    ink.fillStyle=gradient(ink,657,900,['#291d55','#111335','#050924']);ink.fillRect(0,657,w,243);
    for(let i=-24;i<=24;i++)line(ink,w/2+i*35,657,w/2+i*204,900,'#7661e983',1.5);
    for(let i=0;i<12;i++)line(ink,0,657+2*i*i,w,657+2*i*i,'#515ec275',1.4);
    line(ink,0,657,w,657,'#ff88ec',3);
    for(const x of [0,w]){
      const s=x===0?1:-1;
      line(ink,x,830,x+s*w*.26,658,'#131837',28);
      line(ink,x,825,x+s*w*.26,658,'#3268da',7);
      line(ink,x,823,x+s*w*.26,658,'#6ffeff',2);
    }
  }
  function background(){
    sky.width=canvas.width;sky.height=canvas.height;
    ink.setTransform(sky.height/900,0,0,sky.height/900,0,0);
    ink.fillStyle=gradient(ink,0,695,['#030922','#12154c','#402579','#cf549a','#ffac70']);
    ink.fillRect(0,0,w,h);
    glow(ink,w*.17,270,350,'#1169cc99');glow(ink,w*.7,395,430,'#fd47925c');
    for(let i=1;i<690;i++) {
      const x=(1+sin(i*12.35))*w/2,y=(.5+cos(i*3.47)*.5)*544;
      ring(ink,x,y,i%9===0?1.6:.82,'#ecdfff9e');
      if(i%23===0){line(ink,x-4,y,x+4,y,'#abdefc',1);line(ink,x,y-5,x,y+5,'#fff',1);}
    }
    planet(w*.68,212,Math.min(117,w*.12));
    terrain();
  }
  function target(t,time,locked){
    if(t.ready>time)return;
    const radius=Math.min(t.r*h,w*.083);
    const color=locked?'#fff696':t.i%2?'#ff739a':'#4ef4ff';
    ctx.save();ctx.translate(t.x*w,t.y*h);
    const scale=radius/48*(t.ready?Math.min(1,(time-t.ready)*5):1);
    if(scale<=0){ctx.restore();return;}
    ctx.scale(scale,scale);
    glow(ctx,0,0,102,color+'99');
    ring(ctx,0,0,51,'#070c30');ring(ctx,0,0,48,'#8693dd',3);
    ring(ctx,0,0,41,'#242656',6);
    for(let i=0;i<4;i++){
      const a=time*.6+t.i+Math.PI*.5*i;
      ring(ctx,0,0,47,color,5,a,a+1.23);
      ring(ctx,0,0,56,'#ffffffad',2,a,a+.28);
    }
    ring(ctx,0,0,34,color,3);ring(ctx,0,0,26,color+'52');
    ring(ctx,0,0,21,color,2);ring(ctx,0,0,12,color);ring(ctx,-2,-2,6,'#fff');
    ctx.restore();
  }
  function effect(e,time){
    const age=time-e.time, x=e.x*w,y=e.y*h, color=palette[e.mode];
    ctx.save();ctx.globalAlpha=Math.max(0,1-age/.13);
    for(const stroke of [[color+'40',25],[color,6],['white',2]]){
      line(ctx,w*.5,755,x,y,...stroke);
    }
    ctx.globalAlpha=1-age/.55;
    const r=9+age*145;
    ring(ctx,x,y,r,color,2);
    if(e.points){
      for(let i=0;i<24;i++){
        const a=i*2.4,d=(.6+sin(i)*.4)*r*2;
        line(ctx,x+d*cos(a),y+d*sin(a),x+(d+12)*cos(a),y+(d+12)*sin(a),i%3?color:'#fff',3);
      }
      ctx.textAlign='center';ctx.font='bold italic 30px Segoe UI';
      ctx.fillStyle='white';ctx.fillText('+'+e.points,x,y-45-age*115);
    }
    ctx.restore();
  }
  function emitter(game,color,pressure){
    const last=game.effects.at(-1);
    const kick=last?Math.max(0,1-(game.time-last.time)*7):0;
    ctx.save();ctx.translate(w/2,750+kick*22);
    ctx.rotate((game.x-.5)*.15);
    const unit=Math.min(1,w/1200);
    ctx.scale(unit,unit);
    glow(ctx,0,5,70+kick*95,color+(kick?'ed':'77'));
    for(const side of [-1,1]){
      ctx.save();ctx.scale(side,1);
      ctx.fillStyle=gradient(ctx,-22,117,['#9c9fec','#444683','#10132f','#262450']);
      ctx.fill(new Path2D('M0 6 L32 6 46 34 48 64 75 73 101 174 0 174Z'));
      ctx.fillStyle='#090d25';
      ctx.fill(new Path2D('M14 17 L28 17 40 42 45 80 58 94 69 154 31 164Z'));
      line(ctx,34,66,63,82,color,3);
      line(ctx,63,82,78,140,color,3);
      for(let i=0;i<3;i++){
        line(ctx,24+i*2,42+i*10,36+i*2,42+i*10,i<game.mode?color:'#343964',5);
      }
      ctx.restore();
    }
    line(ctx,0,8,0,112,'#060920',26);
    line(ctx,0,8,0,105,color,6+pressure*5);
    ring(ctx,0,132,39,'#101632');
    ring(ctx,0,132,32,'#6870af',5);
    ring(ctx,0,132,31,color,5,Math.PI,Math.PI*(1+pressure));
    ring(ctx,0,132,14,color);
    if(kick)glow(ctx,0,0,kick*80,'#ffffff');
    ctx.restore();
  }
  return (game,focus,pressure)=>{
    h=900;w=canvas.width*h/canvas.height;
    if(sky.width!==canvas.width || sky.height!==canvas.height)background();
    ctx.setTransform(1,0,0,1,0,0);ctx.drawImage(sky,0,0);
    ctx.setTransform(canvas.height/h,0,0,canvas.height/h,0,0);
    const lock=game.hitTest(w/h);
    for(const t of game.targets)target(t,game.time,lock===t);
    emitter(game,palette[game.mode],pressure);
    for(const e of game.effects)effect(e,game.time);
    const x=game.x*w,y=game.y*h,r=focus?19:30,color=palette[game.mode];
    ctx.save();ctx.translate(x,y);
    ctx.shadowColor='#070821';ctx.shadowBlur=4;
    for(let i=0;i<4;i++){
      ring(ctx,0,0,r,lock?'#ffef7c':'#edfdff',2.6,.18,1.39);
      line(ctx,r-9,0,r+9,0,'#fff',3);ctx.rotate(Math.PI*.5);
    }
    ring(ctx,0,0,3,'white');
    ring(ctx,0,0,r+7,color,4,-Math.PI/2,pressure*tau-Math.PI/2);
    ctx.restore();
  };
}

let arcade=false, orbit=new Orbit(), drawOrbit, tap=false;
const arcadeKeys={KeyM:'switch',KeyH:'guide',KeyR:'reset',KeyC:'view',KeyG:'calibrate',
  Digit1:'1',Digit2:'2',Digit3:'3',Space:'fire',ShiftLeft:'focus',ShiftRight:'focus',
  ArrowLeft:'left',ArrowRight:'right',ArrowUp:'up',ArrowDown:'down'};
const profileButtons=[...document.querySelectorAll('[data-profile]')];

function stopArcade() {
  orbit.cancel();
  tap=false;
  pending=0;
  controls.clear();
}
function switchDemo() {
  const held=pressure()>.22;
  suspend();
  arcade=!arcade;
  if(arcade)drawOrbit??=makeOrbitScene($('scene'));
  orbit.cancel(held);
  document.body.classList.toggle('arcade',arcade);
  $('campHud').hidden=arcade;$('arcadeHud').hidden=!arcade;$('listen').hidden=arcade || !native;
  document.body.classList.remove('immersive');
  localize();instruments();hud(readInput(0));
}
function selectProfile(mode){
  if(mode===orbit.mode)return;
  orbit.select(mode,pressure()>.22);
  pending=0;tap=false;
  arcadeHud();
}
function arcadeAction(action){
  if(action==='reset'){
    orbit=new Orbit(orbit.mode);stopArcade();
  }
  if(action==='fire')tap=true;
  if(['1','2','3'].includes(action))selectProfile(Number(action));
  if(action==='calibrate' && native && pad.on){pending|=128;notify(tr('姿态已归零','Tilt centered'));}
}
function arcadePad(){
  if(pad.pull && !orbit.wait && !orbit.held)tap=true;
  if(pad.p&16 || pad.d===6)selectProfile((orbit.mode+1)%3+1);
  if(pad.p&32 || pad.d===2)selectProfile(orbit.mode%3+1);
  if(pad.p&1024)arcadeAction('reset');
  if(pad.p&8)arcadeAction('calibrate');
}
function pressure(){
  return controls.has('fire')||controls.has('mouse')?1:pad.on?pad.r:0;
}
function aimAt(x,y){
  orbit.x=clamp(x);orbit.y=clamp(y);
}
function updateArcade(dt){
  const held=k=>Number(controls.has(k));
  const p=pad.on?pad:{l:0,lx:0,ly:0,rx:0,ry:0,tilt:0,pitch:0};
  const focus=p.l>.25 || held('focus');
  const speed=dt*(focus?.38:1.08);
  const tilt=focus && $('tilt').checked;
  const dx=axis(p.lx)+axis(p.rx)+held('right')-held('left')+(tilt?axis(p.tilt/28):0);
  const dy=axis(p.ly)+axis(p.ry)+held('down')-held('up')-(tilt?axis(p.pitch/28):0);
  if(p.n)aimAt(p.x,p.y);
  else aimAt(orbit.x+dx*speed*innerHeight/innerWidth,orbit.y+dy*speed);
  const pull=tap?1:pressure();tap=false;
  if(orbit.step(dt,pull,innerWidth/innerHeight)){
    pending|=64;
    if(sound && !(native && pad.on) && audio){
      const osc=audio.createOscillator(),gain=audio.createGain(),now=audio.currentTime;
      osc.frequency.setValueAtTime(990-120*orbit.mode,now);
      osc.frequency.exponentialRampToValueAtTime(110,now+.09);
      gain.gain.setValueAtTime(.065,now);gain.gain.exponentialRampToValueAtTime(.001,now+.095);
      osc.connect(gain).connect(audio.destination);osc.start(now);osc.stop(now+.1);
    }
  }
  drawOrbit(orbit,focus,pull);
}
function arcadeHud(){
  const name=tr(['','单发','三连发','机枪'],['','Single','Burst','Full auto'])[orbit.mode];
  text('scoreLabel',tr('得分','SCORE')+'  /  '+name);
  text('score',String(orbit.score).padStart(6,'0'));
  text('stats',tr('命中 ','Hits ')+orbit.hits+' / '+orbit.shots+'    ·    '+tr('连击 ','Combo ')+'×'+orbit.chain);
  const hint=pad.on?tr('R2 发射   ·   L2 微调   ·   L1 / R1 切换','R2 Fire   ·   L2 Focus   ·   L1 / R1 Switch'):
    tr('点击或空格发射   ·   数字键切换','Click or Space to fire   ·   1 / 2 / 3 to switch');
  text('fireHint',orbit.wait && pressure()>.22?tr('松开后再次按下','Release to rearm'):hint);
  for(const el of profileButtons)el.setAttribute('aria-current',String(+el.dataset.profile===orbit.mode));
}
for(const el of profileButtons)el.onclick=()=>selectProfile(+el.dataset.profile);
document.getElementById('again').onclick=()=>arcadeAction('reset');
