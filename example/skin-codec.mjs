// Example: shared low-rank skin palette codec.
//
// Trains a SkinPaletteCodec on reference poses of the fixture rig, enables
// compression on the mesh and really submits several frames through the
// renderer. Frames inside the trained subspace are drawn with a few
// coefficients, a frame outside of it falls back to the full palette.
// Writes <output-dir>/codec.json:
//   { frames: [{ rank, fallback, positions: [x, y, z, ...] }] }
// positions are the CPU side linear blend skinning of the exact palette
// that was uploaded for the frame (reconstructed or full), in world units.
//
// Usage: node example/skin-codec.mjs <output-dir>

import fs from 'node:fs';
import path from 'node:path';
import { rig } from '../task_support/fixture.mjs';
import SkinPaletteCodec from '../src/SkinPaletteCodec.js';

const outDir = process.argv[2];
if (!outDir) {
    console.error('usage: node example/skin-codec.mjs <output-dir>');
    process.exit(1);
}
fs.mkdirSync(outDir, { recursive: true });

const r = rig();

// Reference poses: bone b translated along x. A one dimensional family, so
// the codec trains to a single basis palette.
const trainingPoses = [];
for (const x of [0, 1, 2]) {
    r.bones[1].position.set(x, 0, 0);
    r.prepare();
    trainingPoses.push(r.palette());
}
const codec = new SkinPaletteCodec(r.mesh, trainingPoses, 4);
r.mesh.setSkinCompression(codec, 1e-3);

// CPU linear blend skinning with the legacy four weight rule, applied to
// the palette that was actually uploaded for the frame.
function skinnedPositions(palette) {
    const geometry = r.geometry;
    const positions = geometry.attributes.position.value;
    const joints = geometry.attributes.joint.value;
    const weights = geometry.attributes.weight.value;
    const out = [];
    for (let v = 0; v < geometry.vertexCount; v++) {
        const x = positions[v * 3];
        const y = positions[v * 3 + 1];
        const z = positions[v * 3 + 2];
        const slots = [[joints[v * 4], weights[v * 3]]];
        if (weights[v * 3 + 1] > 1e-4) slots.push([joints[v * 4 + 1], weights[v * 3 + 1]]);
        if (weights[v * 3 + 2] > 1e-4) slots.push([joints[v * 4 + 2], weights[v * 3 + 2]]);
        const w3 = 1 - weights[v * 3] - weights[v * 3 + 1] - weights[v * 3 + 2];
        if (w3 > 1e-4) slots.push([joints[v * 4 + 3], w3]);
        let ox = 0;
        let oy = 0;
        let oz = 0;
        for (const [j, w] of slots) {
            const o = j * 16;
            ox += w * (palette[o] * x + palette[o + 4] * y + palette[o + 8] * z + palette[o + 12]);
            oy += w * (palette[o + 1] * x + palette[o + 5] * y + palette[o + 9] * z + palette[o + 13]);
            oz += w * (palette[o + 2] * x + palette[o + 6] * y + palette[o + 10] * z + palette[o + 14]);
        }
        out.push(ox, oy, oz);
    }
    return out;
}

const frames = [];
const framePoses = [
    [0.5, 0, 0], // inside the trained subspace: compressed
    [1.5, 0, 0], // inside: compressed
    [0, 2, 0],   // outside the subspace: full palette fallback
    [2.5, 0, 0]  // inside: compressed
];
for (const [x, y, z] of framePoses) {
    r.bones[1].position.set(x, y, z);
    r.prepare();
    // Really submit the frame through the renderer.
    r.renderer.render(r.scene, r.camera, true);
    const state = r.mesh.skinCompressionState;
    frames.push({
        rank: state.rank,
        fallback: state.fallback,
        positions: skinnedPositions(state.palette)
    });
}

fs.writeFileSync(path.join(outDir, 'codec.json'), JSON.stringify({ frames }));
console.log('SKIN_CODEC_EXAMPLE_OK frames=' + frames.length
    + ' compressed=' + frames.filter(f => !f.fallback).length
    + ' fallback=' + frames.filter(f => f.fallback).length);
