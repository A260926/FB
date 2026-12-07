import {world,batch,ordinary,nearPixel,over} from './fixture.js';
export async function run(check){
 const w=world();check(w.renderer.isWebgl2,'webgl/native-webgl2-context');
 const a=batch(w),b=ordinary(w);const matrixBefore=a.geometry.attributes.instanceMatrix.data.slice(),tintBefore=a.geometry.attributes.tint.data.slice();
 let before=0,after=0;a.onBeforeRender(()=>before++).onAfterRender(()=>after++);
 w.renderer.render({scene:w.scene,camera:w.camera});const pixel=w.read();
 check(w.gl.getError()===w.gl.NO_ERROR,'draw/native-program-geometry-no-error');
 check(w.draws.length===2 && w.draws[0].kind==='drawArrays' && w.draws[1].kind==='drawArraysInstanced' && w.draws[1].args[3]===2,'draw/existing-whole-mesh-order-and-instance-count');
 const existing=over([[0,0,1,.5],[1,0,0,.5],[0,1,0,.5]]),global=over([[1,0,0,.5],[0,0,1,.5],[0,1,0,.5]]);
 check(nearPixel(pixel,existing),'pixels/real-alpha-follows-whole-mesh-order');
 check(!nearPixel(pixel,global),'pixels/global-interleave-is-currently-absent');
 check(before===1&&after===1,'callbacks/existing-once-per-mesh');
 check(a.geometry.attributes.instanceMatrix.data.every((v,i)=>v===matrixBefore[i])&&a.geometry.attributes.tint.data.every((v,i)=>v===tintBefore[i]),'source/no-reorder-without-culling');
 console.log('BASELINE_NATIVE_WEBGL_ALPHA_ASSERTED',JSON.stringify({pixel,existing,global,draws:w.draws}));
 // Change source payload and upload through the real Geometry.draw path.
 a.geometry.attributes.tint.data.set([1,1,0,.5],0);a.geometry.attributes.tint.needsUpdate=true;w.draws.length=0;
 w.renderer.render({scene:w.scene,camera:w.camera});
 check(nearPixel(w.read(),over([[0,0,1,.5],[1,1,0,.5],[0,1,0,.5]])),'upload/changed-tint-reaches-real-fragment-shader');
 b.visible=false;a.addFrustumCull();a.instanceTransforms[1].position.x=100;w.draws.length=0;
 w.renderer.render({scene:w.scene,camera:w.camera});
 check(a.geometry.instancedCount===1&&w.draws.length===1&&w.draws[0].args[3]===1,'cull/real-camera-instance-frustum-and-native-count');
 check(nearPixel(w.read(),over([[1,1,0,.5]])),'cull/remaining-source-instance-pixel');
 let removeError;try{a.removeFrustumCull()}catch(e){removeError=e}
 check(removeError instanceof TypeError && /offBeforeRender/.test(removeError.message),'cull/existing-remove-api-gap-observed');
 console.log('OBSERVED_LEGACY_REMOVE_GAP',String(removeError));
 check(w.gl.getError()===w.gl.NO_ERROR,'state/no-error-after-cull-and-restore');w.close();
 const indexed=world();const m=batch(indexed,[-3,3],[1,0,0,.5,0,1,0,.5],true);indexed.renderer.render({scene:indexed.scene,camera:indexed.camera});
 check(indexed.draws.length===1&&indexed.draws[0].kind==='drawElementsInstanced'&&indexed.draws[0].args[4]===2,'indexed/production-indexed-instanced-draw');
 check(nearPixel(indexed.read(),over([[1,0,0,.5],[0,1,0,.5]])),'indexed/native-pixel-content');
 check(indexed.gl.getError()===indexed.gl.NO_ERROR,'indexed/no-gl-error');indexed.close();console.log('BASELINE_INSTANCE_CULL_UPLOAD_INDEXED_ASSERTED');
}
