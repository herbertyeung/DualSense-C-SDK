'use strict';

let pulseUntil=0, triggerUntil=0, lastProfile=-1, pulse=[0,0], feedbackActive=false;
let hintDismissed=false;

function setupBrowser(){
  $('listen').hidden=true;
  $('tilt').closest('label').hidden=true;
  $('usb').hidden=!navigator.hid || location.protocol==='file:';
  $('usbLater').onclick=()=>{hintDismissed=true;$('usbHint').hidden=true;};
  $('usbEnable').onclick=()=>$('usb').click();
  $('usb').onclick=async()=>{
    $('usb').disabled=$('usbEnable').disabled=true;
    try {
      if(browserPad.usb){
        hintDismissed=true;
        await browserPad.disconnect();
        notify(tr('USB 反馈已关闭','USB feedback off'));
      } else if(await browserPad.connect()){
        notify(tr('DualSense USB 已连接 · 可使用灯光、震动和扳机反馈','DualSense USB connected · Lights, rumble and trigger feedback available'));
      }
    } catch(error) {
      if(error.name!=='NotFoundError')
        notify(error.message==='Missing WASM'
          ? tr('缺少 dualsense.wasm，请使用 Web 构建目录。','Missing dualsense.wasm. Serve the Web build directory.')
          : tr('无法连接。请检查 USB 数据线并在授权窗口选择 DualSense。','Check your USB cable and select DualSense in the device picker.'));
    } finally {
      $('usb').disabled=$('usbEnable').disabled=false;
      browserLabels();
    }
  };
  addEventListener('pagehide',()=>void browserPad.disconnect());
}

function browserLabels(){
  const connected=browserPad.usb;
  if(connected)hintDismissed=false;
  text('usbTitle',pad.source==='gamepad'
    ? tr('已检测到手柄 · 仅基础输入','Controller detected · Input only')
    : tr('尚未连接 PS5 手柄','PS5 controller not connected'));
  $('usbEnable').hidden=$('usb').hidden;
  text('usbHelp',$('usb').hidden
    ? tr('此浏览器不支持 WebHID。请用桌面版 Chrome 或 Edge 开启手柄反馈。','WebHID unavailable. Use desktop Chrome or Edge for controller feedback.')
    : tr('用数据线接好 DualSense，点击「连接 USB」并授权，开启扳机阻力、震动和灯光。','Plug in your DualSense and select Connect USB to enable adaptive triggers, rumble and lights.'));
  $('usbHint').hidden=connected || hintDismissed;
  $('usb').classList.toggle('available',!connected);
  text('usb',connected?tr('断开 USB','Disconnect USB'):tr('连接 USB','Connect USB'));
  $('usb').title=connected?tr('断开 WebHID，保留基础输入','Disconnect WebHID and keep basic input'):
    tr('授权 DualSense 触摸、灯光、震动和扳机反馈','Enable DualSense touch, lights, rumble and adaptive triggers');
  $('feedback').closest('label').hidden=!connected;
  if(connected){
    text('mode',tr('WebHID 已连接。支持触点、灯光、震动和自适应扳机。','WebHID connected. Touch points, lights, rumble and adaptive triggers are available.'));
    text('motion',pad.gyro?tr('陀螺仪原始值 ','Raw gyro ')+pad.gyro.join(' / '):'');
  }else{
    text('mode',$('usb').hidden
      ? tr('按键、摇杆和扳机支持基础输入。USB 高级反馈需在支持 WebHID 的浏览器中通过 HTTPS 或 localhost 打开 Web 构建。','Buttons, sticks and triggers use standard input. For USB feedback open the Web build over HTTPS or localhost in a WebHID browser.')
      : tr('按手柄按键启用基础输入，点击「连接 USB」授权触摸、灯光、震动和扳机反馈。','Press a button for basic input. Choose Connect USB to enable touch, lights, rumble and trigger feedback.'));
  }
  if(!connected)text('contact',pad.on?'L2 / R2  '+Math.round(100*pad.l)+' / '+Math.round(100*pad.r):'');
}

function restBrowser(){
  pulseUntil=triggerUntil=0;
  lastProfile=-1;
  if(!feedbackActive)return;
  feedbackActive=false;
  if(browserPad.usb)writeBrowser({});
}

function writeBrowser(settings){
  const session=browserPad.session;
  browserPad.setFeedback(settings).catch(()=>{
    if(!browserPad.usb || session!==browserPad.session)return;
    void browserPad.disconnect();
    notify(tr('USB 写入失败，已关闭反馈','USB write failed. Feedback stopped.'));
  });
}

function campFeedback(){
  const heat=Math.ceil(game.heat/4),wet=Math.round(game.rain*10)/10;
  const light=[Math.round((heat?132+heat*4:10)*(1-wet)),Math.round(22+heat*3+48*wet),
    Math.round((heat?4:30)+170*wet)];
  const left={mode:'section',start:.17,end:.82,force:.24+.32*wet};
  const right=heat>=23?{mode:'vibration',start:.25,force:.38,hz:22}:
    {mode:'resistance',start:.2,force:.21+heat*.017};
  return {light,players:[0,4,10,21][game.stage],left,right};
}

function orbitFeedback(mode,active){
  const light=[[28,201,241],[174,74,245],[244,69,33]][mode-1];
  const left={mode:'section',start:.14,end:.77,force:.25};
  let right={mode:'resistance',start:.16,force:.28};
  if(mode===1)right={mode:'breakpoint',start:.24,end:.54,force:.67};
  else if(active)right={mode:'vibration',start:.26,force:mode===2?.52:.38,hz:mode===2?8:10};
  else if(mode===2)right={mode:'section',start:.19,end:.52,force:.46};
  return {light,players:[4,10,21][mode-1],left,right};
}

function browserFeedback(now){
  if(paused || document.hidden || dialogOpen() || !$('feedback').checked)return restBrowser();
  const mode=arcade?orbit.mode:0;
  if(lastProfile!==mode)pulseUntil=triggerUntil=0;
  lastProfile=mode;feedbackActive=true;
  if(mode && (pending & 64)){
    pulse=[mode===1?92:40,mode===3?65:103];
    pulseUntil=now+(mode===1?72:43);
    triggerUntil=now+(mode===2?145:115);
  }else if(!mode && (pending & 55)){
    pulse=pending&4?[130,96]:pending&2?[28,74]:[74,48];
    pulseUntil=now+(pending&4?320:140);
  }
  const settings=mode?orbitFeedback(mode,now<triggerUntil):campFeedback();
  if(now<pulseUntil)settings.rumble=pulse;
  writeBrowser(settings);
}
