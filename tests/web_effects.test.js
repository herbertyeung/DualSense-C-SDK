'use strict';
const assert=require('node:assert/strict');
const test=require('node:test');
const DualSenseWeb=require('../samples/camp/dualsense.js');
const bytes=require('node:fs').readFileSync(process.argv[2]);

// Exercise the SDK's real codec and writer. The clock drives deadlines without
// relying on USB speed or host timer precision.
async function setup(t){
  const codec=new WebAssembly.Instance(new WebAssembly.Module(bytes)).exports;
  codec._initialize();
  const hid=new EventTarget(),device=new EventTarget(),writes=[];
  const sdk=new DualSenseWeb({hid});
  device.open=async()=>{
    device.opened=true;
    setImmediate(()=>device.dispatchEvent(Object.assign(new Event('inputreport'),
      {reportId:1,data:new DataView(new ArrayBuffer(63))})));
  };
  device.close=async()=>{device.opened=false;};
  device.sendReport=async(id,data)=>{writes.push([id,...data]);};
  await sdk.openUSB(device,codec);
  let now=0;
  const timers=new Map();
  t.mock.method(performance,'now',()=>now);
  t.mock.method(globalThis,'setTimeout',(fn,delay)=>{timers.set(fn,now+delay);return fn;});
  t.mock.method(globalThis,'clearTimeout',fn=>timers.delete(fn));
  const elapse=ms=>{now+=ms;};
  const advance=async ms=>{
    elapse(ms);
    for(const [fn,deadline] of [...timers]){
      if(deadline<=now){timers.delete(fn);fn();}
    }
    await new Promise(resolve=>setImmediate(resolve));
  };
  const motors=()=>[writes.at(-1)[4],writes.at(-1)[3]];
  return {sdk,hid,device,writes,advance,elapse,motors,timers};
}

test('presets, strength, custom key copies and neutral completion',async t=>{
  const {sdk,writes,advance,motors,timers}=await setup(t);
  await sdk.setFeedback({light:[7,8,9],players:4,right:{mode:'breakpoint',start:.2,end:.7,force:.5}});
  const cases={pistol:[145,220,100],rifle:[120,185,70],core:[220,240,190],
    switch:[30,48,285],reload:[35,60,660],empty:[15,75,35],explosion:[230,190,600],
    heartbeat:[120,50,245],engine:[35,12,550],rain:[8,42,255]};
  for(const [preset,[l,r,duration]] of Object.entries(cases)){
    const completion=sdk.playEffect(preset);
    assert(sdk.effectPlaying);
    assert.deepEqual(motors(),[l,r]);
    await advance(duration);
    assert.equal(await completion,true);
    assert.deepEqual(motors(),[0,0]);
    assert(!sdk.effectPlaying);
  }
  const reload=sdk.playEffect('reload',128);
  await advance(300);
  assert.deepEqual(motors(),[33,45]);
  const keys=[[0,200,0],[100,100,80],[200,0,0]];
  const custom=sdk.playEffect(keys);
  keys[1][1]=0;
  assert.equal(await reload,false);
  await advance(50);
  assert.deepEqual(motors(),[150,40]);
  await advance(150);
  assert(await custom);
  assert.equal(timers.size,0);
  for(const r of writes){
    assert.equal(r[1]&3,3,'full reports explicitly update the motors, including zero');
    assert.equal(r[11],0x25);
    assert.deepEqual(r.slice(44),[4,7,8,9]);
  }
  await sdk.disconnect();
});

test('invalid input does not cancel playback; manual output, stop and unplug do',async t=>{
  const {sdk,advance,motors,timers,device,hid,writes}=await setup(t);
  const first=sdk.rumbleAsync(70,120,500);
  for(const bad of ['invalid',[],[[0,1,2],[0,0,0]],[[0,3,4],[5,1,2]],[[0,-1,4],[5,0,0]]]){
    await assert.rejects(sdk.playEffect(bad),RangeError);
  }
  await assert.rejects(sdk.rumbleAsync(1,2,0),RangeError);
  await assert.rejects(sdk.playEffect([[0,1,1],[10,1,0]],0),RangeError);
  await assert.rejects(sdk.playEffect([[0,1,1],[10,0,1]],1),RangeError);
  assert(sdk.effectPlaying);
  await sdk.setFeedback({rumble:[10,20]});
  assert.equal(await first,false);
  await advance(1000);
  assert.deepEqual(motors(),[10,20]);
  const second=sdk.playEffect('core');
  await sdk.stopEffect();
  assert.equal(await second,false);
  assert.deepEqual(motors(),[0,0]);
  const third=sdk.playEffect('rifle');
  hid.dispatchEvent(Object.assign(new Event('disconnect'),{device}));
  assert.equal(await third,false);
  await advance(500);
  assert.equal(timers.size,0);
  assert(!device.opened);
  assert.deepEqual(motors(),[0,0]);
  const count=writes.length;
  await advance(1000);
  assert.equal(writes.length,count);
});

test('a busy writer cannot replay an expired pulse',async t=>{
  const {sdk,device,writes,advance}=await setup(t);
  let release;
  const send=device.sendReport;
  device.sendReport=(id,data)=>{
    device.sendReport=send;
    writes.push([id,...data]);
    return new Promise(resolve=>{release=resolve;});
  };
  const initial=sdk.setFeedback({light:[1,2,3]});
  const pulse=sdk.playEffect('pistol');
  await advance(55);
  await advance(100);
  release();
  await initial;
  assert(await pulse);
  assert(writes.every(r=>!r[3] && !r[4]));
  await sdk.disconnect();
});

test('HID completion before a delayed timer resamples the pending effect',async t=>{
  const {sdk,device,writes,advance,elapse}=await setup(t);
  let release;
  const send=device.sendReport;
  device.sendReport=(id,data)=>{
    device.sendReport=send;
    writes.push([id,...data]);
    return new Promise(resolve=>{release=resolve;});
  };
  const initial=sdk.setFeedback({light:[4,5,6]});
  const pulse=sdk.playEffect('pistol');
  elapse(150);
  release();
  await initial;
  await advance(0);
  assert(await pulse);
  assert(writes.every(r=>!r[3] && !r[4]));
  assert.deepEqual(writes.at(-1).slice(45),[4,5,6]);
  await sdk.disconnect();
});

test('a failed manual update stops prior rumble without leaking rejected settings',async t=>{
  const {sdk,device,advance,writes}=await setup(t);
  await sdk.setFeedback({rumble:[30,75]});
  const send=device.sendReport;
  device.sendReport=async()=>{
    device.sendReport=send;
    throw Error('failed frame');
  };
  await assert.rejects(sdk.setFeedback({light:[255,0,0],right:{mode:'resistance',force:1}}),/failed frame/);
  assert.deepEqual(writes.at(-1).slice(3,5),[0,0]);
  const pulse=sdk.rumbleAsync(10,20,50);
  await advance(50);
  assert(await pulse);
  assert(writes.every(r=>r[11]===5 && r[45]===0));
  await sdk.disconnect();
});

test('failed writes end the effect and close the connection',async t=>{
  const {sdk,device,advance,timers}=await setup(t);
  device.sendReport=async()=>{throw Error('USB lost');};
  await assert.rejects(sdk.playEffect('empty'),/USB lost/);
  await advance(100);
  assert(!sdk.usb && !sdk.effectPlaying && !device.opened);
  assert.equal(timers.size,0);
});

test('failed manual replacement of a live pulse attempts a neutral reset',async t=>{
  const {sdk,device,motors,timers}=await setup(t);
  const pulse=sdk.rumbleAsync(80,120,500);
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(motors(),[80,120]);
  const send=device.sendReport;
  device.sendReport=async()=>{
    device.sendReport=send;
    throw Error('replacement failed');
  };
  await assert.rejects(sdk.setFeedback({light:[1,2,3]}),/replacement failed/);
  assert.equal(await pulse,false);
  assert(sdk.usb && device.opened);
  assert.deepEqual(motors(),[0,0]);
  assert.equal(timers.size,0);
  await sdk.disconnect();
});

test('a later queued failure cannot disconnect a recovered replacement',async t=>{
  const {sdk,device,writes}=await setup(t);
  const pulse=sdk.playEffect('reload');
  await new Promise(resolve=>setImmediate(resolve));
  const send=device.sendReport;
  device.sendReport=async(id,data)=>{
    if(data[44]===33)throw Error('later frame failed');
    await send(id,data);
  };
  const replacement=sdk.setFeedback({light:[22,0,0]});
  const later=sdk.setFeedback({light:[33,0,0]});
  await Promise.all([replacement,later].map(p=>assert.rejects(p,/later frame failed/)));
  assert.equal(await pulse,false);
  assert.equal(writes[1][45],22);
  assert.equal(writes.at(-1)[45],0);
  assert(sdk.usb);
  await sdk.disconnect();
});
