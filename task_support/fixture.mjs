import Scene from '../src/Scene.js';
import Node from '../src/Node.js';
import Mesh from '../src/Mesh.js';
import Geometry from '../src/Geometry.js';
import Material from '../src/Material.js';
import Shader from '../src/Shader.js';
import Skeleton from '../src/Skeleton.js';
import Joint from '../src/Joint.js';
import Perspective from '../src/camera/Perspective.js';
import Renderer from '../src/Renderer.js';
import ProgramManager from '../src/gpu/ProgramManager.js';
import glenum from '../src/core/glenum.js';
import library from '../src/shader/builtin.js';
import shadowSource from '../src/shader/source/shadowmap.glsl.js';
Shader.import(shadowSource);
export {Scene,Node,Mesh,Geometry,Material,Shader,Skeleton,Joint,Renderer,ProgramManager,library};
let uid=800000;
export function device(){
  let active=0,current=null,next=0;const calls=[],textures=[],shaders=[],units=new Map();
  const methods={...glenum,calls,textures,shaders,
    createShader:type=>{const s={type,source:''};shaders.push(s);return s;},shaderSource:(s,text)=>{s.source=text;calls.push({name:'shaderSource'});},
    // This is a recording backend, not a GLSL compiler. The #error path only
    // witnesses propagation of an explicit backend rejection.
    getShaderParameter:s=>!/^\s*#\s*error\b/m.test(s.source),getShaderInfoLog:()=> 'RECORDING_BACKEND_REJECTED_ERROR_DIRECTIVE',
    createProgram:()=>({id:++next,values:{}}),getProgramParameter:()=>true,getProgramInfoLog:()=>'',getUniformLocation:(p,name)=>({p,name}),getAttribLocation:()=>0,useProgram:p=>{current=p;},
    createTexture:()=>{const t={id:++next};textures.push(t);return t;},activeTexture:u=>{active=u-glenum.TEXTURE0;},bindTexture:(_target,t)=>units.set(active,t),
    texImage2D:(...args)=>{const t=units.get(active),v=args.at(-1);if(t){t.pixels=ArrayBuffer.isView(v)?Array.from(v):null;t.width=args[3];t.height=args[4];}calls.push({name:'texImage2D',texture:t?.id,pixels:t?.pixels?.slice()});},
    deleteTexture:t=>calls.push({name:'deleteTexture',texture:t?.id}),
    getParameter:()=>4096,getExtension:()=>null,
    snapshot:()=>({uniforms:structuredClone(current?.values||{}),textures:[...units].filter(([,t])=>t).map(([unit,t])=>({unit,id:t.id,width:t.width,height:t.height,pixels:t.pixels?.slice()}))})
  };
  return new Proxy(methods,{get(o,k){if(k in o)return o[k];if(typeof k==='string'&&k.startsWith('uniform'))return(loc,...args)=>{const v=args.at(-1),value=ArrayBuffer.isView(v)||Array.isArray(v)?Array.from(v):v;loc.p.values[loc.name]=value;calls.push({name:k,uniform:loc.name,value});};return()=>{calls.push({name:String(k)});};}});
}
export function recorder(){
  const gl=device(),renderer=Object.create(Renderer.prototype),draws=[];
  renderer.gl=gl;renderer.__uid__=uid++;renderer.clearBit=0;renderer.maxJointNumber=64;renderer.logDepthBuffer=false;
  renderer.getGLExtension=()=>null;renderer.getGLParameter=()=>4096;renderer._programMgr=new ProgramManager(renderer);
  function submit(mesh,material=mesh.material){
    const start=gl.calls.length,program=renderer.getProgram(mesh,material);if(program.__error)throw Error(program.__error);program.bind(renderer);renderer._updateSkeleton(mesh,program,0);
    const draw={...gl.snapshot(),program,vertexCode:program.vertexCode,fragmentCode:program.fragmentCode,calls:gl.calls.slice(start)};draws.push(draw);return draw;
  }
  // Only raster submission is replaced. The real scene/render dispatch,
  // ProgramManager, Shader imports, GLProgram binding and Texture2D run.
  renderer.renderPass=list=>{for(const mesh of list)submit(mesh);};
  renderer.renderPreZ=list=>{for(const mesh of list)submit(mesh,new Material({shader:library.get('clay.prez')}));};
  return {renderer,gl,draws,submit};
}
export function rig(){
  const scene=new Scene(),root=new Node(),bones=[new Node({name:'a'}),new Node({name:'b'})];scene.add(root);for(const b of bones)root.add(b);scene.update();
  const geometry=new Geometry();geometry.attributes.position.fromArray([[0,0,0],[1,0,0],[0,1,0]]);geometry.attributes.joint.fromArray([[0,1,0,1],[0,1,0,1],[0,1,0,1]]);geometry.attributes.weight.fromArray([[.75,0,0],[.25,0,0],[.5,0,0]]);geometry.initIndicesFromArray([[0,1,2]]);geometry.updateBoundingBox();
  const skeleton=new Skeleton();skeleton.joints=bones.map((node,index)=>new Joint({name:node.name,node,index}));skeleton.updateJointMatrices();skeleton.updateJointsBoundingBoxes(geometry);skeleton.update();
  const material=new Material({shader:library.get('clay.basic')}),mesh=new Mesh({geometry,material,skeleton,joints:[0,1],frustumCulling:false});scene.add(mesh);
  const camera=new Perspective({near:.1,far:100});camera.position.set(0,0,5);camera.update();const r=recorder();
  const prepare=()=>{scene.update();skeleton.update();};
  const palette=()=>new Float32Array(skeleton.getSubSkinMatrices(mesh.__uid__,mesh.joints));
  return {scene,root,bones,geometry,skeleton,material,mesh,camera,prepare,palette,...r};
}
