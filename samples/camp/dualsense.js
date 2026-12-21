'use strict';

class DualSenseWeb {
  static #presets={
    // Generated from config/rumble-presets.json
    pistol:[[0,145,220],[25,100,150],[55,60,70],[100,0,0]],
    rifle:[[0,120,185],[20,80,110],[45,30,45],[70,0,0]],
    core:[[0,220,240],[45,190,120],[90,120,75],[190,0,0]],
    switch:[[0,30,48],[38,0,0],[229,0,0],[230,55,80],[285,0,0]],
    reload:[[0,35,60],[50,0,0],[299,0,0],[300,65,90],[350,0,0],[599,0,0],[600,95,110],[660,0,0]],
    empty:[[0,15,75],[35,0,0]],
    explosion:[[0,230,190],[60,255,110],[160,145,50],[360,80,20],[600,0,0]],
    heartbeat:[[0,120,50],[85,0,0],[145,0,0],[165,85,30],[245,0,0]],
    engine:[[0,35,12],[100,68,25],[190,42,20],[280,92,38],[420,68,28],[550,0,0]],
    rain:[[0,8,42],[30,0,0],[95,0,0],[100,26,8],[128,0,0],[210,0,0],[220,12,54],[255,0,0]]
    // End generated presets
  };

  constructor(browser=globalThis.navigator) {
    this.browser=browser;
    this.session=0;
    this.source=null;
  }

  async connect(url='dualsense.wasm'){
    if(!this.browser.hid)throw Error('WebHID unavailable');
    if(this.opening || this.device)throw Error('Already connecting or connected');
    this.opening=true;
    try {
      const filters=[0x0ce6,0x0df2].map(productId=>({vendorId:0x054c,productId,usagePage:1,usage:5}));
      const [device]=await this.browser.hid.requestDevice({filters});
      if(!device)return false;
      const response=await fetch(url);
      if(!response.ok)throw Error('Missing WASM');
      const {instance}=await WebAssembly.instantiate(await response.arrayBuffer());
      instance.exports._initialize();
      await this.openUSB(device,instance.exports);
      return true;
    } finally {this.opening=false;}
  }

  async openUSB(device,codec){
    const connection={codec,device,latest:null,pressed:0,peak:0,written:false,frame:feedbackBytes({})};
    await device.open();
    this.device=connection;
    let timeout;
    const ready=new Promise((resolve,reject)=>{
      timeout=setTimeout(()=>reject(Error('Expected a DualSense USB report')),1800);
      connection.input=event=>{
        const state=decodeUSB(codec,event);
        if(!state)return;
        if(!connection.latest)resolve();
        connection.pressed|=state.buttons & ~(connection.latest?.buttons||0);
        connection.peak=Math.max(connection.peak,state.rightTrigger);
        connection.latest=state;
        connection.received=performance.now();
      };
      connection.lost=event=>{
        if(event.device!==device)return;
        reject(Error('Disconnected'));
        void this.disconnect();
      };
    });
    device.addEventListener('inputreport',connection.input);
    this.browser.hid.addEventListener('disconnect',connection.lost);
    try {
      await ready;
      if(this.device!==connection)throw Error('Disconnected');
      this.source='usb';
      this.session++;
    } catch(error) {
      await this.disconnect();
      throw error;
    } finally {clearTimeout(timeout);}
  }

  get usb(){return this.source==='usb';}

  readUSB(){
    const connection=this.device;
    if(performance.now()-connection.received>1000){
      void this.disconnect();
      return null;
    }
    const state={...connection.latest,session:this.session,source:'usb',
      pressed:connection.pressed,peak:connection.peak};
    connection.pressed=connection.peak=0;
    return state;
  }

  // A write replaces the entire feedback state. While HID is busy the newest
  // state wins, so slow links cannot accumulate delayed rumble commands.
  async setFeedback(settings={}){
    if(!this.usb)throw Error('USB connection required');
    const connection=this.device;
    if(connection.recovering)throw Error('USB feedback reset in progress');
    const frame=feedbackBytes(settings);
    connection.effect?.finish(false);
    connection.frame=frame;
    return this.#write(connection);
  }

  #write(connection){
    const report=encodeUSB(connection.codec,connection.frame);
    if(connection.last?.every((v,i)=>v===report[i]))return connection.writing;
    connection.pending=connection.last=report;
    if(!connection.writing)connection.writing=this.flush(connection);
    return connection.writing;
  }

  get effectPlaying(){return !!this.device?.effect;}

  async rumbleAsync(left,right,durationMs){
    if(!Number.isInteger(durationMs) || durationMs<1 || durationMs>0xffffffff)
      throw RangeError('A pulse requires a positive 32-bit duration in ms');
    const keys=[[0,left,right]];
    if(durationMs>1)keys.push([durationMs-1,left,right]);
    keys.push([durationMs,0,0]);
    return this.playEffect(keys);
  }

  // Resolve true on completion, false on replacement, stop or disconnect.
  async playEffect(effect,strength=255){
    if(!this.usb)throw Error('USB connection required');
    if(this.device.recovering)throw Error('USB feedback reset in progress');
    if(globalThis.document?.hidden)throw Error('Cannot play rumble in a hidden tab');
    byte(strength);
    const keys=typeof effect==='string'?DualSenseWeb.#presets[effect]:effect;
    if(!Array.isArray(keys) || keys.length<2 || keys.length>64)throw RangeError('Expected a preset or 2..64 keys');
    const frames=[];
    for(const key of keys){
      if(!Array.isArray(key) || key.length!==3)throw RangeError('Expected [timeMs,left,right]');
      const [time,left,right]=key;
      if(!Number.isInteger(time) || time>0xffffffff || (frames.length?time<=frames.at(-1)[0]:time!==0))
        throw RangeError('Key times must increase from zero in integer milliseconds');
      if(frames.length===keys.length-1 && (left!==0 || right!==0))
        throw RangeError('The final key must stop both motors');
      frames.push([time,Math.round(byte(left)*strength/255),Math.round(byte(right)*strength/255)]);
    }
    const [duration]=frames.at(-1);
    const connection=this.device;
    connection.effect?.finish(false);
    const start=performance.now();
    return new Promise((resolve,reject)=>{
      let timer,observed;
      const finish=(completed,error)=>{
        if(connection.effect!==current)return;
        connection.effect=null;
        clearTimeout(timer);
        globalThis.removeEventListener?.('pagehide',stop);
        globalThis.removeEventListener?.('blur',stop);
        globalThis.document?.removeEventListener('visibilitychange',visibility);
        if(error)reject(error);else resolve(completed);
      };
      const stop=()=>{
        if(connection.effect===current)void this.stopEffect().catch(error=>console.warn('Failed to stop USB rumble',error));
      };
      const visibility=()=>{if(document.hidden)stop();};
      const current=connection.effect={finish};
      globalThis.addEventListener?.('pagehide',stop);
      globalThis.addEventListener?.('blur',stop);
      globalThis.document?.addEventListener('visibilitychange',visibility);
      const failed=error=>{
        if(connection.effect!==current)return;
        finish(false,error);
        void this.disconnect();
      };
      current.sample=()=>{
        const elapsed=Math.floor(performance.now()-start);
        if(elapsed>=duration){
          connection.frame.set([0,0],4);
          return null;
        }
        const i=frames.findIndex(key=>key[0]>elapsed);
        const a=frames[i-1],b=frames[i];
        const f=(elapsed-a[0])/(b[0]-a[0]);
        const mix=n=>Math.round(a[n]+(b[n]-a[n])*f);
        connection.frame.set([mix(1),mix(2)],4);
        return a[1]===b[1] && a[2]===b[2]?b[0]:Math.min(b[0],elapsed+8);
      };
      const tick=()=>{
        if(connection.effect!==current)return;
        const next=current.sample();
        // Keep sampling during slow writes so an expired pulse is replaced by
        // silence in the single pending slot. Observe each flush only once.
        let writing;
        try {writing=this.#write(connection);}
        catch(error){failed(error);return;}
        if(next===null){
          Promise.resolve(writing).then(()=>finish(true),failed);
          return;
        }
        if(writing && writing!==observed){
          observed=writing;
          writing.catch(failed);
        }
        timer=setTimeout(tick,Math.min(0x7fffffff,Math.max(0,start+next-performance.now())));
      };
      tick();
    });
  }

  async stopEffect(){
    if(!this.usb)return;
    const connection=this.device;
    if(connection.recovering)return connection.writing;
    connection.effect?.finish(false);
    connection.frame.set([0,0],4);
    return this.#write(connection);
  }

  async flush(connection){
    try {
      while(connection.pending && this.device===connection){
        const [id,...data]=connection.pending;
        connection.pending=null;
        connection.written=true;
        await connection.device.sendReport(id,new Uint8Array(data));
        // A HID promise can settle before a delayed timer. Refresh the
        // queued motors against the clock before draining the pending slot.
        if(connection.pending && connection.effect){
          connection.effect.sample();
          connection.pending=connection.last=encodeUSB(connection.codec,connection.frame);
        }
      }
    } catch(error) {
      // All callers share the flush promise. Recover once at the writer,
      // even when a later frame failed after an earlier one was accepted.
      connection.pending=connection.last=null;
      connection.frame=feedbackBytes({});
      if(this.device===connection){
        connection.recovering=true;
        connection.effect?.finish(false,error);
        try {
          const reset=encodeUSB(connection.codec,connection.frame);
          await connection.device.sendReport(reset[0],reset.slice(1));
        } catch {
          if(this.device===connection){
            // The reset itself failed. Don't wait on this flush from disconnect.
            connection.written=false;
            connection.writing=null;
            await this.disconnect();
          }
        } finally {connection.recovering=false;}
      }
      throw error;
    } finally {connection.writing=null;}
  }

  async disconnect(){
    const connection=this.device;
    if(!connection)return;
    connection.effect?.finish(false);
    const {device,input,lost,codec}=connection;
    this.device=this.source=null;
    device.removeEventListener('inputreport',input);
    this.browser.hid.removeEventListener('disconnect',lost);
    try {
      await connection.writing?.catch(()=>{});
      if(device.opened && connection.written){
        const reset=encodeUSB(codec,feedbackBytes({}));
        await device.sendReport(reset[0],reset.slice(1));
      }
    } catch {} // Unplugged devices can no longer accept a reset.
    finally {if(device.opened)await device.close().catch(()=>{});}
  }

  read(){
    if(this.usb)return this.readUSB();
    let pads;
    try {pads=this.browser.getGamepads?.();}
    catch {pads=null;}
    const pad=Array.from(pads||[]).find(p=>p?.connected && p.mapping==='standard' &&
      p.buttons.length>=16 && p.axes.length>=4);
    if(!pad){this.source=null;return null;}
    const key=pad.index+' '+pad.id;
    if(key!==this.source){this.session++;this.source=key;}
    // Standard Gamepad button order mapped to ds5_button bits.
    const bits=[1,2,0,3,4,5,6,7,8,9,10,11];
    let buttons=0;
    for(let i=0;i<bits.length;i++)if(pad.buttons[i].pressed)buttons|=1<<bits[i];
    // Match the WebHID eight-way hat. Opposing buttons cancel on each axis.
    const x=Number(pad.buttons[15].pressed)-Number(pad.buttons[14].pressed);
    const y=Number(pad.buttons[13].pressed)-Number(pad.buttons[12].pressed);
    const dpad=[7,0,1,6,8,2,5,4,3][(y+1)*3+x+1];
    return {source:'gamepad',session:this.session,buttons,dpad,
      leftX:pad.axes[0],leftY:pad.axes[1],rightX:pad.axes[2],rightY:pad.axes[3],
      leftTrigger:pad.buttons[6].value,rightTrigger:pad.buttons[7].value};
  }
}

function decodeUSB(codec,{reportId,data}){
  if(reportId!==1 || data.byteLength!==63)return null;
  const bytes=new Uint8Array(codec.memory.buffer,codec.ds5_input(),64);
  bytes[0]=reportId;
  bytes.set(new Uint8Array(data.buffer,data.byteOffset,data.byteLength),1);
  const address=codec.ds5_decode(bytes.length);
  if(!address)return null;
  const v=new Float32Array(codec.memory.buffer,address,21);
  const touches=[];
  for(const i of [15,18])if(v[i])touches.push({x:v[i+1],y:v[i+2]});
  return {buttons:v[0],dpad:v[1],battery:v[2],leftX:v[3],leftY:v[4],rightX:v[5],rightY:v[6],
    leftTrigger:v[7],rightTrigger:v[8],gyroRaw:[v[9],v[10],v[11]],
    accelRaw:[v[12],v[13],v[14]],touches};
}

function byte(value,max=255){
  if(!Number.isInteger(value) || value<0 || value>max)throw RangeError('Invalid feedback byte');
  return value;
}
function triggerBytes({mode='off',start=0,end=1,force=0,hz=0}={}){
  const kind=['off','resistance','section','breakpoint','vibration'].indexOf(mode);
  if(kind<0 || ![start,end,force].every(n=>Number.isFinite(n) && n>=0 && n<=1) ||
      start>end || (kind===4 && !hz))throw RangeError('Invalid trigger effect');
  return [kind,Math.round(255*start),Math.round(255*end),Math.round(255*force),byte(hz)];
}

function feedbackBytes({light=[0,0,0],players=0,rumble=[0,0],left,right}){
  return new Uint8Array([byte(light[0]),byte(light[1]),byte(light[2]),byte(players,31),
    byte(rumble[0]),byte(rumble[1]),...triggerBytes(left),...triggerBytes(right)]);
}

function encodeUSB(codec,frame){
  new Uint8Array(codec.memory.buffer,codec.ds5_output(),16).set(frame);
  const size=codec.ds5_encode();
  const report=new Uint8Array(codec.memory.buffer,codec.ds5_report(),size).slice();
  // The published 0.5 codec omitted both motor-valid bits on zero power.
  // Web feedback always owns both motors, including the disconnect reset.
  if(!frame[4] && !frame[5])report[1]|=0x03;
  return report;
}

if(typeof module!=='undefined')module.exports=DualSenseWeb;
