// Both SDKs ship standalone. Generate their embedded data without adding a
// runtime JSON loader or making Node a requirement for a native build.
import {readFileSync,writeFileSync} from 'node:fs';

const root=new URL('../',import.meta.url);
const read=path=>readFileSync(new URL(path,root),'utf8');
const presets=JSON.parse(read('config/rumble-presets.json'));
const header=read('include/dualsense/dualsense.h');
const names=[...header.matchAll(/^\s*DS5_EFFECT_([A-Z0-9_]+)\b/gm)].map(m=>m[1].toLowerCase());
const limit=Number(header.match(/#define DS5_MAX_RUMBLE_KEYFRAMES (\d+)/)?.[1]);
if(!limit || !names.length || names.length!==Object.keys(presets).length)
  throw Error('Preset definitions must match the public ds5_effect enum');

const native=[],web=[];
for(const name of names){
  const keys=presets[name];
  if(!Array.isArray(keys) || keys.length<2 || keys.length>limit)
    throw Error(`${name}: expected 2..${limit} keyframes`);
  let previous=-1;
  for(const key of keys){
    if(!Array.isArray(key) || key.length!==3 || !key.every(Number.isInteger))
      throw Error(`${name}: expected [time_ms, left, right] integers`);
    const [time,left,right]=key;
    if(time<=previous || time>0xffffffff || left<0 || left>255 || right<0 || right>255)
      throw Error(`${name}: invalid keyframe ${key}`);
    previous=time;
  }
  if(keys[0][0]!==0 || keys.at(-1)[1] || keys.at(-1)[2])
    throw Error(`${name}: start at 0 ms and end with both motors off`);
  const data=JSON.stringify(keys);
  native.push(`    case DS5_EFFECT_${name.toUpperCase()}: {`,
    `      static constexpr Key keys[] = ${data.replaceAll('[','{').replaceAll(']','}')};`,
    '      return play(keys);','    }');
  web.push(`    ${name}:${data}`);
}

function render(path,body){
  const source=read(path);
  const newline=source.includes('\r\n')?'\r\n':'\n';
  const begin='// Generated from config/rumble-presets.json'+newline;
  const end='// End generated presets';
  const start=source.indexOf(begin),stop=source.indexOf(end);
  if(start<0 || stop<start || source.lastIndexOf(begin)!==start || source.lastIndexOf(end)!==stop)
    throw Error(`${path}: missing or ambiguous preset markers`);
  const output=source.slice(0,start+begin.length)+body.replaceAll('\n',newline)+
    source.slice(source.lastIndexOf('\n',stop)+1);
  return {path,output,changed:output!==source};
}

const files=[render('src/rumble.cpp',native.join('\n')+'\n'),
  render('samples/camp/dualsense.js',web.join(',\n')+'\n')];
for(const {path,output,changed} of files){
  if(!changed)continue;
  if(process.argv.includes('--check')){
    console.error(`${path} is stale. Run node tools/generate-rumble-presets.mjs`);
    process.exitCode=1;
  }else writeFileSync(new URL(path,root),output);
}
