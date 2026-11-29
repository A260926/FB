// Headless device boundary. Shader generation, binding layout and uniform packing stay in Three.
import '../src/Three.WebGPU.js';
import assert from 'node:assert/strict';
import ContextNode from '../src/nodes/core/ContextNode.js';
import NodeFrame from '../src/nodes/core/NodeFrame.js';
import WGSLNodeBuilder from '../src/renderers/webgpu/nodes/WGSLNodeBuilder.js';
import {detectRaces} from '../vendor/wgsl_reflect/wgsl_reflect.module.js';
export function createComputeDevice(){
 const memory=new WeakMap(),records=[];
 function bytes(attribute){let b=memory.get(attribute);if(!b){const a=attribute.array;b=a.buffer.slice(a.byteOffset,a.byteOffset+a.byteLength);memory.set(attribute,b);}return b;}
 const renderer={debug:{diagnostics:{keywords:true}},contextNode:new ContextNode(),backend:{isWebGPUBackend:true,isWebGLBackend:false,compatibilityMode:false},hasFeature:()=>false,hasCompatibility:()=>false};
 renderer.compute=(nodes,gridOverride=null)=>{
  if(Array.isArray(nodes)){for(const n of nodes)renderer.compute(n,gridOverride);return;}
  const b=new WGSLNodeBuilder(null,renderer);b.compute=nodes;b.build();
  const frame=new NodeFrame();frame.renderer=renderer;frame.object=nodes;frame.renderId++;frame.frameId++;
  for(const n of b.updateNodes)frame.updateNode(n);
  const bindings={};
  for(const group of b.getBindings()){
   const gi=b.bindingsIndexes[group.name].group,entries=bindings[gi]={};
   for(let i=0;i<group.bindings.length;i++){const binding=group.bindings[i];
    if(binding.isStorageBuffer)entries[i]=bytes(binding.attribute);
    else if(binding.isUniformBuffer){binding.update();const a=binding.buffer;entries[i]={uniform:a.buffer.slice(a.byteOffset,a.byteOffset+a.byteLength)};}
    else throw Error('unsupported compute binding '+binding.name);
   }
  }
  const size=nodes.workgroupSize,grid=gridOverride??nodes.dispatchSize??[Math.ceil(nodes.count/(size[0]*size[1]*size[2])),1,1];
  const entry=/@compute\s+@workgroup_size\([^)]*\)\s*fn\s+(\w+)/s.exec(b.computeShader)?.[1];assert(entry,'MISSING_COMPUTE_ENTRY');
  const errors=[],saved=console.error;console.error=(...args)=>errors.push(args.map(String).join(' '));let result;
  try{result=detectRaces(b.computeShader,entry,typeof grid==='number'?[grid,1,1]:grid,bindings);}finally{console.error=saved;}
  assert.equal(errors.length,0,'WGSL_EXEC_ERRORS '+errors.join('\n'));
  assert.deepEqual(result.errors,[],'WGSL_SCHEDULER_ERRORS');assert.deepEqual(result.races,[],'WGSL_DATA_RACES');
  records.push({name:nodes.name,shader:b.computeShader,grid,bindings:b.getBindings(),builder:b});
 };
 return {renderer,records,read(attribute,Type=attribute.array.constructor){return new Type(bytes(attribute).slice(0));},write(attribute,data){memory.set(attribute,data.buffer.slice(data.byteOffset,data.byteOffset+data.byteLength));}};
}
