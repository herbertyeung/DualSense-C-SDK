'use strict';

// Standard Gamepad button order mapped to ds5_button bits.
class DualSenseWeb {
  constructor(browser=globalThis.navigator) {
    this.browser=browser;
    this.session=0;
    this.source=null;
  }

  read(){
    let pads;
    try {pads=this.browser.getGamepads?.();}
    catch {pads=null;}
    const pad=Array.from(pads||[]).find(p=>p?.connected && p.mapping==='standard' &&
      p.buttons.length>=16 && p.axes.length>=4);
    if(!pad){this.source=null;return null;}
    const key=pad.index+' '+pad.id;
    if(key!==this.source){this.session++;this.source=key;}
    const bits=[1,2,0,3,4,5,6,7,8,9,10,11];
    let buttons=0;
    for(let i=0;i<bits.length;i++)if(pad.buttons[i].pressed)buttons|=1<<bits[i];
    const direction=[12,15,13,14].findIndex(i=>pad.buttons[i].pressed);
    return {source:'gamepad',session:this.session,buttons,dpad:direction<0?8:direction*2,
      leftX:pad.axes[0],leftY:pad.axes[1],rightX:pad.axes[2],rightY:pad.axes[3],
      leftTrigger:pad.buttons[6].value,rightTrigger:pad.buttons[7].value};
  }
}

if(typeof module!=='undefined')module.exports=DualSenseWeb;
