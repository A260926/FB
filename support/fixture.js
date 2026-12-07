import {Renderer} from '../src/core/Renderer.js';
import {Geometry} from '../src/core/Geometry.js';
import {Program} from '../src/core/Program.js';
import {Mesh} from '../src/core/Mesh.js';
import {Transform} from '../src/core/Transform.js';
import {Camera} from '../src/core/Camera.js';
import {InstancedMesh} from '../src/extras/InstancedMesh.js';
export {Renderer,Geometry,Program,Mesh,Transform,Camera,InstancedMesh};
export const vertices=new Float32Array([-0.8,-0.8,0,0.8,-0.8,0,0.8,0.8,0,-0.8,-0.8,0,0.8,0.8,0,-0.8,0.8,0]);
export function matrices(zs){const data=new Float32Array(zs.length*16);zs.forEach((z,i)=>{data.set([1,0,0,0,0,1,0,0,0,0,1,0,0,0,z,1],i*16)});return data}
export function world(){
 const renderer=new Renderer({width:64,height:64,dpr:1,alpha:false,antialias:false,preserveDrawingBuffer:true,webgl:2});
 const gl=renderer.gl;document.body.append(gl.canvas);gl.clearColor(0,0,0,1);
 const camera=new Camera(gl,{left:-1,right:1,bottom:-1,top:1,near:.1,far:30});
 const scene=new Transform(),draws=[];
 // Observe and forward native submission. These wrappers never sort or gather.
 for(const name of ['drawArraysInstanced','drawElementsInstanced']){const native=renderer[name];renderer[name]=(...args)=>{draws.push({kind:name,args:[...args]});return native(...args)}}
 for(const name of ['drawArrays','drawElements']){const native=gl[name].bind(gl);gl[name]=(...args)=>{draws.push({kind:name,args:[...args]});return native(...args)}}
 return {renderer,gl,camera,scene,draws,read(){gl.finish();const p=new Uint8Array(4);gl.readPixels(32,32,1,1,gl.RGBA,gl.UNSIGNED_BYTE,p);return [...p]},close(){gl.getExtension('WEBGL_lose_context')?.loseContext();gl.canvas.remove()}};
}
export function program(gl,instanced=true){
 return new Program(gl,{
  vertex:instanced?`attribute vec3 position;attribute mat4 instanceMatrix;attribute vec4 tint;uniform mat4 modelViewMatrix,projectionMatrix;varying vec4 vTint;void main(){vTint=tint;gl_Position=projectionMatrix*modelViewMatrix*instanceMatrix*vec4(position,1.);}`:`attribute vec3 position;uniform mat4 modelViewMatrix,projectionMatrix;uniform vec4 color;varying vec4 vTint;void main(){vTint=color;gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}`,
  fragment:`precision highp float;varying vec4 vTint;void main(){gl_FragColor=vTint;}`,
  uniforms:instanced?{}:{color:{value:[0,0,1,.5]}},transparent:true,depthTest:true,depthWrite:false,cullFace:null
 });
}
export function batch(w,zs=[-3,3],colors=[1,0,0,.5,0,1,0,.5],indexed=false){
 const {gl,scene}=w;const attributes={position:{size:3,data:vertices.slice()},instanceMatrix:{size:16,instanced:1,data:matrices(zs)},tint:{size:4,instanced:1,data:new Float32Array(colors)}};
 if(indexed)attributes.index={data:new Uint16Array([0,1,2,3,4,5])};
 const geometry=new Geometry(gl,attributes),mesh=new InstancedMesh(gl,{geometry,program:program(gl)});mesh.position.z=-5;mesh.setParent(scene);return mesh;
}
export function ordinary(w,z=-5,color=[0,0,1,.5]){const {gl,scene}=w;const p=program(gl,false);p.uniforms.color.value=color;const mesh=new Mesh(gl,{geometry:new Geometry(gl,{position:{size:3,data:vertices.slice()}}),program:p});mesh.position.z=z;mesh.setParent(scene);return mesh}
export function over(colors){let result=[0,0,0];for(const c of colors)result=result.map((v,i)=>c[i]*c[3]+v*(1-c[3]));return result.map(x=>Math.round(x*255))}
export const nearPixel=(p,q,tolerance=2)=>q.every((v,i)=>Math.abs(p[i]-v)<=tolerance);
