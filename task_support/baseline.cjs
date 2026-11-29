const assert=require('node:assert/strict');
const {surfaceNets}=require('../index');
const mesh=surfaceNets([8,8,8],(x,y,z)=>(y-4)**2+(z-4)**2-5,[[0,0,0],[8,8,8]]);
const edges=new Map();
for(const cell of mesh.cells) for(let i=0;i<cell.length;i++) {
    const edge=[cell[i],cell[(i+1)%cell.length]].sort((a,b)=>a-b).join(',');
    edges.set(edge,(edges.get(edge)||0)+1);
}
assert(mesh.positions.length>0);
assert([...edges.values()].some(n=>n===1));
console.log('BASELINE surface-nets=ok open-axis-edges=1');
