'use strict';
const assert=require('node:assert/strict');
const DualSenseWeb=require('../samples/camp/dualsense.js');
const device={index:1,id:'test',connected:true,mapping:'standard',axes:[-.5,.3,.2,.7],
  buttons:Array.from({length:17},()=>({pressed:false,value:0}))};
const sdk=new DualSenseWeb({getGamepads:()=>[null,device]});
assert.equal(sdk.read().dpad,8);
for(const [direction,held] of [[0,[12]],[1,[12,15]],[2,[15]],[3,[13,15]],
  [4,[13]],[5,[13,14]],[6,[14]],[7,[12,14]],[8,[12,13]],[8,[14,15]],
  [8,[12,13,14,15]],[6,[12,13,14]],[0,[12,14,15]]]){
  for(let i=12;i<=15;i++)device.buttons[i].pressed=held.includes(i);
  assert.equal(sdk.read().dpad,direction,'D-pad buttons '+held);
}
for(const button of device.buttons)button.pressed=false;
for(const [i,bit] of [1,2,0,3,4,5,6,7,8,9,10,11].entries()){
  device.buttons[i].pressed=true;
  assert.equal(sdk.read().buttons,1<<bit,'Gamepad button '+i);
  device.buttons[i].pressed=false;
}
device.buttons[6].value=.25;
device.buttons[7].value=.83;
for(const i of [0,2,7,8,9,15])device.buttons[i].pressed=true;
const state=sdk.read();
assert.equal(state.buttons,1|2|128|256|512);
assert.equal(state.dpad,2);
assert.equal(state.rightX,.2);
assert.equal(state.leftTrigger,.25);
assert.equal(state.rightTrigger,.83);
device.connected=false;
assert.equal(sdk.read(),null);
device.connected=true;
assert.notEqual(sdk.read().session,state.session);
device.mapping='';
assert.equal(sdk.read(),null);
assert.equal(new DualSenseWeb({}).read(),null);
assert.equal(new DualSenseWeb({getGamepads(){throw Error('permission');}}).read(),null);
console.log('PASS browser mapping, triggers, reconnect, unavailable API and permission denial');
