import fs from 'node:fs';
import vm from 'node:vm';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
export function createRuntime() {
  const events=[];
  const constants=['VERTEX_SHADER','FRAGMENT_SHADER','ARRAY_BUFFER','FLOAT','DEPTH_TEST','BLEND','CULL_FACE','SCISSOR_TEST','COLOR_BUFFER_BIT','DEPTH_BUFFER_BIT','TRIANGLES','STATIC_DRAW','TEXTURE_2D','RGBA','UNSIGNED_BYTE','TEXTURE_MAG_FILTER','TEXTURE_MIN_FILTER','NEAREST','NEAREST_MIPMAP_LINEAR'];
  const gl={}; constants.forEach((k,i)=>gl[k]=2**i);
  let serial=0;
  const creators=['createProgram','createShader','createBuffer','createTexture'];
  for(const name of creators)gl[name]=(...args)=>({kind:name,id:++serial});
  gl.getUniformLocation=(_,name)=>name;
  gl.getAttribLocation=(_,name)=>({p:0,t:1,n:2,p2:3,n2:4}[name]);
  for(const name of ['attachShader','shaderSource','compileShader','linkProgram','useProgram','bindBuffer','enableVertexAttribArray','vertexAttribPointer','enable','disable','viewport','scissor','depthMask','colorMask','depthFunc','clearColor','clearDepth','clear','uniform4f','uniform2f','uniform3f','uniform1f','uniform3fv','bindTexture','drawArrays','bufferData','texImage2D','texParameteri','generateMipmap']) {
    gl[name]=(...args)=>events.push({name,args:args.map(x=>ArrayBuffer.isView(x)?Array.from(x):x)});
  }
  const context=vm.createContext({console,Float32Array,Uint8Array,Math,c:{width:960,height:540,getContext:()=>gl},requestAnimationFrame(){},setTimeout(){return 1},clearTimeout(){},mouse_x:0,mouse_y:0,keys:[],key_next:1,key_prev:2});
  for(const file of ['source/math_utils.js','source/renderer.js','source/game.js'])vm.runInContext(fs.readFileSync(path.join(root,file),'utf8'),context,{filename:file});
  return {context,gl,events,evaluate:(code)=>vm.runInContext(code,context)};
}
