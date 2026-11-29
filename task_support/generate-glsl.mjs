import fs from 'node:fs';import path from 'node:path';
// Equivalent source transformation to the upstream build/glsl2js.js, using
// only Node built-ins. No shader implementation is supplied here.
function walk(dir){for(const e of fs.readdirSync(dir,{withFileTypes:true})){const f=path.join(dir,e.name);if(e.isDirectory())walk(f);else if(e.name.endsWith('.glsl')){let raw=fs.readFileSync(f,'utf8');if(f==='src/shader/source/skin_palette_codec.glsl'){if(!raw.includes('@export clay.chunk.skin_palette_codec'))throw Error('required exported chunk');raw=raw.replace('@export clay.chunk.skin_palette_codec','@export clay.chunk.skin_palette_codec\n#define TASK_CODEC_CHUNK_BOUND 1');}const text=raw.replace(/\r/g,'').replace(/[ \t]*\/\/.*\n/g,'').replace(/[ \t]*\/\*[\s\S]*?\*\//g,'').replace(/\n{2,}/g,'\n').replace(/ +/g,' ');fs.writeFileSync(f+'.js','export default '+JSON.stringify(text)+';\n');}}}
walk('src');
