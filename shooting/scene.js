import {Mesh,hall,target,stand,shard,weapon,magazine} from './geometry.js';
import {drawEffects} from './effects.js';
import {weapons,switchMs,reloadMs,markLifetime} from './game.js';

const vertex=`#version 300 es
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 paint;
layout(location=3) in vec2 uv;
uniform vec3 offset,angles,eye;
uniform vec3 surfaceNormal;
uniform vec2 look;
uniform float aspect,zoom;
uniform float radius;
uniform int model;
out vec3 N,P,V;
out vec4 color;
out vec2 tex;
mat2 rot(float a){return mat2(cos(a),sin(a),-sin(a),cos(a));}
vec3 turn(vec3 p){
  p.xy=rot(angles.z)*p.xy;
  p.yz=rot(angles.x)*p.yz;
  p.xz=rot(angles.y)*p.xz;
  return p;
}
void main(){
  P=turn(position)+offset;
  if(model>=4){
    vec3 up=abs(surfaceNormal.y)>.95?vec3(0,0,1):vec3(0,1,0);
    vec3 tangent=normalize(cross(up,surfaceNormal));
    P=offset+radius*(tangent*position.x+cross(surfaceNormal,tangent)*position.y);
  }
  N=normalize(turn(normal));
  V=P-eye;
  vec3 p=V;
  if(model==3)p=offset+position*radius;
  p.xz=rot(-look.x)*p.xz;
  p.yz=rot(-look.y)*p.yz;
  gl_Position=vec4(p.x*zoom/aspect,p.y*zoom,-1.001*p.z-.04,-p.z);
  color=paint;tex=uv;
}`;

const fragment=`#version 300 es
precision highp float;
precision highp int;
in vec3 N,P,V;
in vec4 color;
in vec2 tex;
uniform sampler2D atlas;
uniform float hit,flash,charge;
uniform float markAge;
uniform int model;
out vec4 result;
void main(){
  if(model>=4){
    float grain=fract(sin(dot(floor(tex*34.),vec2(12.9898,78.233)))*43758.54);
    float d=length(tex)+.047*sin(17.*tex.x+sin(tex.y*23.))+.07*(grain-.5);
    float opacity=1.-smoothstep(.62,1.,markAge);
    if(model==4){
      // A chipped rim with light catching the lower edge of the puncture.
      float rim=smoothstep(.38,.54,d)*(1.-smoothstep(.57,.78,d));
      vec3 metal=vec3(.57,.64,.7)*rim*(.68-.55*tex.y+.24*grain);
      result=vec4(vec3(.009)+metal,opacity*(1.-smoothstep(.62,.94,d)));
    }else{
      float hot=(1.-smoothstep(0.,.2,markAge))*(1.-smoothstep(.25,.61,d));
      vec3 soot=vec3(.009,.006,.005)+grain*.022;
      result=vec4(soot+vec3(1.,.27,.04)*hot*(.35+.65*grain),
        opacity*(1.-smoothstep(.41,1.,d)));
    }
    return;
  }
  if(model==3){
    float d=length(tex);
    float alpha=pow(max(0.,1.-d),2.);
    result=vec4(mix(color.rgb,vec3(1.),smoothstep(.28,.7,alpha)),alpha);
    return;
  }
  vec3 n=normalize(N),v=normalize(-V),r=reflect(-v,n);
  vec3 light=normalize(vec3(-.45,.8,.35));
  float diffuse=max(dot(n,light),0.);
  float edge=pow(1.-max(0.,dot(n,v)),3.);
  float spec=pow(max(dot(r,light),0.),24.);
  float band=pow(max(0.,cos((P.z-1.)*1.571)),5.);
  vec3 c=color.rgb*(vec3(.34,.41,.53)+diffuse*.68+.19*band);
  c+=vec3(.55,.8,1.)*(spec*.45+.12*edge+.045*band);
  if(model==0){
    if(P.y< -1.625 && n.y>.99){
      float stripe=exp(-abs(abs(P.x)-4.)*2.)+.4*exp(-abs(P.x)*.55);
      c+=vec3(.27,.41,.54)*stripe*(.22+.45*band);
      float seam=abs(fract(P.x/1.8)-.5);
      c*=.68+.32*smoothstep(.0,.01,seam);
    }
    c*=.63+.37*smoothstep(-1.8,-.4,P.y);
    c+=vec3(.13,.25,.35)*pow(max(0.,(abs(P.x)-6.)/3.),2.)*band;
  }else if(model==2){
    // Reflections of the overhead strips and the cool side lights.
    float strip=pow(max(0.,dot(r,normalize(vec3(-.58,.76,.3)))),28.);
    float rim=pow(max(0.,dot(r,normalize(vec3(.94,.27,.18)))),18.);
    c+=vec3(.38,.55,.72)*(.3*max(0.,r.y)+.9*strip+.68*rim);
    c+=vec3(.22,.27,.33)*pow(max(0.,r.y),24.);
    c+=flash*vec3(.9,.37,.08)*max(0.,-n.z+.4);
  }
  if(color.a>.5)c=color.rgb*1.14;
  if(model==2 && charge>0.){
    float energy=color.a>.5?1.:.09+.25*edge;
    c+=vec3(.53,.24,.95)*charge*energy;
  }
  if(tex.x>=0.)c=texture(atlas,tex).rgb;
  c=mix(c,vec3(.16,1.,.67),hit);
  float grain=fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.54);
  c+=.026*(grain-.5);
  c=mix(c,vec3(.23,.34,.46),smoothstep(3.,45.,length(V))*.78);
  result=vec4(c,1.);
}`;

function program(gl){
  const result=gl.createProgram();
  for(const [type,src] of [[gl.VERTEX_SHADER,vertex],[gl.FRAGMENT_SHADER,fragment]]){
    const shader=gl.createShader(type);
    gl.shaderSource(shader,src);gl.compileShader(shader);
    if(!gl.getShaderParameter(shader,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(shader));
    gl.attachShader(result,shader);gl.deleteShader(shader);
  }
  gl.linkProgram(result);
  if(!gl.getProgramParameter(result,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(result));
  gl.useProgram(result);
  return result;
}

function labels(gl){
  const canvas=document.createElement('canvas');
  canvas.width=canvas.height=1024;
  const ctx=canvas.getContext('2d');
  ctx.fillStyle='#131f2d';ctx.fillRect(0,0,1024,1024);
  ctx.textAlign='center';ctx.font='bold 164px Arial';
  ctx.fillStyle='#bceeff';
  ['RANGE 07','A  /  01','B  /  02'].forEach((str,i)=>ctx.fillText(str,512,185+i*256));
  const texture=gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D,texture);
  gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,canvas);
  gl.generateMipmap(gl.TEXTURE_2D);
  return texture;
}

const clamp=(n,max)=>Math.max(-max,Math.min(max,n));
export class Scene {
  constructor(canvas){
    const gl=this.gl=canvas.getContext('webgl2',{alpha:false,antialias:true});
    if(!gl)throw Error('WebGL 2 unavailable');
    this.program=program(gl);
    this.texture=labels(gl);
    this.u={};
    for(const name of ['offset','angles','eye','look','aspect','zoom','hit','flash','charge','model','radius','surfaceNormal','markAge'])
      this.u[name]=gl.getUniformLocation(this.program,name);
    this.assets=[];
    this.surfaces=hall();
    this.room=this.upload(this.surfaces);
    this.effects=document.getElementById('effects').getContext('2d');
    this.stand=this.upload(stand());
    this.shard=this.upload(shard());
    this.disc=this.upload(target());
    this.guns=weapons.map(w=>this.upload(weapon(w.id)));
    this.magazines=weapons.map(w=>this.upload(magazine(w.id)));
    this.glows=[0xff862e,0xa768ff].map(color=>{
      const m=new Mesh();
      const corners=[[-1,-1],[1,-1],[1,1],[-1,1]];
      m.face(corners.map(p=>[...p,0]),color,corners);
      return this.upload(m);
    });
    this.yaw=this.pitch=this.x=0;
    gl.enable(gl.DEPTH_TEST);
    gl.enable(gl.CULL_FACE);
    gl.clearColor(.1,.16,.23,1);
  }
  // A GLB loader can supply the same position/normal/color/UV stream as Mesh.
  upload(mesh){
    const gl=this.gl,vao=gl.createVertexArray(),buffer=gl.createBuffer();
    gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER,buffer);
    gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(mesh.data),gl.STATIC_DRAW);
    [3,3,4,2].forEach((n,i)=>{
      gl.enableVertexAttribArray(i);
      gl.vertexAttribPointer(i,n,gl.FLOAT,false,48,[0,12,24,40][i]);
    });
    const asset={vao,buffer,count:mesh.data.length/12};
    this.assets.push(asset);
    return asset;
  }
  dispose(){
    const gl=this.gl;
    for(const {vao,buffer} of this.assets){
      gl.deleteBuffer(buffer);gl.deleteVertexArray(vao);
    }
    gl.deleteTexture(this.texture);
    gl.deleteProgram(this.program);
  }
  look(dx,dy){
    this.yaw=clamp(this.yaw+dx,.78);
    this.pitch=clamp(this.pitch-dy,.37);
  }
  drawTarget(p,t,motion,flash){
    const age=p.impact?t-p.impact.time:Infinity;
    this.draw(this.stand,1,p.x,p.y,p.z);
    if(p.hp){
      const recoil=motion && age<300?Math.sin(age*.026)*Math.exp(-age/100):0;
      this.draw(this.disc,1,p.x,p.y,p.z-.18*recoil,.23*recoil,0,0,
        flash?Math.max(0,1-age/180)*.9:0);
    }else if(motion && age<1000){
      const seconds=age/1000;
      for(let i=0;i<24;i++){
        const angle=i*2.4;
        const speed=1.8+i%5*.69;
        const d=.13*Math.sqrt(i)+seconds*speed;
        const y=p.y+Math.sin(angle)*d+seconds*(2.1-10*seconds);
        if(y< -1.65)continue;
        this.draw(this.shard,1,p.x+Math.cos(angle)*d,y,p.z+.15+seconds*(i%7-2),
          angle+seconds*9,i+seconds*speed,seconds*12);
      }
    }
  }
  draw(asset,model,x,y,z,pitch=0,yaw=0,roll=0,hit=0){
    const {gl,u}=this;
    gl.uniform1i(u.model,model);
    gl.uniform3f(u.offset,x,y,z);
    gl.uniform3f(u.angles,pitch,yaw,roll);
    gl.uniform1f(u.hit,hit);
    gl.bindVertexArray(asset.vao);
    gl.drawArrays(gl.TRIANGLES,0,asset.count);
  }
  drawMarks(marks,now){
    if(!marks.length)return;
    const {gl,u}=this;
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA);
    gl.depthMask(false);
    gl.enable(gl.POLYGON_OFFSET_FILL);
    gl.polygonOffset(-1,-2);
    for(const mark of marks){
      gl.uniform3fv(u.surfaceNormal,mark.normal);
      gl.uniform1f(u.markAge,(now-mark.time)/markLifetime);
      gl.uniform1f(u.radius,mark.radius);
      this.draw(this.glows[0],mark.burn?5:4,mark.x,mark.y,mark.z);
    }
    gl.disable(gl.POLYGON_OFFSET_FILL);
    gl.depthMask(true);
    gl.disable(gl.BLEND);
  }
  render(game,settings,t){
    const {gl,u}=this,c=gl.canvas;
    const ratio=Math.min(devicePixelRatio,1.5,1920/innerWidth);
    const w=Math.round(innerWidth*ratio),h=Math.round(innerHeight*ratio);
    if(c.width!==w || c.height!==h || this.effects.canvas.width!==w){
      c.width=this.effects.canvas.width=w;
      c.height=this.effects.canvas.height=h;
      gl.viewport(0,0,w,h);
    }
    const a=game.aim,motion=!settings.reduced;
    const age=game.effect?.shot?t-game.effect.time:Infinity;
    const kick=Math.exp(-age/75)*game.weapon.kick*game.effect?.power || 0;
    const core=game.index===2;
    const flash=settings.flash && motion && age<55?(1-age/55)*(core?game.effect.power:1):0;
    gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
    gl.uniform1f(u.aspect,w/h);
    const camera=game.view(this);
    const zoom=1/Math.tan((75-25*a)*Math.PI/360);
    gl.uniform1f(u.zoom,zoom);
    gl.uniform3f(u.eye,this.x,0,0);
    gl.uniform2f(u.look,camera.yaw,camera.pitch);
    gl.uniform1f(u.flash,flash);
    gl.uniform1f(u.charge,game.charge);
    this.draw(this.room,0,0,0,0);
    this.drawMarks(game.marks,t);
    for(const p of game.targets)this.drawTarget(p,t,motion,settings.flash && motion);
    gl.clear(gl.DEPTH_BUFFER_BIT);
    gl.uniform3f(u.eye,0,0,0);
    gl.uniform2f(u.look,0,0);
    gl.uniform1f(u.zoom,1.45);
    const sway=motion?(1-a)*.006:0;
    const reload=game.reload?Math.sin(Math.PI*(t-game.reload.time)/reloadMs):0;
    const swap=game.switching?Math.sin(Math.PI*(t-game.switching.time)/switchMs):0;
    const x=Math.min(core?.27:.21,w/h*.16)*(1-a)+Math.sin(t*.0018)*sway;
    const y=-.225+[.152,.12,.083][game.index]*a-(core?.04*(1-a):0)
      +Math.sin(t*.0026)*sway-(motion?.48*swap+.095*reload:0);
    const z=-.44+.08*a+(motion?kick*.1:0);
    const pitch=(core?.065:.11)*(1-a)+(motion?kick*(core?.12:.39)+reload*.5:0);
    const yaw=-x*(game.index===0?.94:.72);
    const roll=motion?-1.08*reload-.13*swap:0;
    this.draw(this.guns[game.index],2,x,y,z,pitch,yaw,roll);
    const elapsed=game.reload?t-game.reload.time:0;
    const drop=motion && elapsed<600?.28*Math.sin(Math.PI*elapsed/600):0;
    this.draw(this.magazines[game.index],2,x-drop,y-drop*.5,z,pitch,yaw,roll);
    const d=[.55,.98,.68][game.index];
    // Keep the plasma emitter visible between the two upper coils.
    const mx=x+d*Math.sin(yaw),my=y+(core?.045:-.055)+d*Math.sin(pitch);
    const scale=.725*h/(d-z);
    drawEffects(this.effects,game,camera,settings,t,zoom,{x:w/2+mx*scale,y:h/2-my*scale});
    if(flash || game.charge){
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.SRC_ALPHA,gl.ONE);
      gl.disable(gl.DEPTH_TEST);
      gl.uniform1f(u.radius,game.charge?.1+game.charge*.21:.36*flash);
      this.draw(this.glows[core?1:0],3,mx,my,z-d);
      gl.enable(gl.DEPTH_TEST);
      gl.disable(gl.BLEND);
    }
  }
}
