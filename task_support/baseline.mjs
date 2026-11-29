import assert from 'node:assert/strict';
import {fixture} from './fixture.mjs';import {collect} from './collect.mjs';
import {Matrix4} from '../src/math/Matrix4.js';import {Sphere} from '../src/math/Sphere.js';import {Vector3} from '../src/math/Vector3.js';
import {Raycaster} from '../src/core/Raycaster.js';
const {scene,lod,high,low,a}=fixture();const seen=[];
for(const distance of [5,9.5,20,9.5]){a.position.z=distance;const c=collect(scene,a);assert.equal(c.items.length,1);assert.equal(c.uploads.length,1);seen.push(c.items[0].object.name);}
assert.deepEqual(seen,['high','high','low','low']);
a.position.z=5;a.updateMatrixWorld(true);const ray=new Raycaster(new Vector3(0,0,5),new Vector3(0,0,-1));const hits=ray.intersectObject(high,false);assert(hits.length>0);assert.equal(hits[0].distance,5);
const shear=new Matrix4().set(1,1,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1);
const radius=new Sphere(new Vector3(),1).applyMatrix4(shear).radius;
const expected=typeof shear.getMaxStretch==='function'?(1+Math.sqrt(5))/2:Math.sqrt(2);assert(Math.abs(radius-expected)<1e-9);
console.log('BASELINE_LEGACY_OK sequence='+seen.join(',')+' ray_distance='+hits[0].distance);
console.log('SHEAR_OBSERVED radius='+radius+' longest_column='+shear.getMaxScaleOnAxis()+' spectral_bound='+((1+Math.sqrt(5))/2));
