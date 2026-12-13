'use strict';
// Coordinates are in a 1600 x 900 stage. Extra scenery surrounds the camera for parallax.
function makeScene(canvas) {
  const front = canvas.getContext('2d', { alpha: false });
  let ctx = front, seed = 173, size = 1, width, height;
  const tau = Math.PI * 2, sin = Math.sin, cos = Math.cos;
  const random = () => ((seed = Math.imul(seed, 1664525) + 1013904223 >>> 0) / 4294967296);
  const range = (a, b) => a + (b - a) * random();
  const pick = list => list[Math.floor(random() * list.length)];
  function grad(y, end, ...colors) {
    const g = ctx.createLinearGradient(0,y,0,end);
    colors.forEach((c,i) => g.addColorStop(i / (colors.length - 1), c));
    return g;
  }
  function line(color, weight, ...xy) {
    ctx.beginPath(); ctx.moveTo(xy[0],xy[1]);
    for (let i=2; i<xy.length; i+=2) ctx.lineTo(xy[i],xy[i+1]);
    ctx.strokeStyle = color; ctx.lineWidth = weight; ctx.stroke();
  }
  function poly(color,...xy) {
    ctx.beginPath(); ctx.moveTo(xy[0],xy[1]);
    for(let i=2;i<xy.length;i+=2) ctx.lineTo(xy[i],xy[i+1]);
    ctx.closePath(); ctx.fillStyle = color; ctx.fill();
  }
  function oval(color,x,y,rx,ry=rx,angle=0) {
    ctx.fillStyle = color; ctx.beginPath(); ctx.ellipse(x,y,rx,ry,angle,0,tau); ctx.fill();
  }
  function halo(x,y,r,color,ratio=1) {
    ctx.save(); ctx.translate(x,y); ctx.scale(1,ratio);
    const g = ctx.createRadialGradient(0,0,0,0,0,r);
    g.addColorStop(0,color); g.addColorStop(1,color.slice(0,7)+'00');
    oval(g,0,0,r); ctx.restore();
  }
  function shape(color,path) {ctx.fillStyle=color; ctx.fill(new Path2D(path));}
  function at(x,y,s,draw,a=0) {
    ctx.save(); ctx.translate(x,y); ctx.rotate(a); ctx.scale(s,s); draw(); ctx.restore();
  }
  function layer(draw) {
    const layer = document.createElement('canvas');
    layer.width = 2200; layer.height = 1280;
    ctx = layer.getContext('2d'); ctx.translate(300,190); draw(); ctx=front;
    return layer;
  }
  function pine(x,y,h,dark,lit) {
    const w = h*range(.12,.21);
    poly(dark,x-w*.07,y,x,y-h,x+w*.07,y);
    for(let i=8;i>=0;i--) {
      const base = y-h*(.9-i*.096), span = w*(.12+i*.11), tip = base-h*(.12+i*.016);
      for(const d of [-1,1]) {
        let edge=x+span*range(.83,1.24)*d;
        poly(dark,x,tip,edge,base,edge-span*.31*d,base-span*.1,
             edge+span*.07*d,base+span*.16,x,base+span*.04);
        if(lit && d===1) poly(lit,x,tip,edge,base,x+span*.22,base-span*.23);
      }
    }
  }
  function sky() {
    ctx.fillStyle=grad(-90,452,'#071127','#12264c','#21588a','#469399','#f2b17b');
    ctx.fillRect(-300,-190,2200,1280);
    halo(920,287,460,'#5aabce55');
    for(let i=0;i<550;i++) {
      let x=range(-220,1840), y=range(-150,375), r=range(.35,1.6);
      oval(pick(['#ffffff9c','#ffefc7','#c9f0ff80']),x,y,r);
      if(i%23===0) {line('#fff4ca99',1,x-4,y,x+4,y);line('#fff4ca99',1,x,y-5,x,y+5);}
    }
    halo(1025,173,198,'#9be8fe59'); halo(1025,173,86,'#fef5d95e');
    oval('#fff8d8',1025,173,44);
    for(let i=0;i<12;i++) {
      const a=range(0,tau), d=range(14,34);
      oval('#eddabb52',1025+cos(a)*d,173+sin(a)*d,range(2,7));
    }
    for(let i=0;i<45;i++) {
      const x=range(-80,1650), y=range(189,373), w=range(55,280);
      poly('#bbd7e521',x,y,x+w*.33,y-range(4,17),x+w*.7,y-6,x+w,y,x+w*.5,y+3);
    }
    for(let i=0;i<4;i++) {
      const y=337+i*37;
      const points=[-300,510];
      for(let x=-300;x<2050;x+=52) points.push(x,y+range(-47,20)+27*sin(x/146+i));
      poly(['#51749b','#396890','#31567a','#203e61'][i],...points,2100,530);
    }
    mountain(609,193,334,446,'#314a70','#476990');
    mountain(830,288,246,447,'#315276','#5683a2');
    mountain(1265,210,310,455,'#263f65','#3b6486');
    mountain(376,240,290,460,'#1e395a','#37597e');
    halo(877,411,462,'#ffb98255',.17);
    for(let i=0;i<3;i++) {
      const color=['#224669','#163451','#102a43'][i];
      for(let x=-260;x<1880;x+=7) {
        const h=range(18,46)+Math.abs(x-850)*.21+sin(x/82+i)*17-i*14;
        if(h>3) pine(x,448+i*6,h,color);
      }
    }
    ctx.fillStyle=grad(440,625,'#5d9eb0','#1d6581','#103350');
    ctx.fillRect(-300,440,2200,330);
    for(let i=0;i<530;i++) {
      const x=range(210,1460), y=range(440,590);
      oval(pick(['#9becf332','#102d5244','#eeebdb45']),x,y,range(3,41),range(.3,1.4));
    }
    for (const d of [-1,1]) {
      const x=810+d*219;
      poly('#0d2739',x,471,x+d*590,372,x+d*660,540);
      for(let i=0;i<78;i++) {
        const n=range(0,640);
        pine(x+d*n,471+range(-5,5),range(.24,.6)*n+11,'#0e2a3b','#1d4754');
      }
      line('#79c2bf66',2,x,473,x+d*250,493);
    }
  }
  function mountain(x,y,w,base,shadow,lit) {
    const h=base-y;
    poly(shadow,x-w,base,x-.63*w,y+.54*h,x-.49*w,y+.5*h,x,y,x+.21*w,y+.29*h,x+.32*w,y+.26*h,x+w,base);
    poly(lit,x,y,x+.21*w,y+.29*h,x+.32*w,y+.26*h,x+w,base,x+.22*w,y+.62*h,x+.32*w,y+.78*h,x-.04*w,y+.38*h);
    poly('#a2c6d6',x,y,x+.21*w,y+.29*h,x+.32*w,y+.26*h,x+.49*w,y+.45*h,x+.3*w,y+.36*h,x+.26*w,y+.47*h,x+.1*w,y+.21*h,x+.12*w,y+.37*h,x-.02*w,y+.28*h,x-.15*w,y+.35*h,x-.11*w,y+.24*h,x-.31*w,y+.32*h);
    poly('#6f91b3',x,y,x-.11*w,y+.24*h,x-.31*w,y+.32*h);
  }
  function rock(x,y,w,h,base,top,side) {
    poly(base,x-w,y,x-w*.85,y-h*.64,x-w*.38,y-h,x+w*.48,y-h*.92,x+w,y-h*.5,x+w*.82,y+h*.31,x-w*.28,y+h*.4);
    poly(top,x-w*.85,y-h*.64,x-w*.38,y-h,x+w*.48,y-h*.92,x+w*.66,y-h*.62,x-w*.16,y-h*.3);
    poly(side,x+w*.48,y-h*.92,x+w,y-h*.5,x+w*.82,y+h*.31,x+w*.25,y,x+w*.66,y-h*.62);
  }
  function grass(x,y,h,color) {
    for(let j=-2;j<=2;j++){
      const dx=j*h*.25;
      poly(color,x+dx*.6-h*.12,y,x+dx*1.7,y-h*range(.4,1.2),x+dx*.6+h*.1,y);
    }
  }
  function forest() {
    for(let i=0;i<68;i++) {
      const x=pick([range(-245,432),range(1195,1840)]);
      pine(x,range(493,578),range(125,520),'#091c2a','#133543');
    }
    for(const [x,y,h] of [[210,604,700],[1313,542,512],[1530,600,840],[36,630,850],[343,530,436]]) {
      pine(x,y,h,'#071624','#112b36');
    }
    for(const [x,lean,w] of [[-51,-68,121],[154,72,73],[1446,70,80],[1610,-60,161]]) {
      poly('#081322',x-w,661,x+lean-w*.42,-180,x+lean+w*.5,-180,x+w*.53,505,x+w,653);
      for(let i=0;i<16;i++){
        const py=range(-30,475), px=x+lean*(610-py)/790;
        const ex=px+range(-260,260);
        poly('#081322',px,py,ex,py-84,px,py+25);
        for(let j=0;j<8;j++) oval('#0a1927',ex+range(-84,84),py-range(70,141),range(42,110),range(30,74));
      }
    }
    for(const d of [-1,1]) for(let i=0;i<125;i++) {
      const px=800+d*range(396,780), py=range(-110,337)-Math.max(0,550-Math.abs(px-800))*.59;
      const color=pick(['#0a1b29','#0b202e','#0c2430','#0d2a35']);
      for(let j=0;j<24;j++){
        const a=j*2.4, r=range(3,64);
        oval(color,px+r*cos(a),py+.58*r*sin(a),range(12,37),range(8,22),d*.32);
      }
    }
    for(const x of [242,1383,1570,26]){
      const d=x<800?1:-1;
      line('#091725',26,x,486,x-20*d,315,x-3*d,212,x-70*d,28);
      line('#081724',9,x-17*d,332,x+84*d,163,x+110*d,141);
      line('#18303a',3,x+9*d,455,x-9*d,321,x+10*d,287);
    }
    const ground=grad(495,925,'#112c32','#204038','#152932','#071521');
    shape(ground,'M-300 492 L200 456 425 512 570 519 662 551 927 548 1064 528 1206 493 1782 433 1920 522 V1100 H-300 Z');
    oval('#352934',803,660,378,109);
    oval('#473232',800,632,286,86);
    for(let i=0;i<3200;i++){
      const x=range(-80,1700),y=range(491,970),d=Math.hypot(x-807,(y-642)*2.8);
      if (y<548 && Math.abs(x-800)<355) continue;
      if (d<range(234,378)) {
        oval(pick(['#6f443a','#261c25','#9d60414d']),x,y,range(2,13),range(1,3)); continue;
      }
      grass(x,y,range(4,22),pick(['#142833','#28504b','#0b202b','#38604e','#1b4142']));
    }
    for(let i=0;i<110;i++){
      const x=pick([range(-150,316),range(1221,1744)]), y=range(520,826);
      rock(x,y,range(12,62),range(15,45),'#132536','#2b4852','#0d1a2c');
    }
    halo(800,637,514,'#ff742c88',.43);
    for(let i=0;i<120;i++) {
      const x=pick([range(36,305),range(1240,1582)]),y=range(480,785);
      grass(x,y,range(8,45),pick(['#144347','#366452','#4f7354']));
      if(i%3) oval(pick(['#ffb758','#aae4c9','#ef754a']),x,y-13,3,4);
    }
    stringLights();
    at(413,567,1.04,tent);
    at(1244,594,1.06,post);
    for(let row=0;row<3;row++)for(let i=0;i<3-row;i++)
      at(521+i*30+row*15,654-row*23,.75,()=>log(110),-.18);
  }
  function bulb(x,y,r) {
    halo(x,y,r*6,'#ff952363');
    oval('#ffaa38',x,y,r,r*1.3);
    oval('#fffac3',x,y-1,r*.63,r*.9);
  }
  function stringLights(){
    const points=[];
    for(let i=0;i<=46;i++){
      const t=i/46;
      points.push(95+t*546,199+t*90+92*sin(Math.PI*t));
    }
    line('#101324',3,...points);
    for(let i=1;i<46;i+=4) {
      const x=points[i*2],y=points[i*2+1];
      line('#151929',2,x,y,x,y+11); bulb(x,y+14,4.5);
    }
    line('#31252a',5,641,279,629,558);
  }
  function tent() {
    oval('#0c1727ad',-4,4,225,31);
    line('#b08b6f',1.6,-49,-201,-215,7);
    line('#b08b6f',1.6,65,-186,213,28);
    poly('#a9512b',-175,-29,-54,-199,58,-184,173,10,0,32);
    poly(grad(-165,26,'#f99433','#ed5e25','#7d3529'),-175,-29,-54,-199,58,-184,-45,22);
    poly('#ffae41',-54,-199,58,-184,-40,-169,-142,-53);
    poly('#bf4926',-175,-29,-45,22,-123,-31,-54,-199);
    poly('#ffe58f',-48,25,58,-184,178,12);
    poly('#ffae36',-27,20,58,-163,159,10);
    poly('#7b332a',6,18,59,-155,131,11);
    poly('#371d29',18,17,59,-155,103,12);
    poly('#fff1a1',59,-155,35,-9,-20,21);
    poly('#ffb333',59,-155,99,-27,149,11);
    poly('#622c23',-175,-29,-44,14,175,6,178,20,-44,34,-175,-13);
    line('#fda24d',4,-46,21,58,-183,177,13);
    line('#191c28',5,45,-207,64,-177);
    line('#24212c',5,70,-204,53,-174);
    poly('#69332a',-111,-75,-78,-130,-19,-113,-49,-57);
    poly('#ffe087',-104,-77,-76,-122,-28,-110,-53,-65);
    line('#ac492b',4,-54,-116,-80,-69);
    line('#ac492b',4,-91,-99,-41,-84);
    halo(47,-32,154,'#ffad344d'); bulb(57,-14,9);
    for(const x of [-215,213])line('#1d1d29',5,x,0,x-5,29);
  }
  function post(){
    line('#332731',12,8,31,0,-207);
    line('#ae6540',3,2,18,-5,-207);
    line('#352433',10,-66,-180,19,-188);
    line('#352433',7,0,-147,-42,-182);
    line('#171824',3,-55,-181,-55,-139);
    halo(-55,-106,106,'#ffae4b75');
    poly('#271e26',-84,-127,-55,-148,-26,-127,-33,-121,-77,-121);
    poly('#ffb738',-76,-122,-35,-122,-40,-78,-70,-78);
    poly('#ffe999',-67,-122,-46,-122,-48,-78,-61,-78);
    for(const x of [-75,-55,-35])line('#80452c',3,x,-125,x,-78);
    line('#231922',7,-78,-76,-33,-76);
    rock(6,28,57,44,'#342938','#8a5442','#282238');
  }
  function log(length){
    poly('#4c201e',-length,-15,-length,14,0,19,0,-19);
    poly('#ae4924',-length,-16,-length,-4,0,1,0,-19);
    line('#ef8239',2,-length,-12,-42,-9,-11,-12);
    line('#260f1d',3,-length,3,-54,6,-16,4);
    oval('#250f1a',0,0,15,19);
    oval('#af5d36',1,-1,12,15);
    oval('#582422',2,-1,8,11);
    oval('#da8143',3,-1,6,8);
    line('#4a1f21',2,9,-11,3,1);
  }
  function fox(time,awake) {
    oval('#0d1728a6',0,25,111,20);
    at(0,0,1,()=>{
      shape('#a73b22','M-32 32 Q-52 -55 5 -71 Q74 -91 82 -12 Q88 38 20 37 Z');
      shape('#f97826','M-40 14 Q-27 -64 4 -70 Q67 -85 78 -29 Q26 -55 23 17 Z');
      shape('#f99232','M66 -47 Q131 -37 105 9 Q65 66 -34 38 L-74 24 Q-10 -26 28 2 Q60 23 66 -47');
      shape('#ffe5ae','M-82 25 Q-40 -18 6 0 L-6 6 12 16 -5 19 18 43 Q-30 46 -82 25');
    });
    const lift=clamp(Math.min(3-awake,awake)*5);
    at(-46,-27+sin(time*2)*2-lift*18,1,()=>{
      poly('#fd9239',-37,-8,-42,-64,-1,-32,32,-70,34,-10);
      poly('#552333',-32,-27,-36,-51,-12,-31);
      poly('#552333',9,-33,27,-55,25,-21);
      poly('#ff9f3d',-54,7,-29,-31,9,-41,45,3,-13,32);
      poly('#fff1c1',-54,7,-30,3,-11,14,10,0,45,3,16,23,-13,32);
      if(lift>.42) {
        for(const x of [-30,6]) {
          oval('#321f28',x,-6,4,6*lift);
          oval('#fff8c3',x-1,-8,1.45);
        }
      }else{
        line('#4b2227',3,-36,-5,-30,-2,-24,-6);
        line('#4b2227',3,0,-7,6,-4,13,-8);
      }
      oval('#201526',-14,14,6,4);
    },-.13+.18*lift);
  }
  function foreground(){
    for(let i=0;i<490;i++) {
      const x=range(-230,1860),y=range(806,1050)-Math.abs(x-800)*.13;
      grass(x,y,range(15,90),pick(['#071822','#0b2130','#173239','#132a30']));
      if (i%9===0) {
        const h=range(30,86);
        line('#45604b',2,x,y,x+7,y-h);
        for(let j=0;j<5;j++) oval(j%2?'#ffb859':'#ee6e47',x+5+sin(j*3)*5,y-h+j*5,4,6,j);
      }
    }
  }
  function ring(back) {
    for(let j=0;j<16;j++){
      const a=(j+.2)*tau/16;
      if ((sin(a)<0)!==back) continue;
      const x=800+cos(a)*153,y=639+sin(a)*63;
      rock(x,y,29+Math.abs(sin(a))*9,27+7*sin(13*j),'#442e34','#d17947',j>4&&j<12?'#99513b':'#2c2330');
      line('#ffad54',1.7,x-17,y-24,x+10,y-23);
    }
  }
  function hearth() {
    oval('#1c1721',800,643,164,68);
    ring(true);
    for(let i=0;i<85;i++){
      const a=range(0,tau),r=range(0,112);
      oval(pick(['#ff5424','#ffae35','#982716']),800+r*cos(a),640+r*sin(a)*.38,range(3,14),range(2,6));
    }
    at(900,654,1.04,()=>log(194),.16);
    at(697,665,1.1,()=>log(174),Math.PI-.26);
    at(861,669,1.14,()=>log(120),.44);
    ring(false);
  }
  function lantern(x,y,s) {
    at(x,y,s,()=>{
      halo(0,0,95,'#ffae5066');
      poly('#f67a26',-15,21,-23,-15,-15,-24,14,-24,23,-15,15,21);
      poly('#ffc14a',-9,20,-14,-18,12,-18,9,20);
      line('#9c3927',3,-14,20,14,20); bulb(0,12,6);
    });
  }
  function flame(game) {
    const t=game.time, h=game.heat/100, size=.34+1.13*Math.sqrt(h);
    const wind=game.wind+game.blow*.84;
    const sway = (sin(t*6)+.66*sin(t*13))*6;
    halo(800,635,260,'#ff542ba6',.5);
    if(!h) return;
    at(800,629,size,()=>{
      halo(0,-68,212,'#ff612ab5');halo(0,-33,125,'#ffb42197');
      for(let i=0;i<12;i++) {
        const a=sin(t*5+i*52), x=sin(i*4.15)*60;
        const y=-(174-Math.abs(x)*1.48)*(1+.09*a+.07*cos(11*t+i*2));
        const w=35+7*sin(i*13+t*6),bend=wind*y*-.52+sway+18*a;
        const gradient=grad(4,y,'#fff878','#ffb122',i%2?'#ff5314':'#ff7d13');
        ctx.beginPath();ctx.moveTo(x-w,1);
        ctx.bezierCurveTo(x-w-7,y*.38,x+24*a-w*.57+bend*.45,y*.5,x+bend,y);
        ctx.bezierCurveTo(x+bend+10,y*.58,x+w+15*a,y*.3,x+w,1);
        ctx.quadraticCurveTo(x,24,x-w,1);
        ctx.fillStyle=gradient;ctx.fill();
      }
      for(let i=0;i<5;i++){
        const x=i*22-44, tip=-(58+cos(t*8+i*5)*17+30*(1-Math.abs(x)/44));
        const bend=sin(t*5+i)*9+wind*30;
        ctx.beginPath();ctx.moveTo(x-24,0);
        ctx.bezierCurveTo(x-30,tip*.54,x+12+bend,tip*.44,x+bend,tip);
        ctx.bezierCurveTo(x+bend+14,tip*.74,x+29,-30,x+24,0);
        ctx.quadraticCurveTo(x,13,x-24,0);
        ctx.fillStyle=grad(8,tip,'#fffadd','#ffef77','#ffd742');ctx.fill();
      }
      halo(0,-24,82,'#fff9b9d9');
    });
    for(const p of sparks) {
      const f=(t*p.speed+p.phase)%1;
      if (f*p.height < 94) continue;
      const x=800+size*(p.x+f*(wind*218+p.drift)+sin(t*4+p.phase*31+f*7)*f*20);
      const y=614-size*f*p.height;
      ctx.globalAlpha=(1-f)*.98;
      oval('#ffcf63',x,y,p.r,2.3*p.r,.3*sin(t+p.x)+wind*.5);
      if(p.r>2) halo(x,y,11,'#ff8b2dbc');
    }
    ctx.globalAlpha=1;
  }
  function burst(age,wet,wind) {
    if(age>=1)return;
    ctx.globalAlpha=1-age*age;
    for(const p of sparks.slice(0,42)){
      const x=800+p.x*(.42+age*3.8)+wind*age*96;
      const y=603-age*(p.height*(wet?1.4:1.8)-(wet?470:160)*age);
      if(y>662)continue;
      oval(wet?'#a4e7ff':'#ffdd79',x,y,p.r*1.3,p.r*2.8,p.drift*.006);
    }
    ctx.globalAlpha=1;
  }
  function atmosphere(game,lure) {
    const t=game.time;
    burst(1-game.splash,true,game.wind);
    burst(1-game.embers,false,game.wind);
    for(const p of fireflies) {
      const angle=t*2*p.speed+p.y;
      const x=lure && p.r>1.87 ? 800+lure.x*470+cos(angle)*p.r*27 : p.x+sin(t*p.speed+p.y)*31;
      const y=lure && p.r>1.87 ? 450+lure.y*233+sin(angle)*p.r*18 : p.y+cos(t*.84+p.x)*19;
      ctx.globalAlpha=(.55+.44*sin(t*1.8+p.y))*(1-game.rain*.7);
      halo(x,y,14,'#cbfb6c6b');oval('#fff9a0',x,y,p.r);
    }
    ctx.globalAlpha=1;
    for(let i=0;i<game.stage+(game.won?14:0);i++){
      const age=t-(releases[i]??(releases[i]=t));
      const d=Math.min(1,age*.32);
      const x=800+(sin(i*44.9+2)*510+sin(t*.45+i)*29)*d;
      lantern(x,510-(255+cos(i*17)*110)*d+sin(t*1.5+i)*8,.37+.26*cos(i*17)+.53*(1-d));
    }
    if(game.stage===0) releases.length=0;
    if(game.rain>0.02){
      ctx.fillStyle='rgba(20,48,85,'+game.rain*.28+')'; ctx.fillRect(-300,-190,2200,1280);
      for(let i=0;i<game.rain*rain.length;i++){
        const p=rain[i],x=p.x+game.wind*125,y=(p.y+t*p.speed)%1280-190;
        line('#9bd7fb80',p.r,x,y,x+game.wind*12-4,y+22);
      }
    }
    if(game.weather===2) for(const p of rain){
      const y=(p.y+t*p.speed*.06)%1280-190;
      oval('#f0ffffb0',p.x+sin(t+p.y)*21+game.wind*109,y,p.r*2);
    }
    if(game.flash>0) {
      ctx.globalAlpha=game.flash;
      line('#f0ffff',4,993,-120,875,111,923,92,811,273,850,250,796,382);
      line('#b8deff',2,889,92,800,122,778,182);
      ctx.globalAlpha=game.flash*.49;
      ctx.fillStyle='#c1e8ff';ctx.fillRect(-300,-190,2200,1280);ctx.globalAlpha=1;
    }
  }
  const background=layer(sky), camp=layer(forest), logs=layer(hearth), leaves=layer(foreground);
  const releases=[];
  const sparks=Array.from({length:100},()=>({speed:range(.35,.94),phase:random(),x:range(-56,56),
    drift:range(-120,120),height:range(140,374),r:range(.7,2.8)}));
  const fireflies=Array.from({length:95},()=>({speed:range(.32,.75),x:range(-50,1670),y:range(305,801),r:range(1,2.5)}));
  const rain=Array.from({length:470},()=>({speed:range(780,1240),x:range(-235,1835),y:range(0,1280),r:range(.6,1.4)}));
  function resize(){
    const scale=Math.min(devicePixelRatio||1,1.6,2200/innerWidth);
    width=canvas.width=innerWidth*scale; height=canvas.height=innerHeight*scale;
    size=Math.max(width/1980,height/1100,Math.min(width/1490,height/854));
  }
  addEventListener('resize',resize);resize();
  return (game,lure)=>{
    const t=game.time, x=game.camera*48, y=game.lift*27;
    ctx.setTransform(size,0,0,size,width/2-800*size,height/2-450*size);
    ctx.drawImage(background,-300+x*.25,-190+y*.25);
    for(let i=0;i<39;i++) {
      const py=444+i*2.6;
      const px=1025+sin(i*18.8+t)*i*.85+cos(t*2+i*12)*7;
      oval('#ffedac91',px,py,6+18*Math.abs(sin(i*11.9+t*.9)),.8);
    }
    ctx.translate(x,y);
    ctx.drawImage(camp,-300,-190);
    at(1073,663,1.12,()=>fox(t,game.awake));
    const light=game.heat*.009;
    ctx.globalCompositeOperation='lighter';
    ctx.globalAlpha=clamp(light*(.97+.065*sin(t*9)+.055*sin(t*16)));
    halo(800,632,630,'#ff7024ab',.46);
    ctx.globalAlpha=1; ctx.globalCompositeOperation='source-over';
    ctx.drawImage(logs,-300,-190);
    flame(game);atmosphere(game,lure);
    ctx.drawImage(leaves,-300+x*.4,-190+y*.5);
  };
}
