// Local clipping example driven entirely through the real Renderer /
// Program / Mesh / Geometry stack against the recording device.
//
// Usage: node examples/clipping.mjs <output.json>
//
// One batch of repeated components is rendered with camera A, then camera B,
// then A again, and finally after a clip-group edit. Every frame records the
// actual draw calls the device received, the instance matrices that were
// uploaded, and the sliced per-vertex attributes (positions, UVs, normals,
// colors and the per-vertex carried instance matrix / lightmap vector).

import { writeFileSync } from 'node:fs';
import { createDevice } from '../task_support/fixture.mjs';
import { Renderer } from '../src/core/Renderer.js';
import { Geometry } from '../src/core/Geometry.js';
import { Program } from '../src/core/Program.js';
import { Transform } from '../src/core/Transform.js';
import { Camera } from '../src/core/Camera.js';
import { Mat4 } from '../src/math/Mat4.js';
import { InstancedMesh } from '../src/extras/InstancedMesh.js';

const outputPath = process.argv[2];
if (!outputPath) throw new Error('usage: node examples/clipping.mjs <output.json>');

const gl = createDevice();
const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64, autoClear: false });

// Four repeated components in one instanced mesh.
const placements = [
    { x: -6, z: -5 },
    { x: -2, z: -5 },
    { x: 2, z: -5 },
    { x: 6, z: -5 },
];
const instanceData = new Float32Array(placements.length * 16);
placements.forEach((p, i) => {
    const m = new Mat4();
    m[12] = p.x;
    m[14] = p.z;
    m.toArray(instanceData, i * 16);
});

// Two CCW triangles (six non-indexed vertices) in geometry-local space.
const geometry = new Geometry(gl, {
    position: {
        size: 3,
        data: new Float32Array([-2, -1, 0, 2, -1, 0, 2, 1, 0, -2, -1, 0, 2, 1, 0, -2, 1, 0]),
    },
    normal: {
        size: 3,
        data: new Float32Array([0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0]),
    },
    uv: { size: 2, data: new Float32Array([0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1]) },
    color: {
        size: 4,
        data: new Float32Array([1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 1]),
    },
    instanceMatrix: { size: 16, instanced: 1, data: instanceData },
    lightmapScaleOffset: {
        size: 4,
        instanced: 1,
        data: new Float32Array(placements.flatMap((_, i) => [i + 0.1, i + 0.2, i + 0.3, i + 0.4])),
    },
});

const vertex = `attribute vec3 position; attribute vec3 normal; attribute vec2 uv; attribute vec4 color;
attribute mat4 instanceMatrix; attribute vec4 lightmapScaleOffset;
uniform mat4 projectionMatrix; uniform mat4 viewMatrix;
varying vec2 vUv; varying vec3 vNormal; varying vec4 vColor;
void main(){
  vUv = uv; vNormal = normal; vColor = color;
  gl_Position = projectionMatrix * viewMatrix * instanceMatrix * vec4(position, 1.0);
}`;
const fragment = `precision highp float; varying vec2 vUv; varying vec3 vNormal; varying vec4 vColor;
void main(){ gl_FragColor = vColor; }`;
const program = new Program(gl, { vertex, fragment, cullFace: false });

const scene = new Transform();
const mesh = new InstancedMesh(gl, { geometry, program });
mesh.setParent(scene);

const cameraA = new Camera(gl, { left: -10, right: 10, bottom: -10, top: 10, near: 0.1, far: 50 });
// Camera B only covers the positive-x half of the scene.
const cameraB = new Camera(gl, { left: 0, right: 12, bottom: -10, top: 10, near: 0.1, far: 50 });

mesh.addFrustumCull();

// The clip group owns instance 1. The group starts at the origin, so the
// instance keeps its authored world placement. Its plane keeps world
// x >= -2 (the centre line of instance 1 which sits at x = -2), cutting that
// component in half while the other instances stay whole in the batch.
const clipGroup = new Transform();
clipGroup.setParent(scene);
clipGroup.clipPlanes = [[1, 0, 0, 2]];
mesh.instanceTransforms[1].setParent(clipGroup);
mesh.enableClipping();

function recordFrame(frame, label, camera) {
    const drawMarker = gl.draws.length;
    const uploadMarker = gl.uploads.length;
    renderer.render({ scene, camera, sort: false });

    const draws = gl.draws.slice(drawMarker).map((d) => ({
        kind: d.kind,
        mode: d.mode,
        count: d.count,
        instances: d.instances,
        start: d.start,
        indexType: d.type,
        attributes: Object.fromEntries(
            Object.entries(d.attributes).map(([name, attr]) => [
                name,
                {
                    buffer: attr.buffer,
                    size: attr.size,
                    divisor: attr.divisor,
                    data: Array.from(attr.data),
                },
            ])
        ),
        index: d.index ? Array.from(d.index) : null,
    }));

    return {
        frame,
        camera: label,
        draws,
        uploads: gl.uploads.slice(uploadMarker).map((u) => ({ buffer: u.buffer, offset: u.offset ?? 0, data: Array.from(u.data) })),
        submission: JSON.parse(JSON.stringify(mesh.lastClipSubmission)),
    };
}

const frames = [
    recordFrame(0, 'A', cameraA),
    recordFrame(1, 'B', cameraB),
    recordFrame(2, 'A', cameraA),
];

// One clip-group edit: change the plane constant from d=2 to d=1. The
// instance does not move, but the kept boundary shifts from geometry-local
// x >= 0 (world x >= -2) to x >= 1 (world x >= -1), shrinking the surviving
// slice. Re-rendered with camera A; the output follows the new plane rather
// than the previous frame's cached slice.
clipGroup.clipPlanes = [[1, 0, 0, 1]];
frames.push(recordFrame(3, 'A', cameraA));

writeFileSync(outputPath, JSON.stringify({ frames }, null, 2));
console.log(`CLIPPING_EXAMPLE wrote ${frames.length} frames to ${outputPath}`);
