import assert from 'node:assert/strict';
import Node from '../src/Node.js';
import Mesh from '../src/Mesh.js';
import InstancedMesh from '../src/InstancedMesh.js';
import GeometryBase from '../src/GeometryBase.js';
import Shader from '../src/Shader.js';
import Material from '../src/Material.js';
import Renderer from '../src/Renderer.js';
import ProgramManager from '../src/gpu/ProgramManager.js';
import { createMockGL } from './mock-gl.mjs';

// ---------------------------------------------------------------------------
// A Renderer instance without a canvas/WebGL: Object.create skips the
// constructor that asks the DOM for a context. Everything else is the real
// Renderer prototype driving the recording GL object.
// ---------------------------------------------------------------------------
function createHeadlessRenderer(gl) {
    const renderer = Object.create(Renderer.prototype);
    renderer.__uid__ = 'mock-renderer';
    renderer.gl = gl;
    renderer._glinfo = {
        getExtension: (name) => gl.getExtension(name),
        getParameter: (name) => gl.getParameter(name)
    };
    renderer._programMgr = new ProgramManager(renderer);
    renderer._placeholderTexture = {
        __slot: -1,
        bind() {},
        unbind() {},
        isRenderable: () => true
    };
    renderer.viewport = { x: 0, y: 0, width: 64, height: 64, devicePixelRatio: 1 };
    renderer.devicePixelRatio = 1;
    renderer._width = 64;
    renderer._height = 64;
    renderer.__currentFrameBuffer = null;
    renderer.maxJointNumber = 20;
    renderer.logDepthBuffer = false;
    renderer._sceneRendering = null;
    return renderer;
}

const vertexShader = `
attribute vec3 position: POSITION;
attribute vec4 instanceMat1;
attribute vec4 instanceMat2;
attribute vec4 instanceMat3;
attribute float group;
void main() {
    gl_Position = vec4(position, 1.0);
}
`;
const fragmentShader = `
void main() {
    gl_FragColor = vec4(1.0);
}
`;

function createTriangleGeometry() {
    const geometry = new GeometryBase();
    geometry.createAttribute('position', 'float', 3);
    geometry.attributes.position.fromArray([
        [0.0, 0.0, 0.0],
        [1.0, 0.0, 0.0],
        [0.0, 1.0, 0.0]
    ]);
    return geometry;
}

function createInstancedMesh(geometry, material, count, startX) {
    const mesh = new InstancedMesh();
    mesh.geometry = geometry;
    mesh.material = material;
    mesh.frustumCulling = false;
    // One material property shared by every two instances (divisor = 2):
    // source instance i reads value[floor(i / 2)].
    mesh.createInstancedAttribute('group', 'float', 1, 2);
    for (let i = 0; i < count; i++) {
        const node = new Node();
        node.position.set(startX + i, 0, 0);
        node.update(true);
        mesh.instances.push({ node });
    }
    return mesh;
}

// Latest upload of each instanced-attribute buffer inside the current window.
// Read the per-context cache directly: calling getInstancedAttributesBuffers
// after the pass ended would reset the submission and trigger new uploads.
function collectUploads(mesh, renderer, logs) {
    const cache = mesh._cache;
    cache.use(renderer.__uid__);
    const bufferObjs = cache.get('buffers') || [];
    const idToSymbol = new Map();
    for (const b of bufferObjs) {
        idToSymbol.set(b.buffer.__id, { symbol: b.symbol, divisor: b.divisor });
    }
    const uploads = new Map();
    for (const ev of logs.bufferData) {
        if (idToSymbol.has(ev.bufferId)) {
            uploads.set(idToSymbol.get(ev.bufferId).symbol, ev.data);
        }
    }
    return { idToSymbol, uploads };
}

function printPass(title, mesh, renderer, logs) {
    console.log(`--- ${title} ---`);

    const sourceIndices = mesh.getSubmittedSourceIndices(renderer);
    console.log('submitted index -> source index:', sourceIndices === null ? null : sourceIndices);

    const draw = logs.instancedDraws.at(-1);
    if (draw) {
        console.log(
            `draw: ${draw.kind}(mode=${draw.mode}, first=${draw.first}, ` +
            `vertexCount=${draw.vertexCount}, instanceCount=${draw.instanceCount})`
        );
    }
    else {
        console.log('draw: <no instanced draw emitted>');
    }

    // The renderer resets every divisor back to 0 after the draw, so the
    // divisor actually used during the draw is the one stored on the buffer
    // object in _bindInstancedAttributes, not the last GL call.
    const { idToSymbol, uploads } = collectUploads(mesh, renderer, logs);

    const divisorBySymbol = {};
    for (const info of idToSymbol.values()) {
        divisorBySymbol[info.symbol] = info.divisor;
    }

    const mat1 = uploads.get('instanceMat1');
    const group = uploads.get('group');

    if (mat1 && sourceIndices && sourceIndices.length) {
        console.log('slot | source | node.x (instanceMat1[3]) | group read | group divisor bound');
        sourceIndices.forEach((src, slot) => {
            console.log(
                `  ${slot}  |   ${src}    |          ${mat1[slot * 4 + 3]}            ` +
                `|    ${group[slot]}     | ${divisorBySymbol.group}`
            );
        });
    }

    for (const [symbol, data] of uploads) {
        console.log(`uploaded ${symbol} (divisor bound=${divisorBySymbol[symbol]}):`, data);
    }
    console.log('');
    return { draw, sourceIndices, divisorBySymbol, uploads };
}

// ---------------------------------------------------------------------------
const { gl, logs } = createMockGL();
const renderer = createHeadlessRenderer(gl);

const shader = new Shader(vertexShader, fragmentShader);
const material = new Material({ shader });
const geometry = createTriangleGeometry();

// Five source instances, nodes placed at x = 1..5. Group property has
// ceil(5 / 2) = 3 values because of divisor 2.
const mesh = createInstancedMesh(geometry, material, 5, 1);
mesh.instancedAttributes.group.value = new Float32Array([110, 220, 330]);
mesh.update(true);

// Selections deliberately cross the original two-instance property groups.
const mainFilter = (_instance, sourceIndex) => [0, 2, 4].includes(sourceIndex);
const maskFilter = (_instance, sourceIndex) => [1, 3].includes(sourceIndex);

console.log('================ Frame 1 ================');
logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null, { instanceFilter: mainFilter });
const frame1Main = printPass('main view pass', mesh, renderer, logs);
assert.deepEqual(frame1Main.sourceIndices, [0, 2, 4]);
assert.equal(frame1Main.draw.instanceCount, 3);
assert.deepEqual(Array.from(frame1Main.uploads.get('group')), [110, 220, 330]);
assert.deepEqual(
    frame1Main.uploads.get('instanceMat1').filter((_, i) => i % 4 === 3),
    [1, 3, 5]
);
// Divisor-2 property is baked per submitted instance and fetched per instance.
assert.equal(frame1Main.divisorBySymbol.group, 1);

logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null, { instanceFilter: maskFilter });
const frame1Mask = printPass('shadow mask pass', mesh, renderer, logs);
assert.deepEqual(frame1Mask.sourceIndices, [1, 3]);
assert.equal(frame1Mask.draw.instanceCount, 2);
assert.deepEqual(Array.from(frame1Mask.uploads.get('group')), [110, 220]);
assert.deepEqual(
    frame1Mask.uploads.get('instanceMat1').filter((_, i) => i % 4 === 3),
    [2, 4]
);
assert.equal(frame1Mask.divisorBySymbol.group, 1);

// The buggy "shrink the array then upload" approach: surviving slots are
// compacted to [0,1] but divisor stays 2, so the second survivor re-reads
// the first group's property instead of its own source group.
const sourceGroupValues = [110, 220, 330];
const naiveCompacted = frame1Mask.sourceIndices.map(
    (_src, slot) => sourceGroupValues[Math.floor(slot / 2)]
);
console.log('naive compaction keeping divisor 2 would read group:', naiveCompacted);
console.log('source-index based repacking actually reads group:  ',
    Array.from(frame1Mask.uploads.get('group')));
assert.deepEqual(naiveCompacted, [110, 110]);
assert.deepEqual(Array.from(frame1Mask.uploads.get('group')), [110, 220]);

// The ended pass must leave no inherited selection on the mesh.
assert.equal(mesh.getInstanceCount(), 5);
assert.equal(mesh.getSubmittedSourceIndices(), null);

console.log('================ Frame 2 ================');
// Mutate a SOURCE material property, then swap pass order.
mesh.instancedAttributes.group.value = new Float32Array([111, 222, 333]);
mesh.update(true);

logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null, { instanceFilter: maskFilter });
const frame2Mask = printPass('shadow mask pass (first this frame)', mesh, renderer, logs);
assert.deepEqual(frame2Mask.sourceIndices, [1, 3]);
assert.deepEqual(Array.from(frame2Mask.uploads.get('group')), [111, 222]);

logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null, { instanceFilter: mainFilter });
const frame2Main = printPass('main view pass (second this frame)', mesh, renderer, logs);
assert.deepEqual(frame2Main.sourceIndices, [0, 2, 4]);
assert.deepEqual(Array.from(frame2Main.uploads.get('group')), [111, 222, 333]);
assert.deepEqual(
    frame2Main.uploads.get('instanceMat1').filter((_, i) => i % 4 === 3),
    [1, 3, 5]
);

console.log('================ Edge cases ================');

// Empty selection: no instanced draw at all.
logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null, { instanceFilter: () => false });
const emptyIndices = mesh.getSubmittedSourceIndices(renderer);
assert.deepEqual(emptyIndices, []);
assert.equal(logs.instancedDraws.length, 0);
console.log('empty selection -> mapping', emptyIndices, '| instanced draws:', logs.instancedDraws.length);

// Unfiltered flow: full source set, original divisor 2 is preserved.
logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
renderer.renderPass([mesh], null);
const unfiltered = printPass('unfiltered pass', mesh, renderer, logs);
assert.equal(unfiltered.draw.instanceCount, 5);
assert.equal(unfiltered.divisorBySymbol.group, 2);
assert.deepEqual(Array.from(unfiltered.uploads.get('group')), [111, 222, 333]);
assert.equal(mesh.getInstanceCount(), 5);

// Two survivors of the same source group must still share one property:
// sources 2 and 3 both belong to group floor(i/2) = 1.
logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
renderer.renderPass([mesh], null, {
    instanceFilter: (_instance, sourceIndex) => [2, 3].includes(sourceIndex)
});
const sameGroup = collectUploads(mesh, renderer, logs);
assert.deepEqual(Array.from(sameGroup.uploads.get('group')), [222, 222]);
console.log('sources [2,3] (one shared divisor-2 group) read group:',
    Array.from(sameGroup.uploads.get('group')));

// Shared geometry and a plain scene node in the same filtered pass.
const mesh2 = createInstancedMesh(geometry, material, 2, 10);
mesh2.instancedAttributes.group.value = new Float32Array([990]);
mesh2.update(true);
const plainMesh = new Mesh();
plainMesh.geometry = geometry;
plainMesh.material = material;

logs.bufferData.length = 0;
logs.instancedDraws.length = 0;
logs.divisors.length = 0;
logs.drawArrays.length = 0;
renderer.renderPass([mesh, plainMesh, mesh2], null, { instanceFilter: mainFilter });
const shared = collectUploads(mesh2, renderer, logs);
const mesh2Draw = logs.instancedDraws.find((d) => d.instanceCount === 1);
assert.ok(mesh2Draw, 'second instanced mesh sharing the geometry still draws');
assert.equal(logs.instancedDraws.length, 2);
assert.equal(logs.drawArrays.length, 1, 'plain mesh draws a normal, non-instanced call');
assert.deepEqual(mesh2.getSubmittedSourceIndices(renderer), [0]);
assert.deepEqual(Array.from(shared.uploads.get('group')), [990]);
console.log('shared geometry pass -> instanced draws:', logs.instancedDraws.length,
    '| plain mesh drawArrays calls:', logs.drawArrays.length);
console.log('mesh2 submitted mapping:', mesh2.getSubmittedSourceIndices(renderer),
    '| packed group:', Array.from(shared.uploads.get('group')));

console.log('\nALL CHECKS PASSED');
