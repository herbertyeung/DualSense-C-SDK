import {respawnMs} from './game.js';

const tau=Math.PI*2;

// Match the WebGL camera so impacts stay on the plate when the player turns.
export function project(p,camera,focal,w,h){
  const x=p.x-camera.x;
  const z=p.z*Math.cos(camera.yaw)-x*Math.sin(camera.yaw);
  const depth=-z*Math.cos(camera.pitch)+p.y*Math.sin(camera.pitch);
  if(depth<=.02)return null;
  const scale=focal/depth;
  return {x:w/2+scale*(x*Math.cos(camera.yaw)+p.z*Math.sin(camera.yaw)),
    y:h/2-scale*(p.y*Math.cos(camera.pitch)+z*Math.sin(camera.pitch)),scale};
}

function glow(ctx,x,y,r,color){
  const fill=ctx.createRadialGradient(x,y,0,x,y,r);
  fill.addColorStop(0,'#ffffff');
  fill.addColorStop(.25,color+'b0');
  fill.addColorStop(1,color+'00');
  ctx.fillStyle=fill;
  ctx.fillRect(x-r,y-r,2*r,2*r);
}

function beam(ctx,start,end,power,age,bright){
  const progress=age/(155+power*275);
  if(progress>=1)return;
  const size=(1.6+power**1.65*31)*Math.max(.85,ctx.canvas.height/720);
  const dx=end.x-start.x,dy=end.y-start.y;
  const length=Math.hypot(dx,dy);
  const fade=1-progress**2;
  ctx.save();
  ctx.translate(start.x,start.y);
  ctx.rotate(Math.atan2(dy,dx));
  ctx.globalCompositeOperation=bright?'lighter':'source-over';
  for(const [width,color,alpha] of [[3.8,'#763cff',.16],[2,'#9454ff',.39],[1,'#bfaaff',.91],[.52,'#ffffff',1]]){
    if(!bright && width>1)continue;
    const r=size*width*(.45+.55*fade);
    ctx.globalAlpha=alpha*fade;
    const fill=ctx.createLinearGradient(0,-r,0,r);
    fill.addColorStop(0,color+'00');
    fill.addColorStop(.35,color);
    fill.addColorStop(.65,color);
    fill.addColorStop(1,color+'00');
    ctx.fillStyle=fill;
    ctx.beginPath();
    ctx.moveTo(0,-r);
    ctx.lineTo(length,-r*.36);
    ctx.lineTo(length,r*.36);
    ctx.lineTo(0,r);
    ctx.quadraticCurveTo(-r*.7,0,0,-r);
    ctx.fill();
  }
  if(bright){
    ctx.globalAlpha=fade;
    glow(ctx,0,0,7+size*2.2,'#9544ff');
    glow(ctx,length,0,13+size*2.6,'#844aff');
    if(power>.38){
      ctx.strokeStyle='#d9bcff';
      ctx.lineWidth=1.6;
      for(let i=0;i<3;i++){
        ctx.beginPath();
        for(let n=0;n<=36;n++){
          const f=n/36;
          const y=Math.sin(f*13+i*tau/3-age*.025)*size*1.42*Math.sin(Math.PI*f);
          ctx.lineTo(length*f,y);
        }
        ctx.stroke();
      }
    }
  }
  ctx.restore();
}

function impact(ctx,p,shot,age,bright){
  const core=shot.name==='core';
  const energy=core?shot.power:.18;
  const bullet=!shot.hit && !core;
  const radius=p.scale*(bullet?.25:.5+energy*1.45);
  const life=age/(bullet?165:shot.destroyed?620:340);
  if(life>=1 || !bright)return;
  ctx.save();
  ctx.translate(p.x,p.y);
  ctx.globalCompositeOperation='lighter';
  ctx.globalAlpha=(1-life)**1.6;
  const color=core?'#ad76ff':'#ffab46';
  glow(ctx,0,0,radius,color);
  if(!bullet){
    ctx.strokeStyle=color;
    ctx.lineWidth=2;
    ctx.beginPath();
    ctx.arc(0,0,radius*(.3+life*2),0,tau);
    ctx.stroke();
  }
  const count=shot.destroyed?38:12;
  for(let i=0;i<count;i++){
    const angle=i*2.4,d=radius*(.6+(i*37%19)/10)*life;
    const x=Math.cos(angle)*d,y=Math.sin(angle)*d;
    ctx.strokeStyle=i%3?color:'#fffbe0';
    ctx.beginPath();
    ctx.moveTo(x*.78,y*.78+life*life*32);
    ctx.lineTo(x,y+life*life*40);
    ctx.stroke();
  }
  ctx.restore();
}

export function drawEffects(ctx,game,camera,settings,now,zoom,muzzle){
  const {width:w,height:h}=ctx.canvas;
  ctx.clearRect(0,0,w,h);
  const at=p=>project(p,camera,h*zoom/2,w,h);
  const bright=settings.flash && !settings.reduced;
  const shot=game.effect;
  if(shot?.shot && now-shot.time<430){
    const end=at(shot);
    if(end){
      if(shot.name==='core')beam(ctx,muzzle,end,shot.power,now-shot.time,bright);
      if(!shot.hit)impact(ctx,end,shot,now-shot.time,bright);
    }
  }
  const ui=Math.max(.9,h/760);
  ctx.textAlign='center';
  for(const plate of game.targets){
    const p=at({x:plate.x,y:plate.y,z:plate.z+.24});
    if(!p)continue;
    const last=plate.impact,age=last?now-last.time:Infinity;
    const position=last && age<700?at(last):null;
    if(position)impact(ctx,position,last,age,bright);
    const width=Math.max(48*ui,p.scale*1.64);
    const x=Math.round(p.x-width/2),y=Math.round(p.y-p.scale-10*ui);
    ctx.fillStyle='#020911db';
    ctx.fillRect(x-2,y-2,width+4,5*ui+4);
    ctx.fillStyle=!plate.hp?'#899cb0':plate.hp<=34?'#ff6651':plate.hp<=68?'#ffb050':'#51e5d6';
    ctx.fillRect(x,y,width*(plate.hp?plate.hp/100:Math.min(1,age/respawnMs)),5*ui);
    if(position){
      ctx.save();
      ctx.globalAlpha=Math.min(1,(700-age)/230);
      ctx.font='bold '+Math.round((last.destroyed?22:17)*ui)+'px Consolas,monospace';
      ctx.lineWidth=4;
      ctx.strokeStyle='#0a0c1b';
      ctx.fillStyle=last.destroyed?'#ffbc65':'#ffffff';
      const label='−'+last.damage;
      const tx=p.x+width*.78,ty=p.y-(settings.reduced?20:age*.075);
      ctx.strokeText(label,tx,ty);
      ctx.fillText(label,tx,ty);
      ctx.restore();
    }
  }
}
