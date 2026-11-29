const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path');
function load(withTarget=false){
 const root=path.resolve(__dirname,'..');
 const ctx=vm.createContext({console,Float32Array,Float64Array,Int8Array,Int16Array,Int32Array,Uint8Array,Uint16Array,Uint32Array,Uint8ClampedArray,ArrayBuffer,DataView,Map,Set,WeakMap,WeakSet,setTimeout,clearTimeout,performance,HTMLCanvasElement:class HTMLCanvasElement{}});
 ctx.global=ctx;ctx.self=ctx;
 for(const f of ['external/gl-matrix.js','external/litegl.js','src/rendeer.js',...(withTarget?['src/rendeer-occlusion.js']:[])]){
  const p=path.join(root,f);if(!fs.statSync(p).size)throw Error('empty production file: '+f);vm.runInContext(fs.readFileSync(p,'utf8'),ctx,{filename:f});
 }
 return ctx;
}
function cpuRenderer(c){
 const R=c.RD, r=Object.create(R.Renderer.prototype);
 c.gl={meshes:{},textures:{},viewport_data:new Float32Array([0,0,64,64]),extensions:{},webgl_version:2};
 Object.assign(r,{gl:c.gl,context:c.gl,_nodes:[],renderables:[],renderables_pool:[],used_renderables:0,lights:[],outline_renderables:[],frame:0,stats:{draw_calls:0},allow_instancing:true,supports_instancing:true,allow_shadowmaps:false,allow_skinning:true,allow_morphtargets:true,small_objects_ratio_threshold:0,point_size:1,_light_vector:new Float32Array([1,1,1]),_uniforms:{u_res:new Float32Array(4)},_bg_color:new Float32Array(4),global_uniforms_containers:[],_state:[]});
 return r;
}
module.exports={load,cpuRenderer};
