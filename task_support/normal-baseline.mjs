import assert from 'node:assert/strict';import {rig,Material,Shader,library} from './fixture.mjs';
const r=rig();r.bones[1].position.x=2;r.prepare();r.renderer.render(r.scene,r.camera,true);
let d=r.draws.at(-1);assert.equal(d.uniforms.skinMatrix[28],2);assert.equal(d.uniforms.skinMatrix.length,32);assert.ok(d.vertexCode.includes('#define SKINNING'));assert.ok(d.calls.some(c=>c.name==='uniformMatrix4fv'));
const t=rig();t.renderer.maxJointNumber=0;t.bones[1].position.x=2;t.prepare();t.renderer.render(t.scene,t.camera,true);d=t.draws.at(-1);assert.ok(d.vertexCode.includes('#define USE_SKIN_MATRICES_TEXTURE'));assert.equal(typeof d.uniforms.skinMatricesTexture,'number');const tex=d.textures.find(t=>t.unit===d.uniforms.skinMatricesTexture);assert.equal(tex.pixels[28],2);assert.ok(d.calls.some(c=>c.name==='texImage2D'));
const depth=t.submit(t.mesh,new Material({shader:library.get('clay.prez')}));assert.ok(depth.vertexCode.includes('getSkinMatrix'));
const shadow=t.submit(t.mesh,new Material({shader:new Shader(Shader.source('clay.sm.depth.vertex'),Shader.source('clay.sm.depth.fragment'))}));assert.ok(shadow.vertexCode.includes('getSkinMatrix'));
console.log('CLAY_FULL_PALETTE_BASELINE_OK joints=2 uniform_floats=32 texture_translation=2');
console.log('CLAY_SHADER_PIPELINE_BASELINE_OK variants=basic,prez,shadow production_GLProgram_Texture2D');
