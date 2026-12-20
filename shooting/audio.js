// All times are relative to the same Web Audio onset. A fresh bus on resume
// prevents delayed mechanical clicks from surviving a pause or weapon swap.
export class Sound {
  async unlock(){
    if(!window.AudioContext)return;
    if(!this.ctx){
      const c=this.ctx=new AudioContext({latencyHint:'interactive'});
      this.noise=c.createBuffer(1,c.sampleRate,c.sampleRate);
      const data=this.noise.getChannelData(0);
      for(let i=0;i<data.length;i++)data[i]=Math.random()*2-1;
    }
    await this.ctx.resume();
  }
  stop(){
    this.bus?.disconnect();
    this.hum?.stop();
    this.coil?.stop();
    this.bus=null;
  }
  start(volume){
    if(!this.ctx)return;
    this.stop();
    const c=this.ctx;
    this.bus=c.createGain();
    this.bus.gain.value=volume;
    this.bus.connect(c.destination);
    this.hum=c.createOscillator();
    this.hum.frequency.value=53;
    const quiet=c.createGain();
    quiet.gain.value=.025;
    this.hum.connect(quiet).connect(this.bus);
    this.hum.start();
    this.coil=c.createOscillator();
    this.last=0;
    this.level=c.createGain();
    this.level.gain.value=0;
    this.coil.connect(this.level).connect(this.bus);
    this.coil.start();
  }
  charge(q){
    if(!this.bus || q===this.last)return;
    this.last=q;
    const t=this.ctx.currentTime;
    this.coil.frequency.setTargetAtTime(100+580*q,t,.025);
    this.level.gain.setTargetAtTime(q*.13,t,.015);
  }
  play(event){
    if(!this.bus || !event)return;
    const c=this.ctx,now=c.currentTime;
    const play=(delay,hz,end,duration,gain)=>{
      const t=now+delay;
      const env=c.createGain();
      const src=end?c.createOscillator():c.createBufferSource();
      if(end){
        src.frequency.setValueAtTime(hz,t);
        src.frequency.exponentialRampToValueAtTime(end,t+duration);
        src.connect(env);
      }else{
        src.buffer=this.noise;
        const filter=c.createBiquadFilter();
        filter.type='bandpass';
        filter.frequency.value=hz;
        src.connect(filter).connect(env);
      }
      env.gain.setValueAtTime(0,t);
      env.gain.linearRampToValueAtTime(gain,t+.003);
      env.gain.exponentialRampToValueAtTime(.0001,t+duration);
      env.connect(this.bus);
      src.start(t);src.stop(t+duration);
    };
    if(event.shot){
      const core=event.name==='core',rifle=event.name==='rifle';
      if(core){
        const q=event.power;
        play(0,1450-620*q,170,.12+.38*q,.25+.13*q);
        play(.012,180,32,.22+.6*q,.72*q);
        play(.034,750,0,.24+.48*q,.87*q);
      }else{
        play(0,rifle?215:158,36,rifle?.14:.26,.64);
        play(0,rifle?2700:1600,0,.16,.95);
        play(.018,460,0,.42,.66);
        play(.085,930,0,.55,.23);
      }
      if(event.destroyed){
        play(.035,2800,0,.38,.76);
        play(.05,145,43,.39,.42);
        for(const [i,hz] of [2050,1480,3100,890,1750].entries())
          play(.07+i*.046,hz,hz*.82,.16,.095);
      }else if(event.hit)play(.058,1280,2050,.13,.18);
    }else{
      const clicks=event.name==='reload'?[0,.3,.6]:event.name==='switch'?[0,.24]:[0];
      clicks.forEach((t,i)=>{
        play(t,3200-i*710,0,.1,.48);
        play(t,480-i*110,86,.07,.19);
      });
    }
  }
  dispose(){this.stop();return this.ctx?.close();}
}
