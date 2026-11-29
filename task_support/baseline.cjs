const assert=require('node:assert/strict');
const mat=require('../index');
const a=mat.create(),b=mat.create();
mat.lookAt(a,[2,4,5],[0,0,0],[0,1,0]);
assert(mat.invert(b,a));
const c=mat.create();
mat.lookAt(c,[0,3,0],[0,0,0],[0,1,0]);
assert.equal(mat.invert(b,c),null);
console.log('BASELINE normal-view-invertible=1 polar-old-singular=1');
