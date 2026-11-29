import fs from 'node:fs';
import {Matrix4} from '../src/math/Matrix4.js';
import {Vector4} from '../src/math/Vector4.js';
import {Frustum} from '../src/math/Frustum.js';
import {WebGLRenderList} from '../src/renderers/webgl/WebGLRenderLists.js';
// Run the actual current production recursion, not a copied logical collector.
const source=fs.readFileSync(new URL('../src/renderers/WebGLRenderer.js',import.meta.url),'utf8');
const start=source.indexOf('function projectObject( '),end=source.indexOf('function renderScene( ',start);
if(start<0||end<start)throw Error('production collection function boundary missing');
const body=source.slice(start,end);
const make=new Function('currentRenderList','currentRenderState','objects','_frustum','_frustumArray','_vector4','_projScreenMatrix','currentLODFrame',body+';return projectObject;');
export function collect(scene,camera,currentLODFrame=null,{frustum=null}={}){
  scene.updateMatrixWorld(true);camera.updateMatrixWorld(true);
  const projection=new Matrix4().multiplyMatrices(camera.projectionMatrix,camera.matrixWorldInverse);
  const f=frustum||new Frustum().setFromProjectionMatrix(projection,camera.coordinateSystem,camera.reversedDepth);
  const list=new WebGLRenderList();list.init();const uploads=[];
  const objects={update(object){uploads.push(object);return object.geometry;}};
  const project=make(list,{pushLight(){},pushShadow(){}},objects,f,f,new Vector4(),projection,currentLODFrame);
  project(scene,camera,0,true);list.finish();return {list,uploads,items:[...list.opaque,...list.transmissive,...list.transparent]};
}
