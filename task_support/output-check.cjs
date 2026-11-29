const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const dir=process.argv[2];
const obj=fs.readFileSync(path.join(dir,'surface.obj'),'utf8');
const v=obj.split(/\r?\n/).filter(x=>/^v\s/.test(x)),n=obj.split(/\r?\n/).filter(x=>/^vn\s/.test(x)),f=obj.split(/\r?\n/).filter(x=>/^f\s/.test(x));
assert(v.length>=3&&n.length>=3&&f.length>0,'missing OBJ geometry/normals');
for(const line of [...v,...n]){const a=line.trim().split(/\s+/).slice(1).map(Number);assert(a.length===3&&a.every(Number.isFinite));}
for(const line of f)assert(line.includes('/'),'OBJ must carry normal references');
const ppm=fs.readFileSync(path.join(dir,'shading.ppm'),'utf8').replace(/#[^\n]*/g,'').trim().split(/\s+/);
assert.equal(ppm.shift(),'P3');const w=Number(ppm.shift()),h=Number(ppm.shift()),m=Number(ppm.shift());assert(w>=2&&h>=2&&Number.isInteger(w)&&Number.isInteger(h)&&m>0&&m<=65535);
const pixels=ppm.map(Number);assert.equal(pixels.length,w*h*3);assert(pixels.every(x=>Number.isFinite(x)&&x>=0&&x<=m));assert(new Set(pixels).size>2,'empty shading image');
console.log(`EXAMPLE_COMPLETE vertices=${v.length} faces=${f.length} pixels=${w*h}`);
