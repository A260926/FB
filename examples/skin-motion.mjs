// Renders a small skinned character through the real WebGL path and writes the
// per-view motion output recorded from the Program's uniform uploads.
//
// Usage: node examples/skin-motion.mjs <output-directory>
//
// Output: <output-directory>/motion.json with
//   { frames: [ { id, views: [ { motion: [x, y, ...] } ] } ] }

import fs from 'node:fs';
import path from 'node:path';

import { device } from '../task_support/fixture.mjs';
import { Renderer } from '../src/core/Renderer.js';
import { Transform } from '../src/core/Transform.js';
import { Camera } from '../src/core/Camera.js';
import { Program } from '../src/core/Program.js';
import { Geometry } from '../src/core/Geometry.js';
import { GLTFSkin } from '../src/extras/GLTFSkin.js';
import { Mat4 } from '../src/math/Mat4.js';
import { skinMotionVertex } from '../src/extras/SkinMotion.js';

const outputDirectory = process.argv[2];
if (!outputDirectory) throw new Error('usage: node examples/skin-motion.mjs <output-directory>');

// The recording device only logs calls. All matrix and skinning maths runs in
// the real Renderer/Camera/Transform/GLTFSkin/Program/Texture code paths.
const gl = device();
const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64 });

const scene = new Transform();

// A two-joint chain: a shoulder that swings and an elbow that bends.
const shoulder = new Transform();
shoulder.setParent(scene);
shoulder.bindInverse = new Mat4();
const elbow = new Transform();
elbow.setParent(shoulder);
elbow.position.x = 1;
elbow.bindInverse = new Mat4().translate([-1, 0, 0]);

const vertexPositions = [0, 0, 0, 1, 0, 0, 2, 0, 0, 2, 1, 0];
const vertexBones = [0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0];
const vertexCount = vertexPositions.length / 3;

const geometry = new Geometry(gl, {
    position: { size: 3, data: new Float32Array(vertexPositions) },
    skinIndex: { size: 4, data: new Float32Array(vertexBones) },
    skinWeight: { size: 4, data: new Float32Array([1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]) },
});

const program = new Program(gl, {
    vertex: skinMotionVertex,
    fragment: /* glsl */ `
        precision highp float;
        varying vec2 vMotion;
        void main() { gl_FragColor = vec4(vMotion * 0.5 + 0.5, 0.0, 1.0); }
    `,
});

const skin = new GLTFSkin(gl, { skeleton: { joints: [shoulder, elbow] }, geometry, program });
skin.setParent(scene);
skin.setMotionHistory(true);

const mainCamera = new Camera(gl);
mainCamera.position.set(0, 0, 6);

const secondCamera = new Camera(gl);
secondCamera.position.set(0, 2, 6);
secondCamera.lookAt([0, 0, 0]);

const cameras = [
    { name: 'main', camera: mainCamera },
    { name: 'second', camera: secondCamera },
];

function applyMatrix(m, v) {
    const [x, y, z, w] = v;
    return [
        m[0] * x + m[4] * y + m[8] * z + m[12] * w,
        m[1] * x + m[5] * y + m[9] * z + m[13] * w,
        m[2] * x + m[6] * y + m[10] * z + m[14] * w,
        m[3] * x + m[7] * y + m[11] * z + m[15] * w,
    ];
}

// Evaluate the same maths skinMotionVertex performs over the palettes and
// matrices the Program actually uploaded for this draw.
function skinWorld(pixels, bone, position) {
    const base = bone * 16;
    const local = [position[0], position[1], position[2], 1];
    const out = [0, 0, 0, 0];
    for (let c = 0; c < 4; c++) {
        for (let r = 0; r < 4; r++) out[r] += pixels[base + c * 4 + r] * local[c];
    }
    return out;
}

function sampleMotion(uniforms, textures) {
    const currentPixels = textures.find((texture) => texture.unit === uniforms.boneTexture)?.pixels;
    const previousPixels = textures.find((texture) => texture.unit === uniforms.previousBoneTexture)?.pixels;
    if (!currentPixels || !previousPixels) return [];
    const valid = uniforms.motionHistoryValid === true;
    const currentMatrix = uniforms.motionViewProjectionMatrix;
    const previousMatrix = uniforms.previousMotionViewProjectionMatrix;
    const motion = [];
    for (let v = 0; v < vertexCount; v++) {
        const bone = vertexBones[v * 4];
        const position = [vertexPositions[v * 3], vertexPositions[v * 3 + 1], vertexPositions[v * 3 + 2]];
        const currentClip = applyMatrix(currentMatrix, skinWorld(currentPixels, bone, position));
        const previousClip = applyMatrix(previousMatrix, skinWorld(previousPixels, bone, position));
        const currentNDC = [currentClip[0] / currentClip[3], currentClip[1] / currentClip[3]];
        const previousNDC = [previousClip[0] / previousClip[3], previousClip[1] / previousClip[3]];
        if (valid) motion.push(currentNDC[0] - previousNDC[0], currentNDC[1] - previousNDC[1]);
        else motion.push(0, 0);
    }
    return motion;
}

const frames = [];
const motionIds = [0, 1, 2, 3];

for (const id of motionIds) {
    // Animate the rig between frames. The first frame is the bind pose.
    const phase = id * 0.35;
    shoulder.position.x = Math.sin(phase) * 0.5;
    shoulder.rotation.z = Math.sin(phase) * 0.6;
    elbow.rotation.z = Math.cos(phase) * 0.8;

    renderer.beginMotionFrame(id);

    const views = [];
    for (const { camera } of cameras) {
        renderer.render({ scene, camera, frustumCull: false, sort: false, clear: false });
        const draw = gl.draws[gl.draws.length - 1];
        if (!draw) throw new Error(`no draw recorded for frame ${id}`);
        const motion = sampleMotion(draw.uniforms, draw.textures);
        if (!motion.length) throw new Error(`empty motion output for frame ${id}`);
        views.push({ motion });
    }

    frames.push({ id, views });
}

fs.mkdirSync(outputDirectory, { recursive: true });
fs.writeFileSync(path.join(outputDirectory, 'motion.json'), JSON.stringify({ frames }, null, 2));
console.log(`SKIN_MOTION_EXAMPLE_OK frames=${frames.length} views=${frames[0].views.length}`);
