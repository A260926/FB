import assert from 'node:assert/strict';
import {capsule} from '../index.js';
const c=capsule({nx:8,ny:2,roundSegments:2});
assert(c.cells.length>0 && [...c.cells].every(x=>x<c.positions.length/3));
assert(c.normals.length===c.positions.length && [...c.normals].every(Number.isFinite));
let paired=false;
for(let i=0;i<c.uvs.length;i+=2) for(let j=i+2;j<c.uvs.length;j+=2) {
    if(c.uvs[i]!==0 || c.uvs[j]!==1 || c.uvs[i+1]!==c.uvs[j+1])continue;
    const a=i/2*3,b=j/2*3;
    if([...c.positions.slice(a,a+3)].every((p,k)=>Math.abs(p-c.positions[b+k])<1e-6))
        paired=true;
}
assert(paired);
console.log('BASELINE capsule-indices=ok normals=ok u-seam=paired');
