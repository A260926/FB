// Headless GL stand-in. It records every buffer upload and draw call so a
// Node script can inspect what a shader would read, without a real WebGL
// context. Only the surface touched by clay.Renderer is implemented.
export function createMockGL() {

    const logs = {
        bufferData: [],
        drawArrays: [],
        drawElements: [],
        instancedDraws: [],
        divisors: [],
        attribLocations: []
    };

    let bufferSeq = 0;
    let shaderSeq = 0;
    let programSeq = 0;
    let locationSeq = 0;

    const buffers = new Map();
    const symbolLocations = new Map();

    const gl = {
        // Constants
        ARRAY_BUFFER: 0x8892,
        ELEMENT_ARRAY_BUFFER: 0x8893,
        STATIC_DRAW: 0x8894,
        DYNAMIC_DRAW: 0x88E8,
        FLOAT: 0x1406,
        UNSIGNED_SHORT: 0x1403,
        UNSIGNED_INT: 0x1405,
        TRIANGLES: 0x0004,
        VERTEX_SHADER: 0x8B31,
        FRAGMENT_SHADER: 0x8B30,
        COMPILE_STATUS: 0x8B81,
        LINK_STATUS: 0x8B82,
        TEXTURE0: 0x84C0,
        CULL_FACE: 0x0B44,
        DEPTH_TEST: 0x0B71,
        BLEND: 0x0BE2,
        MAX_TEXTURE_SIZE: 0x0D33,
        MAX_CUBE_MAP_TEXTURE_SIZE: 0x851C,

        __boundArrayBuffer: null,
        __boundElementBuffer: null,

        createBuffer() {
            const buffer = { __id: ++bufferSeq, data: null, usage: null };
            buffers.set(buffer.__id, buffer);
            return buffer;
        },
        deleteBuffer(buffer) {
            if (buffer) {
                buffers.delete(buffer.__id);
            }
        },
        bindBuffer(target, buffer) {
            if (target === gl.ARRAY_BUFFER) {
                gl.__boundArrayBuffer = buffer;
            }
            else if (target === gl.ELEMENT_ARRAY_BUFFER) {
                gl.__boundElementBuffer = buffer;
            }
        },
        bufferData(target, data, usage) {
            const buffer = target === gl.ARRAY_BUFFER
                ? gl.__boundArrayBuffer
                : gl.__boundElementBuffer;
            const copy = data == null ? null : Array.from(data);
            if (buffer) {
                buffer.data = copy;
                buffer.usage = usage;
            }
            logs.bufferData.push({
                target,
                bufferId: buffer ? buffer.__id : null,
                usage,
                data: copy
            });
        },

        createShader() {
            return { __id: ++shaderSeq };
        },
        shaderSource() {},
        compileShader() {},
        getShaderParameter() {
            return true;
        },
        getShaderInfoLog() {
            return '';
        },
        createProgram() {
            return { __id: ++programSeq };
        },
        attachShader() {},
        bindAttribLocation() {},
        linkProgram() {},
        getProgramParameter() {
            return true;
        },
        getProgramInfoLog() {
            return '';
        },
        deleteShader() {},
        getUniformLocation(program, symbol) {
            return { programId: program.__id, symbol };
        },
        getAttribLocation(program, symbol) {
            if (!symbolLocations.has(symbol)) {
                symbolLocations.set(symbol, locationSeq++);
                logs.attribLocations.push({ symbol, location: locationSeq - 1 });
            }
            return symbolLocations.get(symbol);
        },

        useProgram() {},
        enableVertexAttribArray() {},
        disableVertexAttribArray() {},
        vertexAttribPointer() {},
        enable() {},
        disable() {},
        cullFace() {},
        frontFace() {},
        depthMask() {},
        depthFunc() {},
        blendEquationSeparate() {},
        blendFuncSeparate() {},
        viewport() {},
        activeTexture() {},
        bindTexture() {},
        texImage2D() {},

        uniform1i() {},
        uniform1f() {},
        uniform1fv() {},
        uniform2f() {},
        uniform3f() {},
        uniform4f() {},
        uniformMatrix4fv() {},

        drawArrays(mode, first, vertexCount) {
            logs.drawArrays.push({ mode, first, vertexCount });
        },
        drawElements(mode, count, type, offset) {
            logs.drawElements.push({ mode, count, type, offset });
        },

        getParameter() {
            return 4096;
        },
        getExtension(name) {
            return name === 'ANGLE_instanced_arrays' ? instancedExt : null;
        }
    };

    const instancedExt = {
        vertexAttribDivisorANGLE(location, divisor) {
            logs.divisors.push({ location, divisor });
        },
        drawArraysInstancedANGLE(mode, first, vertexCount, instanceCount) {
            logs.instancedDraws.push({
                kind: 'drawArraysInstancedANGLE',
                mode, first, vertexCount, instanceCount
            });
        },
        drawElementsInstancedANGLE(mode, count, type, offset, instanceCount) {
            logs.instancedDraws.push({
                kind: 'drawElementsInstancedANGLE',
                mode, count, type, offset, instanceCount
            });
        }
    };

    return { gl, logs, buffers, instancedExt };
}
