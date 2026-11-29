// General device tests, unrelated to the target depth-sort algorithm.
import assert from 'node:assert/strict';
import {detectRaces} from '../vendor/wgsl_reflect/wgsl_reflect.module.js';
const shader=`@group(0) @binding(0) var<storage,read_write> out:array<u32>;
var<workgroup> tile:array<u32,4>;
var<private> slot:u32;
@compute @workgroup_size(4) fn main(@builtin(global_invocation_id) gid:vec3u,@builtin(local_invocation_index) lid:u32){
slot=gid.x; tile[lid]=slot;workgroupBarrier();out[slot]=tile[3u-lid];}`;
const out=new Uint32Array(8);let result=detectRaces(shader,'main',[2,1,1],{0:{0:out.buffer}});assert.deepEqual(result,{races:[],errors:[]});assert.deepEqual([...out],[3,2,1,0,7,6,5,4]);
result=detectRaces(shader.replace('workgroupBarrier();',''),'main',[2,1,1],{0:{0:new Uint32Array(8).buffer}});assert(result.races.length>0,'MISSING_BARRIER_NOT_DETECTED');
result=detectRaces(shader.replace('slot=gid.x;','if(gid.x>=6u){return;}slot=gid.x;'),'main',[2,1,1],{0:{0:new Uint32Array(8).buffer}});assert(result.errors.some(e=>e.includes('Barrier divergence')),'EARLY_EXIT_NOT_DETECTED');
const reset=`@group(0) @binding(0) var<storage,read_write> out:array<u32>;var<workgroup> count:atomic<u32>;
@compute @workgroup_size(4) fn main(@builtin(global_invocation_id) gid:vec3u){atomicAdd(&count,1u);workgroupBarrier();out[gid.x]=atomicLoad(&count);}`;
const values=new Uint32Array(8);result=detectRaces(reset,'main',[2,1,1],{0:{0:values.buffer}});assert.deepEqual(result,{races:[],errors:[]});assert.deepEqual([...values],[4,4,4,4,4,4,4,4]);
console.log('DEVICE_SELFTEST_OK private_isolation=1 group_reset=1 missing_barrier_rejected=1 divergent_barrier_rejected=1');
