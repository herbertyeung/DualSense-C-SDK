'use strict';
const assert=require('node:assert/strict');
const DualSenseWeb=require('../samples/camp/dualsense.js');
const wasm=require('node:fs').readFileSync(process.argv[2]);
const url='data:application/wasm;base64,'+wasm.toString('base64');

class FakeUSB extends EventTarget {
  constructor(){super();this.writes=[];}
  async open(){
    this.opened=true;
    setTimeout(()=>this.input(0),5);
  }
  async close(){this.opened=false;this.dispatchEvent(new Event('closed'));}
  async sendReport(id,data){
    assert.equal(id,2);assert.equal(data.length,47);
    if(this.fail)throw Error('write failed');
    this.writes.push([id,...data]);
    await new Promise(resolve=>setTimeout(resolve,3));
  }
  input(mask,r=0){
    const bytes=new Uint8Array(69);
    bytes.set([128,128,128,128,0,r,0,mask|8],3);
    bytes[35]=bytes[39]=128;
    const data=new DataView(bytes.buffer,3,63);
    this.dispatchEvent(Object.assign(new Event('inputreport'),{reportId:1,data}));
  }
}
async function test(){
  const hid=new EventTarget();
  const sdk=new DualSenseWeb({hid});
  const device=new FakeUSB();
  hid.requestDevice=async()=>[];
  assert.equal(await sdk.connect(url),false);
  assert.equal(sdk.usb,false);
  hid.requestDevice=async({filters})=>{
    assert.deepEqual(filters,[
      {vendorId:0x054c,productId:0x0ce6,usagePage:1,usage:5},
      {vendorId:0x054c,productId:0x0df2,usagePage:1,usage:5}
    ]);
    return [device];
  };
  await assert.rejects(sdk.connect('data:,broken'));
  assert(!device.opened);
  assert(await sdk.connect(url));
  assert.equal(sdk.read().dpad,8);
  device.input(32,250);
  device.input(0);
  const state=sdk.read();
  assert.equal(state.pressed,2);
  assert(state.peak>.95);
  assert.equal(sdk.read().pressed,0);
  assert.equal(state.touches.length,0);
  await assert.rejects(sdk.setFeedback({light:[-1,0,0]}));
  await assert.rejects(sdk.setFeedback({left:{mode:'section',start:.9,end:.1}}));
  await Promise.all([1,2,3].map(n=>sdk.setFeedback({light:[n,30,120],right:{mode:'breakpoint',start:.24,end:.54,force:.67}})));
  assert.deepEqual(device.writes.map(r=>r[45]),[1,3]);
  assert.equal(device.writes[1][11],0x25);
  await sdk.disconnect();
  assert(!device.opened && !sdk.usb);
  assert.equal(device.writes.at(-1)[11],5);
  assert.equal(device.writes.at(-1)[1]&3,3);
  assert.equal(device.writes.at(-1)[45],0);
  await sdk.connect(url);
  device.fail=true;
  await assert.rejects(sdk.setFeedback({players:4}),/write failed/);
  assert(!device.opened && !sdk.usb);
  device.fail=false;
  await sdk.connect(url);
  const closed=new Promise(resolve=>device.addEventListener('closed',resolve,{once:true}));
  hid.dispatchEvent(Object.assign(new Event('disconnect'),{device}));
  await closed;
  assert(!device.opened);
  assert.equal(sdk.read(),null);
  assert(!sdk.usb);
  console.log('PASS WebHID selection, WASM transport, short presses, validation, writes, reset and unplug');
}
const timeout=setTimeout(()=>{throw Error('Timed out waiting for WebHID test completion');},8000);
test().catch(e=>{console.error(e);process.exitCode=1;}).finally(()=>clearTimeout(timeout));
