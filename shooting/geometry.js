// Interleaved triangles: position, normal, linear tint/emission and decal UV.
export class Mesh {
  data=[];
  // Möller–Trumbore against the rendered triangles, with the same back-face
  // culling as WebGL. The ray starts at (x,0,0) and travels along (dx,dy,-1).
  intersect(x,dx,dy){
    const v=this.data;
    let distance=Infinity,normal=null;
    for(let i=0;i<v.length;i+=36){
      const ax=v[i],ay=v[i+1],az=v[i+2];
      const bx=v[i+12]-ax,by=v[i+13]-ay,bz=v[i+14]-az;
      const cx=v[i+24]-ax,cy=v[i+25]-ay,cz=v[i+26]-az;
      const px=dy*cz+cy,py=-cx-dx*cz,pz=dx*cy-dy*cx;
      const det=bx*px+by*py+bz*pz;
      if(det<1e-9)continue;
      const u=(x-ax)*px-ay*py-az*pz;
      if(u<0 || u>det)continue;
      const qx=az*by-ay*bz,qy=-az*bx-(x-ax)*bz,qz=(x-ax)*by+ay*bx;
      const w=dx*qx+dy*qy-qz;
      if(w<0 || u+w>det)continue;
      const d=(cx*qx+cy*qy+cz*qz)/det;
      if(d<=0 || d>=distance)continue;
      distance=d;
      normal=[by*cz-bz*cy,bz*cx-bx*cz,bx*cy-by*cx];
    }
    if(!normal)return null;
    const length=Math.hypot(...normal);
    return {distance,normal:normal.map(n=>n/length)};
  }
  face(points,color,uv,normals){
    const [a,b,c]=points;
    const [x,y,z]=b.map((v,i)=>v-a[i]),[u,v,w]=c.map((n,i)=>n-a[i]);
    const normal=[y*w-z*v,z*u-x*w,x*v-y*u];
    const rgb=[color>>16&255,color>>8&255,color&255].map(n=>n/255);
    for(const i of points.length===3?[0,1,2]:[0,1,2,0,2,3]){
      this.data.push(...points[i],...(normals?.[i]||normal),...rgb,color>0xffffff?1:0,...(uv?.[i]||[-1,-1]));
    }
  }
  // Sweep a rounded rectangle along the bore. The end bevels share normals
  // with the side walls so highlights travel smoothly across the corners.
  casework(x,y,z,w,h,d,color,r=Math.min(w,h)*.24){
    const bevel=Math.min(r*.65,d*.32);
    let last;
    for(const side of [-1,1]){
      for(let k=0;k<=3;k++){
        const tilt=side*(side<0?3-k:k)*Math.PI/6;
        const radius=r-bevel*(1-Math.cos(tilt));
        const depth=z+side*(d/2-bevel)+Math.sin(tilt)*bevel;
        const ring=[];
        for(let corner=0;corner<4;corner++){
          const cx=x+(corner===0 || corner===3?1:-1)*(w/2-r);
          const cy=y+(corner<2?1:-1)*(h/2-r);
          for(let j=0;j<=5;j++){
            const a=(corner+j/5)*Math.PI/2;
            const u=Math.cos(a),v=Math.sin(a);
            ring.push({p:[cx+u*radius,cy+v*radius,depth],
              n:[u*Math.cos(tilt),v*Math.cos(tilt),Math.sin(tilt)]});
          }
        }
        for(let i=0;i<ring.length;i++){
          const j=(i+1)%ring.length;
          if(last){
            const quad=[last[i],last[j],ring[j],ring[i]];
            this.face(quad.map(v=>v.p),color,null,quad.map(v=>v.n));
          }
          if(!last || side===1 && k===3){
            const cap=[[x,y,depth],ring[i].p,ring[j].p];
            this.face(side<0?cap.reverse():cap,color);
          }
        }
        last=ring;
      }
    }
  }
  box(x,y,z,w,h,d,color,angle=0){
    const pts=[];
    for(let i=0;i<8;i++){
      const a=i&1?w/2:-w/2,b=i&2?h/2:-h/2;
      pts.push([x+a*Math.cos(angle)-b*Math.sin(angle),y+b*Math.cos(angle)+a*Math.sin(angle),z+(i&4?d:-d)/2]);
    }
    for(const ids of [[4,5,7,6],[1,0,2,3],[0,4,6,2],[5,1,3,7],[6,7,3,2],[0,1,5,4]])
      this.face(ids.map(i=>pts[i]),color);
  }
  tube(x,y,z,r,d,color,n=24){
    const p=(i,s)=>[x+r*Math.cos(i*2*Math.PI/n),y+r*Math.sin(i*2*Math.PI/n),z+s*d/2];
    for(let i=0;i<n;i++){
      const a=i*2*Math.PI/n,b=(i+1)*2*Math.PI/n;
      const u=[Math.cos(a),Math.sin(a),0],v=[Math.cos(b),Math.sin(b),0];
      this.face([p(i,1),p(i,-1),p(i+1,-1),p(i+1,1)],color,null,n>=16?[u,u,v,v]:null);
      for(const s of [-1,1])this.face([[x,y,z+s*d/2],p(i,s),p(i+s,s)],color);
    }
  }
  label(x,y,z,w,h,row){
    this.face([[x-w/2,y+h/2,z],[x-w/2,y-h/2,z],[x+w/2,y-h/2,z],[x+w/2,y+h/2,z]],
      0x1ffffff,[[0,row/4],[0,(row+1)/4],[1,(row+1)/4],[1,row/4]]);
  }
}

const steel=0x455569,dark=0x202938,ice=0x167e5ff,white=0x1eaffff,amber=0x1ffa34a;
export function hall(){
  const m=new Mesh();
  const box=m.box.bind(m);
  box(0,-1.76,-13,20,.2,36,0x364253);
  box(0,5.2,-13,20,.25,36,dark);
  box(0,1.6,-30,20,7,.4,steel);
  for(let x=-9;x<=9;x++){
    box(x,1.5,-29.65,.9,6,.24,dark);
    box(x,2.95,-29.49,.62,.06,.02,ice);
  }
  m.label(0,2.68,-29.45,7,1.55,0);
  for(let k=0;k<8;k++){
    const z=1-4*k;
    box(0,4.72,z,19,.32,.5,steel);
    box(0,4.51,z,6,.08,.54,dark);
    box(0,4.45,z,5.6,.04,.21,white);
    box(0,-1.654,z,18,.01,.035,dark);
    for(const s of [-1,1]){
      box(s*9,1.5,z-1.9,.32,6.6,4,0x4d6073);
      box(s*8.7,1.5,z,.55,6.55,.64,dark);
      box(s*8.35,1.5,z,.1,5.9,.38,steel);
      box(s*8.28,1.5,z,.06,3,.1,white);
      box(s*7.45,3.56,z,3.3,.51,.55,steel,s*.82);
      box(s*7.32,3.33,z+.29,2.1,.08,.06,ice,s*.82);
      box(s*8.4,-1,z-2,.9,1.25,3.97,dark);
      box(s*7.93,-.49,z-2,.04,.065,3.84,amber);
      for(let i=0;i<6;i++)box(s*8.74,.18+i*.38,z-2,.18,.31,3.2,0x263545);
      for(const x of [1.8,5.4]){
        box(s*x,-1.64,z-2,.27,.05,4,dark);
        box(s*x,-1.603,z-2,.035,.025,3.65,ice);
        box(s*(x+.23),-1.649,z-2,.055,.02,3.96,0x9aa9b2);
        box(s*x,4.8,z-2,.22,.26,4,0x111926);
      }
      for(let i=0;i<6;i++)box(s*(2.4+i*.21),-1.64,z,.1,.05,.25,0xd69950);
      box(s*4,4.87,z-2,1.15,.15,3.4,0x536579);
      box(s*4,4.77,z-2,.32,.05,3.18,white);
    }
  }
  for(const s of [-1,1]){
    for(let i=0;i<4;i++){
      const x=s*(6.25+.32*i);
      m.tube(x,4.83,-13,.13,33,steel,10);
    }
    box(s*6.25,.15,-6.5,2.25,3.7,.7,dark);
    box(s*6.25,1.7,-6.11,2,.08,.09,amber);
    m.label(s*6.25,.6,-6.1,1.95,.83,s<0?1:2);
    for(let i=0;i<8;i++)box(s*6.25,-.14-i*.14,-6.1,1.8,.07,.1,steel);
  }
  return m;
}

export function stand(){
  const m=new Mesh();
  m.box(0,-1,0,.12,1.9,.13,steel);
  m.box(0,-1.52,0,1.22,.24,.67,dark);
  m.box(0,-1.5,.35,.88,.04,.01,ice);
  return m;
}

export function shard(){
  const m=new Mesh();
  const a=[-.21,-.12,.04],b=[.23,-.08,.04],c=[.04,.24,.04],d=[0,0,-.09];
  m.face([a,b,c],steel);
  m.face([a,d,b],0x1ff843a);
  m.face([b,d,c],dark);
  m.face([c,d,a],0x99b5c8);
  return m;
}

export function target(){
  const m=new Mesh();
  m.tube(0,0,0,.84,.25,dark,48);
  m.tube(0,0,.13,.78,.04,steel,48);
  m.tube(0,0,.16,.72,.025,0x1ff7844,48);
  m.tube(0,0,.18,.686,.02,0x111a27,48);
  for(const r of [.54,.38,.22]){
    m.tube(0,0,.25-r*.1,r,.006,0x1c0e9ff,48);
    m.tube(0,0,.258-r*.1,r-.024,.006,0x142331,48);
  }
  m.tube(0,0,.25,.15,.01,0x1ff6038,32);
  return m;
}

export function magazine(id){
  const m=new Mesh();
  const z=id==='rifle'?-.31:-.075;
  m.box(0,-.215,z,.105,.19,.12,dark);
  m.box(0,-.312,z,.128,.028,.136,steel);
  m.box(0,-.285,z,.112,.01,.126,id==='core'?0x1bb7fff:ice);
  return m;
}

export function weapon(id){
  const m=new Mesh(),box=m.box.bind(m);
  const shell=m.casework.bind(m);
  const rifle=id==='rifle',core=id==='core',accent=core?0x1bb7fff:rifle?amber:ice;
  const width=rifle?.18:.138;
  // Origin is the rear sight. The bore points down camera -Z.
  shell(0,-.18,-.1,width*.8,.28,.145,dark);
  shell(0,-.076,-.21,width,.136,.43,0x151e2a,.034);
  shell(0,-.026,-.21,width+.012,.071,.42,core?0x655b84:0x8291a1,.029);
  shell(0,.009,-.21,width*.73,.026,.42,steel);
  shell(0,-.069,.011,width*.82,.104,.032,0x364759,.025);
  shell(0,-.065,.027,width*.66,.069,.009,0x0e1620,.021);
  for(let i=-2;i<=2;i++)shell(i*.012,-.055,.032,.008,.012,.004,accent);
  m.tube(0,-.079,.032,.013,.005,steel,24);
  m.tube(0,-.079,.035,.008,.003,0x111721,6);
  shell(0,.033,-.39,.018,.032,.026,dark);
  m.tube(0,.042,-.375,.006,.004,accent);
  for(const s of [-1,1]){
    shell(s*.045,.031,-.014,.026,.045,.034,dark,.011);
    m.tube(s*.045,.04,.004,.009,.004,steel);
    m.tube(s*.045,.04,.007,.005,.003,accent);
    shell(s*width*.49,-.077,-.21,.009,.006,.37,accent);
    for(let i=0;i<7;i++)shell(s*(width/2+.005),-.024,-.035-i*.015,.007,.038,.008,0x303c4c);
    for(const y of [-.11,-.019]){
      m.tube(s*width*.29,y,.028,.006,.004,0x9aa8b9);
      m.tube(s*width*.29,y,.031,.0035,.003,dark,6);
    }
    shell(s*width*.31,.021,-.21,.012,.01,.34,0x98a4b0);
  }
  shell(0,.023,-.21,.069,.012,.32,0x162330);
  if(!rifle){
    shell(0,.029,-.217,.042,.006,.192,0x526276);
    shell(0,.032,-.217,.013,.002,.16,0x0d192c);
    for(let i=0;i<4;i++)box(0,.033,-.077-i*.009,.028,.002,.003,steel);
  }
  m.tube(0,-.06,-.46,.055,.14,steel);
  if(rifle){
    shell(0,-.108,-.57,.15,.14,.42,steel);
    m.tube(0,-.05,-.69,.065,.54,dark);
    for(let i=0;i<10;i++)shell(0,-.044,-.44-i*.035,.17,.095,.019,0x1d2835,.036);
    for(let i=0;i<13;i++)shell(0,.03,-.067-i*.026,.096,.012,.016,dark);
    for(const s of [-1,1]){
      box(s*.087,-.04,-.61,.01,.015,.31,accent);
      shell(s*.065,.083,-.13,.019,.085,.047,dark);
      shell(s*.079,.075,-.13,.016,.046,.043,steel);
      m.tube(s*.065,.079,-.103,.007,.01,steel);
      m.tube(s*.065,.079,-.097,.004,.003,dark,6);
      shell(s*.065,.111,-.106,.006,.012,.004,amber);
      for(let i=0;i<10;i++){
        const a=(i+.5)*Math.PI/20;
        box(s*(.034+.031*Math.cos(a)),.124+.031*Math.sin(a),-.13,.019,.0056,.047,dark,s*a);
      }
    }
    shell(0,.155,-.13,.075,.019,.047,dark);
    shell(0,.045,-.13,.16,.04,.09,dark);
    for(let i=-3;i<=3;i++)box(i*.013,.045,-.084,.006,.009,.005,i<=1?amber:steel);
    shell(0,-.165,.062,.15,.105,.18,dark);
  }
  if(core){
    m.tube(0,-.06,-.579,.169,.062,steel,48);
    m.tube(0,-.06,-.544,.155,.014,accent,48);
    m.tube(0,-.06,-.302,.128,.45,0x292d47,48);
    m.tube(0,-.06,-.142,.153,.028,0x697088,48);
    for(let i=0;i<6;i++){
      const a=i*Math.PI/3,x=.126*Math.cos(a),y=-.06+.126*Math.sin(a);
      m.tube(x,y,-.345,.04,.55,0x535171,32);
      m.tube(x,y,-.09,.046,.057,0x9095af,32);
      m.tube(x,y,-.061,.04,.012,dark,32);
      m.tube(x,y,-.054,.032,.006,accent,32);
      m.tube(x,y,-.05,.026,.006,0x31284c,32);
      m.tube(x,y,-.046,.018,.006,0x726b92,12);
      m.tube(x,y,-.042,.012,.005,0x1e3dbff,24);
      for(let j=0;j<7;j++){
        m.tube(x,y,-.18-j*.056,.047,.038,dark,32);
        m.tube(x,y,-.202-j*.056,.044,.009,accent,32);
      }
    }
  }
  return m;
}
