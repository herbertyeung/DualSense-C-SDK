'use strict';
const clamp = (value, min = 0, max = 1) => Math.max(min, Math.min(max, value));
const ease = (value, target, speed, dt) => value + (target - value) * (1 - Math.exp(-speed * dt));

class Camp {
  constructor() {
    this.targets = [[58, 80], [39, 57], [70, 86]];
    this.heat = 46;
    this.stage = this.progress = this.rain = this.wind = this.gust = this.blow = 0;
    this.time = this.camera = this.lift = this.storm = this.flash = 0;
    this.splash = this.embers = this.awake = 0;
    this.weather = 0;
  }

  get target() { return this.targets[this.stage] || [0, 100]; }
  get won() { return this.stage === this.targets.length; }
  get balanced() { return this.heat >= this.target[0] && this.heat <= this.target[1]; }

  act(action) {
    switch (action) {
      case 'wood': this.heat = clamp(this.heat + 13, 18, 100); this.embers = 1; break;
      case 'water': this.heat = Math.max(0, this.heat - 14); this.splash = 1; break;
      case 'bell': this.awake = 3; break;
      case 'storm': this.storm = 2; this.flash = 1; break;
      case 'weather': this.weather = (this.weather + 1) % 3; break;
      case 'left': this.gust = -1; break;
      case 'right': this.gust = 1; break;
      case 'reset': Object.assign(this, new Camp()); break;
    }
  }

  step(dt, input) {
    dt = clamp(dt, 0, 0.08);
    this.time += dt;
    this.storm = Math.max(0, this.storm - dt);
    this.flash = Math.max(0, this.flash - dt * 2.4);
    this.splash = Math.max(0, this.splash - dt * 1.55);
    this.embers = Math.max(0, this.embers - dt * 1.2);
    this.awake = Math.max(0, this.awake - dt);
    this.gust = ease(this.gust, 0, 1.4, dt);
    this.wind = ease(this.wind, clamp(input.wind + this.gust, -1, 1), 7, dt);
    this.camera = clamp(this.camera + input.camera * dt * 2, -1, 1);
    this.lift = clamp(this.lift + input.lift * dt * 2, -1, 1);
    this.blow = ease(this.blow, clamp(input.blow), 10, dt);
    const weather = this.weather === 1 ? 0.43 : 0;
    this.rain = ease(this.rain, Math.max(input.rain, weather, this.storm > 0 ? 0.9 : 0), 6, dt);
    const air = clamp(input.air);
    // A sustained gust cools the coals faster than a gentle breath feeds them.
    const breath = 36 * this.blow - 96 * Math.pow(this.blow, 4);
    if (this.heat > 0) {
      const cooling = 1.1 + this.heat * 0.024 + this.rain * 23 + (this.weather === 2 ? 2 : 0);
      this.heat = clamp(this.heat + dt * (air * 28 + breath - cooling), 0, 100);
    }
    if (this.won) return false;
    const direction = this.balanced ? 1 : -1.8;
    this.progress = clamp(this.progress + dt * direction / (3 + this.stage));
    if (this.progress < 1) return false;
    this.progress = 0;
    this.stage++;
    return true;
  }
}

class Orbit {
  constructor(mode=1) {
    this.mode=mode;
    this.x=this.y=.5;
    this.time=this.score=this.hits=this.shots=this.chain=this.until=0;
    this.effects=[];
    this.targets=Array.from({length:5},(_,i)=>({i,ready:0}));
    this.cancel(false);
    this.moveTargets();
  }

  cancel(wait=true) {
    this.wait=wait;
    this.held=false;
    this.remaining=this.delay=0;
  }

  select(mode,pressed) {
    this.mode=mode;
    this.cancel(pressed);
  }

  moveTargets() {
    for(const target of this.targets) {
      const i=target.i, phase=this.time*(.8+i*.14)+i*2;
      target.x=.5+(i-2)*.176+.046*Math.sin(phase);
      target.y=.485+(i%2?-.11:.07)+.078*Math.cos(phase*1.31);
      target.r=i%2?.041:.055;
    }
  }

  hitTest(aspect) {
    return this.targets.find(t=>this.time>=t.ready &&
      Math.hypot((t.x-this.x)*aspect,t.y-this.y)<=Math.min(t.r,aspect*.083));
  }

  shoot(aspect) {
    const target=this.hitTest(aspect);
    this.shots++;
    let points=0;
    if(target) {
      target.ready=this.time+1.15;
      this.hits++;
      this.chain=Math.min(this.chain+1,9);
      this.until=this.time+2;
      points=100*this.chain;
      this.score+=points;
    }
    this.effects.push({x:this.x,y:this.y,points,time:this.time,mode:this.mode});
  }

  step(dt,pressure,aspect) {
    dt=clamp(dt,0,.08);
    this.time+=dt;
    if(this.time>this.until)this.chain=0;
    this.moveTargets();
    while(this.effects.length && this.time-this.effects[0].time>.55)this.effects.shift();
    this.delay-=dt;
    if(pressure<.22)this.held=this.wait=false;
    if(this.wait)return false;
    const edge=!this.held && pressure>=.54;
    if(edge)this.held=true;
    if(edge && !this.remaining && this.delay<=0){
      this.remaining=this.mode===2?3:1;
      this.delay=0;
    }
    if(this.delay>0 || (!this.remaining && !(this.mode===3 && this.held)))return false;
    this.shoot(aspect);
    if(this.remaining)this.remaining--;
    const interval=[0,.115,.125,.1][this.mode];
    this.delay=this.mode===3?Math.max(0,this.delay+interval):this.delay+interval;
    return true;
  }
}

if (typeof module !== 'undefined') {
  module.exports = Camp;
  module.exports.Orbit = Orbit;
}
