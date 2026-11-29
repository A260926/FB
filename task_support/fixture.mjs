import {Renderer} from '../src/core/Renderer.js';
import {Transform} from '../src/core/Transform.js';
import {Camera} from '../src/core/Camera.js';
import {Program} from '../src/core/Program.js';
import {Geometry} from '../src/core/Geometry.js';
import {GLTFSkin} from '../src/extras/GLTFSkin.js';
import {Mat4} from '../src/math/Mat4.js';
export function device() {
  let next=1000, active=0, current=null;
  const values={FLOAT:5126,INT:5124,BOOL:35670,FLOAT_VEC3:35665,FLOAT_MAT3:35675,FLOAT_MAT4:35676,SAMPLER_2D:35678}, units=new Map(), calls=[], draws=[], shaders=[], textures=[];
  const capture=()=>draws.push({program:current, uniforms:structuredClone(current.values),textures:[...units].map(([unit,tex])=>({unit,id:tex?.id,pixels:tex?.pixels?.slice()}))});
  const methods={
    canvas:null, calls,draws,textures,shaders,
    getExtension:()=>null,
    getParameter:()=>16,
    createShader:type=>{const s={type};shaders.push(s);return s;},
    shaderSource:(s,text)=>{s.source=text;},getShaderInfoLog:()=>'',
    createProgram:()=>({shaders:[],values:{}}),attachShader:(p,s)=>p.shaders.push(s),
    linkProgram:p=>{const text=p.shaders.map(s=>s.source).join('\n');const seen=new Set();p.uniforms=[...text.matchAll(/uniform\s+(\w+)\s+(\w+)\s*;/g)].filter(x=>!seen.has(x[2])&&seen.add(x[2])).map(x=>({name:x[2],type:gl[{mat4:'FLOAT_MAT4',mat3:'FLOAT_MAT3',sampler2D:'SAMPLER_2D',int:'INT',bool:'BOOL',float:'FLOAT',vec3:'FLOAT_VEC3'}[x[1]]],size:1}));p.attributes=[...text.matchAll(/attribute\s+(\w+)\s+(\w+)\s*;/g)].map(x=>({name:x[2],type:gl.FLOAT,size:1}));},
    getProgramParameter:(p,key)=>key===gl.LINK_STATUS?true:key===gl.ACTIVE_UNIFORMS?p.uniforms.length:key===gl.ACTIVE_ATTRIBUTES?p.attributes.length:0,
    getProgramInfoLog:()=>'',getActiveUniform:(p,i)=>p.uniforms[i],getUniformLocation:(p,name)=>({p,name}),
    getActiveAttrib:(p,i)=>p.attributes[i],getAttribLocation:(p,name)=>p.attributes.findIndex(a=>a.name===name),
    useProgram:p=>{current=p;},
    activeTexture:unit=>{active=unit-gl.TEXTURE0;},
    createTexture:()=>{const t={id:++next};textures.push(t);return t;},
    bindTexture:(_target,t)=>units.set(active,t),
    texImage2D:(...args)=>{const t=units.get(active);const pixels=args.at(-1);if(t)t.pixels=ArrayBuffer.isView(pixels)?Array.from(pixels):null;calls.push({name:'texImage2D',id:t?.id,pixels:t?.pixels?.slice()});},
    deleteTexture:t=>{calls.push({name:'deleteTexture',id:t?.id});if(t)t.deleted=true;},
    createBuffer:()=>({id:++next}),createVertexArray:()=>({id:++next}),
    drawArrays:capture,drawElements:capture,drawArraysInstanced:capture,drawElementsInstanced:capture,
  };
  const gl=new Proxy(methods,{get(o,k){if(k in o)return o[k];if(typeof k==='string'&&/^[A-Z][A-Z0-9_]*$/.test(k))return values[k]??(values[k]=++next);if(typeof k==='string'&&k.startsWith('uniform'))return (loc,...args)=>{let v=args.at(-1);loc.p.values[loc.name]=ArrayBuffer.isView(v)||Array.isArray(v)?Array.from(v):v;calls.push({name:k,uniform:loc.name});};return (...args)=>{calls.push({name:String(k)});};}});
  methods.canvas={width:64,height:64,style:{},getContext:()=>gl};
  return gl;
}
export const legacyVertex=`attribute vec3 position; attribute vec4 skinIndex; attribute vec4 skinWeight;
uniform mat4 modelViewMatrix; uniform mat4 projectionMatrix; uniform sampler2D boneTexture; uniform int boneTextureSize;
void main(){float d=1.0/float(boneTextureSize); vec4 c0=texture2D(boneTexture,vec2(.5*d,.5*d));vec4 c1=texture2D(boneTexture,vec2(1.5*d,.5*d));vec4 c2=texture2D(boneTexture,vec2(2.5*d,.5*d));vec4 c3=texture2D(boneTexture,vec2(3.5*d,.5*d));gl_Position=projectionMatrix*modelViewMatrix*mat4(c0,c1,c2,c3)*vec4(position,1.);}`;
export function rig(vertex=legacyVertex) {
  const gl=device(), renderer=new Renderer({canvas:gl.canvas,width:64,height:64});
  const scene=new Transform(), parent=new Transform(), bone=new Transform();
  parent.setParent(scene);bone.setParent(parent);bone.bindInverse=new Mat4();
  const geometry=new Geometry(gl,{position:{size:3,data:new Float32Array([0,0,0,1,0,0,0,1,0])},skinIndex:{size:4,data:new Float32Array(12)},skinWeight:{size:4,data:new Float32Array([1,0,0,0,1,0,0,0,1,0,0,0])}});
  const program=new Program(gl,{vertex,fragment:'precision highp float;void main(){gl_FragColor=vec4(1.);}'});
  const skin=new GLTFSkin(gl,{skeleton:{joints:[bone]},geometry,program});skin.setParent(scene);
  const camera=new Camera(gl);camera.position.z=5;
  const render=(cam=camera)=>renderer.render({scene,camera:cam,frustumCull:false,sort:false,clear:false});
  return {gl,renderer,scene,parent,bone,geometry,program,skin,camera,render};
}
