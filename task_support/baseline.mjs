import assert from 'node:assert/strict';
import {MeshBVH} from '../src/core/MeshBVH.js';
import {BufferGeometry,Float32BufferAttribute,Ray,Vector3,DoubleSide} from 'three';
const g=new BufferGeometry();
g.setAttribute('position',new Float32BufferAttribute([
    -1,-1,0, 1,-1,0, 0,1,0,
    -1,-1,-2, 1,-1,-2, 0,1,-2],3));
const ray=new Ray(new Vector3(0,0,2),new Vector3(0,0,-1));
for(const indirect of [false,true]) {
    const tree=new MeshBVH(g.clone(),{indirect,maxLeafSize:1});
    assert.equal(tree.raycastFirst(ray,DoubleSide).distance,2);
    assert.equal(tree.raycastFirst(ray,DoubleSide,0,1),null);
}
console.log('BASELINE direct-nearest=2 indirect-nearest=2 clipped-miss=1');
