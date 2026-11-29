import assert from 'node:assert/strict';
import Node from '../src/Node.js';
import InstancedMesh from '../src/InstancedMesh.js';

const i=new InstancedMesh();
i.geometry={boundingBox:null};
i.createInstancedAttribute('group','float',1,2);
i.instancedAttributes.group.value=new Float32Array([11,22]);
for(const x of [1,2,7]){
  const node=new Node();
  node.position.set(x,0,0);
  node.update(true);
  i.instances.push({node});
}
i.update(true);
const uploads=[];
const gl={ARRAY_BUFFER:1,DYNAMIC_DRAW:2,createBuffer(){return{}},
 bindBuffer(){},bufferData(t,v){uploads.push(Array.from(v));}};
const buffers=i.getInstancedAttributesBuffers({__uid__:'demo',gl});
assert.equal(i.getInstanceCount(),3);
assert.equal(uploads[0].length,12);
assert.equal(buffers.find(a=>a.symbol==='group').divisor,2);
assert.deepEqual(uploads.at(-1),[11,22]);
console.log('BASELINE instances=3 packed-matrices=3 custom-divisor=2');
