export const weapons=[
  {id:'pistol',name:'Precision Pistol',size:12,left:.2,kick:.45,color:'#53e6ff'},
  {id:'rifle',name:'Pulse Rifle',size:30,left:.3,kick:.3,color:'#ffac53'},
  {id:'core',name:'Energy Core',size:6,left:.25,kick:.6,color:'#c298ff'}
];
export const switchMs=460,reloadMs=900;
export const respawnMs=1800;
export const markLifetime=6500;
const chargeAt=elapsed=>Math.min(1,.01+elapsed/1400);

// Intersect the reticle ray with the nearest live plate or the room.
export function trace(targets,{x,yaw,pitch,surfaces}){
  const dx=Math.tan(yaw),dy=Math.tan(pitch)/Math.cos(yaw);
  const surface=surfaces.intersect(x,dx,dy);
  let distance=surface?.distance??40;
  let target=null;
  for(const p of targets){
    const d=-p.z-.24;
    if(p.hp && d<distance && Math.hypot(x+dx*d-p.x,dy*d-p.y)<=.84){
      target=p;
      distance=d;
    }
  }
  return {target,normal:target?null:surface?.normal,x:x+dx*distance,y:dy*distance,z:-distance};
}

export class Range {
  constructor(){
    this.index=0;
    this.rounds=weapons.map(w=>w.size);
    this.hits=this.shots=this.destroyed=0;
    this.marks=[];
    this.targets=[-5,-2.65,0,2.65,5].map((x,i)=>({
      x,y:0,z:[-10,-16,-12,-16,-10][i],hp:100,impact:null
    }));
    this.cancel();
  }
  get weapon(){return weapons[this.index];}
  get ammo(){return this.rounds[this.index];}
  cancel(){
    this.effect=this.reload=this.switching=null;
    this.charge=this.aim=this.next=0;
    this.recoil=0;
    this.firing=this.armed=false;
  }
  select(index,now){
    if(!weapons[index] || index===this.index && !this.switching)return;
    this.cancel();
    this.switching={index,time:now};
    return this.effect={name:'switch',time:now};
  }
  load(now){
    if(this.reload || this.switching || this.ammo===this.weapon.size)return;
    this.cancel();
    return this.reload=this.effect={name:'reload',time:now};
  }
  view(camera){
    return {x:camera.x,yaw:camera.yaw,pitch:camera.pitch+this.recoil,surfaces:camera.surfaces};
  }
  step(now,dt,{l,r},camera,kickEnabled=true){
    if(!kickEnabled)this.recoil=0;
    else if(this.recoil)this.recoil*=Math.exp(-(now-this.lastFrame)/180);
    this.lastFrame=now;
    while(this.marks.length && now-this.marks[0].time>=markLifetime)this.marks.shift();
    for(const target of this.targets){
      if(!target.hp && now-target.impact.time>=respawnMs){
        target.hp=100;
        target.impact=null;
      }
    }
    if(this.switching){
      const elapsed=now-this.switching.time;
      if(elapsed>=switchMs/2)this.index=this.switching.index;
      if(elapsed<switchMs)return;
      this.switching=null;
    }
    if(this.reload){
      if(now-this.reload.time<reloadMs)return;
      this.rounds[this.index]=this.weapon.size;
      this.reload=null;
    }
    this.aim+=(l-this.aim)*(1-Math.exp(-dt*15));
    const id=this.weapon.id;
    let power=1;
    if(r<=.3){
      this.armed=true;
      this.firing=false;
      if(!this.charge)return;
      power=chargeAt(now-this.chargeStart);
      this.charge=0;
    }else{
      if(this.armed && r>=.68 && now>=this.next){
        this.armed=false;
        if(!this.ammo)return this.effect={name:'empty',time:now};
        this.firing=true;
        if(id==='core')this.chargeStart=now;
      }
      if(!this.firing)return;
      if(id==='core'){
        this.charge=chargeAt(now-this.chargeStart);
        return;
      }
      if(now<this.next)return;
    }
    this.rounds[this.index]--;
    if(id!=='rifle' || !this.ammo)this.firing=false;
    this.next=now+(id==='rifle'?100:175);
    this.shots++;
    // Resolve this shot before adding its impulse. Subsequent shots use the
    // same recovering camera as the renderer, including player compensation.
    const {target,normal,x,y,z}=trace(this.targets,this.view(camera));
    if(kickEnabled){
      const lift=this.weapon.kick*(id==='core'?.13*power:.107)*(1-.35*this.aim);
      this.recoil=Math.min(.105,this.recoil+lift);
    }
    const shot={name:id,time:now,shot:true,hit:!!target,power,x,y,z};
    if(target){
      this.hits++;
      shot.damage=id==='core'?Math.round(12+98*power**1.6):id==='rifle'?17:34;
      target.hp=Math.max(0,target.hp-shot.damage);
      shot.destroyed=!target.hp;
      if(shot.destroyed)this.destroyed++;
      target.impact=shot;
    }else if(normal){
      const burn=id==='core';
      const radius=burn?.27+.93*power:Math.max(.105,-z*.012);
      this.marks.push({x,y,z,normal,radius,burn,time:now});
    }
    return this.effect=shot;
  }
}
