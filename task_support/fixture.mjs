import { Renderer } from '../src/core/Renderer.js';
import { Program } from '../src/core/Program.js';
import { Geometry } from '../src/core/Geometry.js';
import { Mesh } from '../src/core/Mesh.js';
import { Transform } from '../src/core/Transform.js';
import { Camera } from '../src/core/Camera.js';
export { Renderer, Program, Geometry, Mesh, Transform, Camera };
export function device() {
 const constants=new Map(Object.entries({FLOAT_MAT4:35676,FLOAT_MAT3:35675,FLOAT_VEC3:35665,FLOAT:5126,UNSIGNED_SHORT:5123,UNSIGNED_INT:5125,TRIANGLES:4,CCW:2305,CW:2304})); let next=1000000,handle=0,model=Array(16).fill(0),front=0;
 const calls=[],draws=[];
 const canvas={width:64,height:64,style:{},getContext(){return gl;}};
 const gl=new Proxy({canvas,calls,draws},{get(t,k){
  if(k in t)return t[k];
  if(typeof k==='string'&&/^[A-Z][A-Z0-9_]+$/.test(k)){if(!constants.has(k))constants.set(k,next++);return constants.get(k);}
  const f=(...args)=>{
   calls.push({name:k,args});
   if(k==='getExtension')return null;
   if(k==='getParameter')return 16;
   if(k==='getProgramParameter')return args[1]===gl.ACTIVE_UNIFORMS?3:args[1]===gl.ACTIVE_ATTRIBUTES?1:true;
   if(k==='getShaderParameter')return true;
   if(k==='getProgramInfoLog'||k==='getShaderInfoLog')return '';
   if(k==='getActiveAttrib')return {name:'position',size:1,type:gl.FLOAT_VEC3};
   if(k==='getAttribLocation')return 0;
   if(k==='getActiveUniform')return {name:['modelMatrix','viewMatrix','projectionMatrix'][args[1]],size:1,type:gl.FLOAT_MAT4};
   if(k==='getUniformLocation')return args[1];
   if(k.startsWith('create'))return {kind:k,id:++handle};
   if(k==='uniformMatrix4fv'&&args[0]==='modelMatrix')model=Array.from(args[2]);
   if(k==='frontFace')front=args[0];
   if(k==='drawArrays'||k==='drawElements')draws.push({modelMatrix:model.slice(),count:args[k==='drawArrays'?2:1],frontFace:front});
  };
  t[k]=f;return f;
 }});
 const renderer=new Renderer({canvas,width:64,height:64,autoClear:false});return {gl,renderer,calls,draws,reset(){calls.length=0;draws.length=0;}};
}
export function triangle(gl){return new Geometry(gl,{position:{size:3,data:new Float32Array([-.2,-.2,0,.2,-.2,0,0,.2,0])}});}
export function material(gl){return new Program(gl,{vertex:'attribute vec3 position; uniform mat4 modelMatrix,viewMatrix,projectionMatrix; void main(){gl_Position=projectionMatrix*viewMatrix*modelMatrix*vec4(position,1.0);}',fragment:'precision highp float; void main(){gl_FragColor=vec4(1.0);}'});}
export function camera(){const c=new Camera(null,{left:-2,right:2,bottom:-2,top:2,near:.1,far:20});c.position.z=5;c.updateMatrixWorld();return c;}
