import {unit} from './feedback.js';

function axis(n){
  return Math.sign(n||0)*unit((Math.abs(n)-.12)/.88);
}

export class InputManager {
  constructor(sdk){
    this.sdk=sdk;
    this.keys=new Set();
    this.reset();
  }
  reset(){
    this.keys.clear();
    this.tap=false;
    this.blocked=true;
  }
  get capabilities(){
    const usb=this.sdk.usb;
    return {input:!!this.session,adaptiveTriggers:usb,compatibleRumble:usb,lightbar:usb,
      gyroRaw:usb,advancedHaptics:false};
  }
  read(){
    const pad=this.sdk.read();
    const changed=pad?.session!==this.session;
    const lost=changed && !!this.session;
    this.session=pad?.session;
    const buttons=pad?.buttons||0;
    const pressed=changed?0:(buttons|pad?.pressed)&~this.buttons;
    this.buttons=buttons;
    const direction=changed || this.dpad===pad?.dpad?8:pad?.dpad;
    this.dpad=pad?.dpad;
    if(changed)this.reset();
    const down=key=>Number(this.keys.has(key));
    const r=unit(Math.max(pad?.rightTrigger||0,pad?.peak||0,down('Space'),down('fire'),+this.tap));
    this.tap=false;
    if(r<=.3)this.blocked=false;
    return {lost,pad,pressed,direction,r:this.blocked?0:r,
      l:unit(Math.max(pad?.leftTrigger||0,down('aim'),down('ShiftLeft'))),
      x:axis(pad?.rightX)+down('ArrowRight')-down('ArrowLeft'),
      y:axis(pad?.rightY)+down('ArrowDown')-down('ArrowUp'),
      move:axis(pad?.leftX)+down('KeyD')-down('KeyA')};
  }
}
