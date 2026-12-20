const envelopes={
  pistol:[[0,145,220],[25,100,150],[55,60,70],[100,0,0]],
  rifle:[[0,120,185],[20,80,110],[45,30,45],[70,0,0]],
  core:[[0,220,240],[45,190,120],[90,120,75],[190,0,0]],
  switch:[[0,30,48],[38,0,0],[229,0,0],[230,55,80],[285,0,0]],
  reload:[[0,35,60],[50,0,0],[299,0,0],[300,65,90],[350,0,0],[599,0,0],[600,95,110],[660,0,0]],
  empty:[[0,15,75],[35,0,0]]
};
export const unit=n=>Number.isFinite(n)?Math.max(0,Math.min(1,n)):0;
const mix=(a,b,t)=>a.map((v,i)=>v+(b[i]-v)*t);
function pulse(name,t){
  const keys=envelopes[name];
  if(keys && t>=0){
    for(let i=1;i<keys.length;i++){
      const a=keys[i-1],b=keys[i];
      if(t<b[0])return mix(a.slice(1),b.slice(1),(t-a[0])/(b[0]-a[0]));
    }
  }
  return [0,0];
}

function triggers(s,strength,charge){
  if(!strength || s.reload || s.switching)return {};
  const left={mode:'section',start:.12,end:.86,force:s.weapon.left*(.6+.4*s.aim)*strength};
  let right={mode:'resistance',start:.16,force:.1*strength};
  if(s.ammo){
    if(s.weapon.id==='pistol')right={mode:'breakpoint',start:.25,end:.68,force:.65*strength};
    if(s.weapon.id==='rifle')right=s.firing
      ? {mode:'vibration',start:.28,force:.4*strength,hz:10}
      : {mode:'section',start:.2,end:.62,force:.45*strength};
    if(s.weapon.id==='core')right.force=(.1+.75*charge)*strength;
  }
  return {left,right};
}

function light(s,age,now){
  if(s.switching)return [34,88,155];
  if(s.reload)return [135,92,255];
  if(s.charge)return s.charge<.5?mix([0,50,185],[0,217,255],s.charge*2)
    :mix([0,217,255],[229,185,255],s.charge*2-1);
  if(s.firing && s.weapon.id==='rifle')return [205,113,48];
  if(s.effect?.shot && age<85)return age>=35 && s.effect.hit?[0,229,160]:[255,139,50];
  const breath=.72+.22*Math.sin(Math.floor(now/100)*.22);
  const rgb=!s.ammo?[255,64,92]:s.ammo<=2?[255,170,50]:[0,112+105*s.aim,255];
  return rgb.map(n=>n*breath);
}

export function feedback(s,settings,now){
  const age=now-s.effect?.time;
  const level=unit(settings.level);
  let motors=pulse(s.effect?.name,age);
  // Soften long holds without firing before the user releases R2.
  const charge=now-s.chargeStart>=3000?0:s.charge;
  if(s.charge)motors=[105*charge,150*charge];
  else if(s.effect?.name==='core')motors=motors.map(n=>n*(.35+.65*s.effect.power));
  if(s.effect?.hit && age>=75 && age<110)motors=mix(motors,[35,60],.65);
  return {...triggers(s,level*unit(settings.trigger),charge),
    rumble:motors.map(n=>Math.round(n*level*unit(settings.rumble))),
    light:settings.lights?light(s,age,now).map(Math.round):[0,0,0]};
}

export class OutputManager {
  constructor(sdk,onError,hz=60){
    this.sdk=sdk;
    this.onError=onError;
    this.interval=1000/hz;
    this.next=0;
    this.stopped=true;
  }
  async send(frame){
    if(!this.sdk.usb)return;
    const session=this.sdk.session;
    try {await this.sdk.setFeedback(frame);}
    catch(error){
      if(this.sdk.usb && session===this.sdk.session){
        this.stopped=true;
        const closing=this.sdk.disconnect();
        this.onError(error);
        await closing;
      }
    }
  }
  stop(){
    this.stopped=true;
    return this.send({});
  }
  start(){
    this.stopped=false;
    this.next=0;
  }
  update(state,settings,now,onset=false){
    if(this.stopped || !this.sdk.usb || !onset && now<this.next)return;
    this.next=now+this.interval-1;
    void this.send(feedback(state,settings,now));
  }
}
