import assert from 'node:assert/strict';import {rig,recorder,Material,Shader,library} from './fixture.mjs';
import SkinPaletteCodec from '../src/SkinPaletteCodec.js';
const r=rig();
// Mandatory consumption of an API on an existing production type. An old
// library with a generic counted test and an empty new module must fail here.
assert.equal(r.mesh.setSkinCompression(null),r.mesh);
const p0=r.palette();r.bones[1].position.x=2;r.prepare();const p1=r.palette();
const codec=new SkinPaletteCodec(r.mesh,[p0,p1],1);assert.equal(codec.basisCount,1);assert.equal(codec.texture.width,8);assert.equal(codec.texture.height,2);assert.ok(codec.texture.pixels instanceof Float32Array);
const result=codec.project(p1,1e-3);assert.equal(result.fallback,false);assert.equal(result.rank,1);assert.equal(result.coefficients.length,1);assert.ok(result.errorBound<=1e-3);assert.ok(Math.abs(result.palette[28]-2)<1e-5);
assert.equal(r.mesh.setSkinCompression(codec,1e-3),r.mesh);r.renderer.render(r.scene,r.camera,true);let d=r.draws.at(-1);
assert.equal(r.mesh.skinCompressionState.rank,1);assert.equal(d.uniforms.skinCodecRank,1);assert.equal(d.uniforms.skinCodecCoefficients.length,1);
assert.ok(!d.calls.some(c=>c.uniform==='skinMatrix'),'compressed draw must not upload full palette');
const atlas=d.textures.find(t=>t.unit===d.uniforms.skinCodecTexture);assert.ok(atlas?.pixels?.length===64);const coeff=d.uniforms.skinCodecCoefficients[0];assert.ok(Math.abs(atlas.pixels[28]+coeff*atlas.pixels[60]-2)<1e-5);
assert.ok(d.vertexCode.includes('#define TASK_CODEC_CHUNK_BOUND 1'),'new GLSL source must enter the real program');assert.match(d.vertexCode,/#define\s+SKIN_CODEC(?:\s|$)/);
for(const shader of [library.get('clay.prez'),new Shader(Shader.source('clay.sm.depth.vertex'),Shader.source('clay.sm.depth.fragment'))]){const draw=r.submit(r.mesh,new Material({shader}));assert.ok(draw.vertexCode.includes('#define TASK_CODEC_CHUNK_BOUND 1'));assert.equal(draw.uniforms.skinCodecRank,1);}
r.bones[1].position.y=3;r.prepare();d=r.submit(r.mesh);assert.equal(d.uniforms.skinCodecRank,-1);assert.equal(r.mesh.skinCompressionState.fallback,true);assert.equal(d.uniforms.skinMatrix[29],3);
const textureBackend=recorder();textureBackend.renderer.maxJointNumber=0;d=textureBackend.submit(r.mesh);assert.ok(d.vertexCode.includes('#define USE_SKIN_MATRICES_TEXTURE'));assert.equal(d.uniforms.skinCodecRank,-1);const full=d.textures.find(t=>t.unit===d.uniforms.skinMatricesTexture);assert.equal(full.pixels[29],3);
assert.equal(r.mesh.setSkinCompression(null),r.mesh);console.log('SKIN_CODEC_API_PROBE_OK compressed_atlas_and_both_fallbacks');
