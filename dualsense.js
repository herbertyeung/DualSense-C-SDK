'use strict';

class DualSenseWeb {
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
    const connection={codec,device,latest:null,pressed:0,peak:0,written:false};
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
    const report=encodeUSB(connection.codec,settings);
    if(connection.last?.every((v,i)=>v===report[i]))return connection.writing;
    connection.pending=connection.last=report;
    if(!connection.writing)connection.writing=this.flush(connection);
    return connection.writing;
  }

  async flush(connection){
    try {
      while(connection.pending && this.device===connection){
        const [id,...data]=connection.pending;
        connection.pending=null;
        connection.written=true;
        await connection.device.sendReport(id,new Uint8Array(data));
      }
    } catch(error) {
      connection.last=null;
      throw error;
    } finally {connection.writing=null;}
  }

  async disconnect(){
    const connection=this.device;
    if(!connection)return;
    const {device,input,lost,codec}=connection;
    this.device=this.source=null;
    device.removeEventListener('inputreport',input);
    this.browser.hid.removeEventListener('disconnect',lost);
    try {
      await connection.writing?.catch(()=>{});
      if(device.opened && connection.written){
        const reset=encodeUSB(codec,{});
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
    const direction=[12,15,13,14].findIndex(i=>pad.buttons[i].pressed);
    return {source:'gamepad',session:this.session,buttons,dpad:direction<0?8:direction*2,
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

function encodeUSB(codec,{light=[0,0,0],players=0,rumble=[0,0],left,right}){
  const output=new Uint8Array(codec.memory.buffer,codec.ds5_output(),16);
  output.set([byte(light[0]),byte(light[1]),byte(light[2]),byte(players,31),
    byte(rumble[0]),byte(rumble[1]),...triggerBytes(left),...triggerBytes(right)]);
  const size=codec.ds5_encode();
  return new Uint8Array(codec.memory.buffer,codec.ds5_report(),size).slice();
}

if(typeof module!=='undefined')module.exports=DualSenseWeb;
