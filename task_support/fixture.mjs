// Recording WebGL device: no scene traversal, transforms, culling or clipping.
// Author support, MIT. The real OGL classes own all rendering decisions.
export function createDevice() {
  const constants = {FLOAT:5126, INT:5124, UNSIGNED_SHORT:5123, UNSIGNED_INT:5125,
    TRIANGLES:4, ARRAY_BUFFER:34962, ELEMENT_ARRAY_BUFFER:34963, STATIC_DRAW:35044,
    DYNAMIC_DRAW:35048, VERTEX_SHADER:35633, FRAGMENT_SHADER:35632, LINK_STATUS:35714,
    ACTIVE_UNIFORMS:35718, ACTIVE_ATTRIBUTES:35721, MAX_COMBINED_TEXTURE_IMAGE_UNITS:35661,
    ONE:1, ZERO:0, FUNC_ADD:32774, CCW:2305, CW:2304, BACK:1029, LEQUAL:515,
    DEPTH_TEST:2929, CULL_FACE:2884, BLEND:3042, STENCIL_TEST:2960, FRAMEBUFFER:36160,
    COLOR_BUFFER_BIT:16384, DEPTH_BUFFER_BIT:256, STENCIL_BUFFER_BIT:1024,
    TEXTURE0:33984, TEXTURE_2D:3553, ALWAYS:519, KEEP:7680};
  const types = {float:5126,int:5124,vec2:35664,vec3:35665,vec4:35666,mat2:35674,mat3:35675,mat4:35676};
  const draws = [], uploads = [], deletes = [], calls = [];
  let id=0, currentProgram=null, currentVAO={pointers:new Map()}, frontFace=constants.CCW;
  const buffers=new Map();
  const clone = x => x && ArrayBuffer.isView(x) ? Array.from(x) : x;
  function reflect(program, qualifier) {
    const result=[]; const seen=new Set();
    for (const shader of program.shaders) {
      const regex=new RegExp('\\b'+qualifier+'\\s+(?:(?:lowp|mediump|highp)\\s+)?(\\w+)\\s+(\\w+)(?:\\[(\\d+)\\])?\\s*;', 'g');
      for (const m of shader.source.matchAll(regex)) {
        if (!seen.has(m[2])) {seen.add(m[2]); result.push({name:m[2],type:types[m[1]],size:Number(m[3]||1)});}
      }
    }
    return result;
  }
  const gl={...constants, canvas:{width:64,height:64,style:{}}, draws, uploads, deletes, calls,
    getExtension(){return null;}, getParameter(){return 16;},
    createBuffer(){return {id:++id,data:[]};},
    bindBuffer(target,buffer){buffers.set(target,buffer);},
    bufferData(target,data){const b=buffers.get(target);b.data=clone(data);uploads.push({buffer:b.id,data:clone(data)});},
    bufferSubData(target,offset,data){const b=buffers.get(target);const start=offset/data.BYTES_PER_ELEMENT;for(let i=0;i<data.length;i++)b.data[start+i]=data[i];uploads.push({buffer:b.id,offset,data:clone(data)});},
    deleteBuffer(buffer){deletes.push(buffer?.id);},
    createVertexArray(){return {id:++id,pointers:new Map()};},
    bindVertexArray(vao){currentVAO=vao||{pointers:new Map()};},
    deleteVertexArray(){},
    vertexAttribPointer(location,size,type,normalized,stride,offset){currentVAO.pointers.set(location,{buffer:buffers.get(gl.ARRAY_BUFFER),size,type,normalized,stride,offset,divisor:0});},
    vertexAttribDivisor(location,divisor){const p=currentVAO.pointers.get(location);if(p)p.divisor=divisor;},
    enableVertexAttribArray(){}, disableVertexAttribArray(){},
    createShader(type){return {id:++id,type,source:''};},
    shaderSource(shader,source){shader.source=source;}, compileShader(){}, getShaderInfoLog(){return '';},
    createProgram(){return {id:++id,shaders:[],uniforms:{}};},
    attachShader(program,shader){program.shaders.push(shader);},
    linkProgram(program){program.attributes=reflect(program,'attribute');program.reflectedUniforms=reflect(program,'uniform');},
    getProgramParameter(program,key){if(key===gl.ACTIVE_UNIFORMS)return program.reflectedUniforms.length;if(key===gl.ACTIVE_ATTRIBUTES)return program.attributes.length;return true;},
    getProgramInfoLog(){return '';},
    getActiveUniform(program,i){return {...program.reflectedUniforms[i]};},
    getUniformLocation(program,name){return {program,name};},
    getActiveAttrib(program,i){return {...program.attributes[i]};},
    getAttribLocation(program,name){let location=0;for(const a of program.attributes){if(a.name===name)return location;location+=a.type===35676?4:a.type===35675?3:a.type===35674?2:1;}return -1;},
    useProgram(program){currentProgram=program;}, deleteProgram(){}, deleteShader(){},
    frontFace(value){frontFace=value;},
  };
  function uniform(location,value){location.program.uniforms[location.name]=clone(value);}
  for(const n of ['uniform1f','uniform1i','uniform1fv','uniform2fv','uniform3fv','uniform4fv','uniform1iv','uniform2iv','uniform3iv','uniform4iv'])gl[n]=(location,value)=>uniform(location,value);
  for(const n of ['uniformMatrix2fv','uniformMatrix3fv','uniformMatrix4fv'])gl[n]=(location,transpose,value)=>uniform(location,value);
  function draw(kind,mode,count,instances,start=0,type=null){
    const attributes={};
    for(const a of currentProgram.attributes){const loc=gl.getAttribLocation(currentProgram,a.name);const p=currentVAO.pointers.get(loc);if(p)attributes[a.name]={...p,buffer:p.buffer.id,data:[...p.buffer.data]};}
    draws.push({kind,mode,count,instances,start,type,attributes,uniforms:structuredClone(currentProgram.uniforms),frontFace,index:clone(buffers.get(gl.ELEMENT_ARRAY_BUFFER)?.data)});
  }
  gl.drawArrays=(mode,start,count)=>draw('arrays',mode,count,1,start);
  gl.drawElements=(mode,count,type,offset)=>draw('elements',mode,count,1,offset,type);
  gl.drawArraysInstanced=(mode,start,count,instances)=>draw('arrays-instanced',mode,count,instances,start);
  gl.drawElementsInstanced=(mode,count,type,offset,instances)=>draw('elements-instanced',mode,count,instances,offset,type);
  for(const n of ['viewport','scissor','enable','disable','clear','depthMask','depthFunc','cullFace','blendFunc','blendFuncSeparate','blendEquation','blendEquationSeparate','stencilMask','stencilFunc','stencilOp','activeTexture','bindFramebuffer','drawBuffers'])gl[n]=(...args)=>calls.push({name:n,args});
  gl.canvas.getContext=()=>gl;
  return gl;
}
