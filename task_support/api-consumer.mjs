// Fixed normal-input consumer; it does not implement the requested sorting algorithm.
import assert from 'node:assert/strict';
import {DepthSortedInstances} from '../examples/jsm/gpgpu/DepthSortedInstances.js';
import {StorageBufferAttribute,Matrix4} from '../src/Three.WebGPU.js';
import {storage} from '../src/Three.TSL.js';
import {createComputeDevice} from './compute-device.mjs';
const input=new Float32Array([0,0,-1,1, 1,0,2,1, 2,0,-1,1, 3,0,-3,1, 4,0,0,1, 5,0,-0,1]);
const positions=new StorageBufferAttribute(input,4),node=storage(positions,'vec4',6).toReadOnly();
assert.equal(typeof DepthSortedInstances,'function','REQUIRED_API DepthSortedInstances missing');
const sorted=new DepthSortedInstances(node,6,{workgroupSize:32}),device=createComputeDevice();
assert(sorted.orderAttribute&&sorted.orderRead?.value===sorted.orderAttribute,'API_ORDER_BINDING');
assert.equal(sorted.sort(device.renderer,new Matrix4().makeTranslation(0,0,-1),6),sorted,'API_SORT_RETURN');
assert(device.records.length>0,'API_NO_COMPUTE_DISPATCH');
assert.deepEqual(Array.from(device.read(sorted.orderAttribute)).slice(0,6),[3,0,2,4,5,1],'API_NORMAL_ORDER');
assert.deepEqual(Array.from(input),[0,0,-1,1,1,0,2,1,2,0,-1,1,3,0,-3,1,4,0,0,1,5,0,-0,1],'API_INPUT_MUTATED');
sorted.dispose();console.log('API_CONSUMER_OK real_kernels=1 stable_depth_order=1');
