import assert from 'node:assert/strict';
import {createDevice} from './fixture.mjs';
import {Renderer} from '../src/core/Renderer.js';
import {Geometry} from '../src/core/Geometry.js';
import {Program} from '../src/core/Program.js';
import {Transform} from '../src/core/Transform.js';
import {Camera} from '../src/core/Camera.js';
import {Mat4} from '../src/math/Mat4.js';
import {InstancedMesh} from '../src/extras/InstancedMesh.js';
const gl=createDevice();
const renderer=new Renderer({canvas:gl.canvas,width:64,height:64,autoClear:false});
const matrices=new Float32Array(3*16);
for(let i=0;i<3;i++){new Mat4().toArray(matrices,i*16);matrices[i*16+12]=[-2,0,2][i];matrices[i*16+14]=-5;}
const geometry=new Geometry(gl,{
  position:{size:3,data:new Float32Array([-1,-1,0,1,-1,0,0,1,0])},
  uv:{size:2,data:new Float32Array([0,0,1,0,0.5,1])},
  instanceMatrix:{size:16,instanced:1,data:matrices},
});
const vertex=`attribute vec3 position; attribute vec2 uv; attribute mat4 instanceMatrix;
uniform mat4 projectionMatrix; uniform mat4 viewMatrix; varying vec2 vUv;
void main(){vUv=uv;gl_Position=projectionMatrix*viewMatrix*instanceMatrix*vec4(position,1.0);}`;
const fragment=`precision highp float; varying vec2 vUv; void main(){gl_FragColor=vec4(vUv,0.0,1.0);}`;
const program=new Program(gl,{vertex,fragment,cullFace:false});
const scene=new Transform(); const mesh=new InstancedMesh(gl,{geometry,program});mesh.setParent(scene);
const camera=new Camera(gl,{left:-5,right:5,bottom:-5,top:5,near:0.1,far:50});
mesh.addFrustumCull(); renderer.render({scene,camera,sort:false});
assert.equal(gl.draws.length,1);assert.equal(gl.draws[0].instances,3);assert.equal(gl.draws[0].count,3);
assert.deepEqual(mesh.instanceRenderList.map(t=>t.index),[0,1,2]);
assert.deepEqual(gl.draws[0].attributes.instanceMatrix.data.filter((_,i)=>i%16===12),[-2,0,2]);
assert.equal(geometry.bounds.radius,Math.sqrt(2));
console.log('OGL_NORMAL_DRAW instances=3 vertices=3 radius='+geometry.bounds.radius);
// Existing frustum culling correctly removes the far-away instance.
mesh.instanceTransforms[0].position.x=100;
renderer.render({scene,camera,sort:false});
assert.equal(gl.draws.at(-1).instances,2);assert.deepEqual(mesh.instanceRenderList.map(t=>t.index),[1,2]);
console.log('OGL_FRUSTUM_DRAW instances=2 source_indices=1,2');
mesh.instanceTransforms[0].position.x=-2;
// Ordinary inherited visibility works; instanceTransforms are separate nodes.
const group=new Transform();group.setParent(scene);group.visible=false;
mesh.instanceTransforms[0].setParent(group);
// This is a forward feature probe, not an implementation of clipping.
group.clipPlanes=[[1,0,0,0]];
renderer.render({scene,camera,sort:false});
assert.equal(gl.draws.at(-1).instances,3);

assert.deepEqual(Array.from(geometry.attributes.position.data),[-1,-1,0,1,-1,0,0,1,0]);
console.log('OGL_GAP hidden_instance_still_submitted=1 local_plane_ignored=1 enableClipping='+typeof mesh.enableClipping);
console.log('OGL_BASELINE_OK');
