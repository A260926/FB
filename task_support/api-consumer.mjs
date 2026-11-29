// Fixed consumer of the public entry; not a shader-reload implementation.
import assert from 'node:assert/strict';
import {WebGLRenderer} from '../src/main.js';
import {recordingGL} from './recording-gl.mjs';
const {gl}=recordingGL(), renderer=new WebGLRenderer(gl);
assert.equal(typeof renderer.replaceShaderChunks,'function','REQUIRED_API WebGLRenderer.replaceShaderChunks missing');
const result=renderer.replaceShaderChunks({});
assert(result&&result.updatedPrograms===0,'REQUIRED_API empty replacement result');
console.log('API_CONSUMER_OK');
