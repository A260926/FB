import assert from 'node:assert/strict';

import { device } from '../task_support/fixture.mjs';
import { Renderer } from '../src/core/Renderer.js';
import { Transform } from '../src/core/Transform.js';
import { Camera } from '../src/core/Camera.js';
import { Program } from '../src/core/Program.js';
import { Geometry } from '../src/core/Geometry.js';
import { GLTFSkin } from '../src/extras/GLTFSkin.js';
import { skinMotionVertex } from '../src/extras/SkinMotion.js';

const FRAGMENT = /* glsl */ `precision highp float; void main() { gl_FragColor = vec4(1.0); }`;

// ---------------------------------------------------------------------------
// Independent scalar math. Deliberately does not use the library's Mat4 code.
// Matrices are column-major: m[column * 4 + row].
// ---------------------------------------------------------------------------

function multiply(a, b) {
    const out = new Array(16).fill(0);
    for (let c = 0; c < 4; c++) {
        for (let r = 0; r < 4; r++) {
            let sum = 0;
            for (let k = 0; k < 4; k++) sum += a[k * 4 + r] * b[c * 4 + k];
            out[c * 4 + r] = sum;
        }
    }
    return out;
}

function transformPoint(m, v) {
    const [x, y, z, w] = v;
    return [
        m[0] * x + m[4] * y + m[8] * z + m[12] * w,
        m[1] * x + m[5] * y + m[9] * z + m[13] * w,
        m[2] * x + m[6] * y + m[10] * z + m[14] * w,
        m[3] * x + m[7] * y + m[11] * z + m[15] * w,
    ];
}

function translation(x, y, z) {
    return [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1];
}

function perspective(fovDegrees, aspect, near, far) {
    const f = 1 / Math.tan((fovDegrees * Math.PI) / 180 / 2);
    return [f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, (2 * far * near) / (near - far), 0];
}

function expectedViewProjection(gl, { position = [0, 0, 5], fov = 45, aspect = 1, near = 0.1, far = 100 } = {}) {
    const projection = perspective(fov, aspect, near, far);
    const view = translation(-position[0], -position[1], -position[2]);
    return multiply(projection, view);
}

function close(a, b, epsilon = 1e-5) {
    return Math.abs(a - b) <= epsilon;
}

function matrixClose(a, b, epsilon = 1e-5) {
    if (!a || !b || a.length !== b.length) return false;
    for (let i = 0; i < a.length; i++) if (!close(a[i], b[i], epsilon)) return false;
    return true;
}

// Translation-only scalar FK: walk the parent chain and sum local positions.
function scalarWorldOffset(node) {
    let x = 0;
    let y = 0;
    let z = 0;
    let current = node;
    while (current && current.position) {
        x += current.position[0];
        y += current.position[1];
        z += current.position[2];
        current = current.parent;
    }
    return [x, y, z];
}

// Independent palette expectation: world * bindInverse for translation-only rigs.
function expectedPaletteTranslation(joint) {
    const [wx, wy, wz] = scalarWorldOffset(joint);
    // bindInverse was authored as translation(-bindWorld); recover it from the matrix.
    const bind = joint.bindInverse;
    return [wx + bind[12], wy + bind[13], wz + bind[14]];
}

// ---------------------------------------------------------------------------
// Fixture rig helpers. These use the real Renderer/Camera/Transform/Program/
// GLTFSkin/Texture.update/Program uniform upload paths and the recording device.
// ---------------------------------------------------------------------------

function makeWorld() {
    const gl = device();
    const renderer = new Renderer({ canvas: gl.canvas, width: 64, height: 64 });
    const scene = new Transform();
    const camera = new Camera(gl);
    camera.position.z = 5;
    return { gl, renderer, scene, camera };
}

function makeProgram(gl, vertex = skinMotionVertex) {
    return new Program(gl, { vertex, fragment: FRAGMENT });
}

function addSkeleton(scene, bindPoses) {
    const joints = [];
    let parent = scene;
    for (const [bx, by, bz] of bindPoses) {
        const bone = new Transform();
        bone.setParent(parent);
        bone.bindInverse = translation(-bx, -by, -bz);
        joints.push(bone);
        parent = bone;
    }
    return joints;
}

function makeGeometry(gl, positions, boneIndices) {
    const positionData = new Float32Array(positions.flat());
    const indexData = new Float32Array(positions.length * 4);
    const weightData = new Float32Array(positions.length * 4);
    for (let i = 0; i < positions.length; i++) {
        indexData[i * 4] = boneIndices[i];
        weightData[i * 4] = 1;
    }
    return new Geometry(gl, {
        position: { size: 3, data: positionData },
        skinIndex: { size: 4, data: indexData },
        skinWeight: { size: 4, data: weightData },
    });
}

function makeSkin(world, { bindPoses, program, positions, boneIndices, motion = true, name = '' } = {}) {
    const joints = addSkeleton(world.scene, bindPoses);
    const geometry = makeGeometry(world.gl, positions, boneIndices);
    const skin = new GLTFSkin(world.gl, { skeleton: { joints }, geometry, program });
    skin.name = name;
    skin.setParent(world.scene);
    if (motion) skin.setMotionHistory(true);
    return { skin, joints, geometry };
}

function render(world, camera = world.camera, extra = {}) {
    world.renderer.render({
        scene: world.scene,
        camera,
        frustumCull: false,
        sort: false,
        clear: false,
        ...extra,
    });
}

function drawCount(world) {
    return world.gl.draws.length;
}

function lastDraw(world) {
    return world.gl.draws[world.gl.draws.length - 1];
}

function texturePixels(draw, uniformName) {
    const unit = draw.uniforms[uniformName];
    const record = draw.textures.find((texture) => texture.unit === unit);
    assert.ok(record, `no recorded texture for uniform ${uniformName} at unit ${unit}`);
    assert.ok(record.pixels, `texture for ${uniformName} was not uploaded`);
    return record.pixels;
}

function textureRecord(draw, uniformName) {
    const unit = draw.uniforms[uniformName];
    return draw.textures.find((texture) => texture.unit === unit);
}

function paletteTranslation(pixels, jointIndex) {
    const base = jointIndex * 16;
    return [pixels[base + 12], pixels[base + 13], pixels[base + 14]];
}

// Independent scalar LBS over the actually uploaded palettes, mirroring
// skinMotionVertex including the homogeneous divide and signed NDC delta.
function emulateVertex(draw, vertex) {
    const currentPixels = texturePixels(draw, 'boneTexture');
    const previousPixels = texturePixels(draw, 'previousBoneTexture');
    const currentMatrix = draw.uniforms.motionViewProjectionMatrix;
    const previousMatrix = draw.uniforms.previousMotionViewProjectionMatrix;
    assert.ok(Array.isArray(currentMatrix) && currentMatrix.length === 16);
    assert.ok(Array.isArray(previousMatrix) && previousMatrix.length === 16);

    const local = [vertex.position[0], vertex.position[1], vertex.position[2], 1];

    function lbs(pixels) {
        const world = [0, 0, 0, 0];
        for (let k = 0; k < 4; k++) {
            const weight = vertex.weights[k];
            if (!weight) continue;
            const base = vertex.indices[k] * 16;
            const bone = pixels.slice(base, base + 16);
            assert.equal(bone.length, 16);
            const transformed = transformPoint(bone, local);
            for (let j = 0; j < 4; j++) world[j] += weight * transformed[j];
        }
        return world;
    }

    const currentClip = transformPoint(currentMatrix, lbs(currentPixels));
    const previousClip = transformPoint(previousMatrix, lbs(previousPixels));

    const currentNDC = [currentClip[0] / currentClip[3], currentClip[1] / currentClip[3]];
    const previousNDC = [previousClip[0] / previousClip[3], previousClip[1] / previousClip[3]];

    const valid = draw.uniforms.motionHistoryValid === true;
    const motion = valid ? [currentNDC[0] - previousNDC[0], currentNDC[1] - previousNDC[1]] : [0, 0];

    return { currentClip, previousClip, currentNDC, previousNDC, motion, valid };
}

const SINGLE_VERTEX = [{ position: [0, 0, 0], indices: [0, 0, 0, 0], weights: [1, 0, 0, 0] }];

// ---------------------------------------------------------------------------
// frame group: per-frame freezing, contiguity, skips, resets, visibility.
// ---------------------------------------------------------------------------

const frameCases = [
    {
        group: 'frame',
        name: 'three consecutive frames freeze contiguous palettes',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0], [1, 0, 0]],
                boneIndices: [0, 0],
            });

            world.renderer.beginMotionFrame(0);
            render(world);
            let draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === false, 'first frame history is invalid');
            check(draw.uniforms.boneTexture !== draw.uniforms.previousBoneTexture, 'current and previous textures are distinct units');
            check(Array.isArray(paletteTranslation(texturePixels(draw, 'boneTexture'), 0)), 'current palette uploaded');
            check(
                paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0).every((v) => v === 0),
                'first frame previous palette equals current'
            );
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, draw.uniforms.previousMotionViewProjectionMatrix), 'first frame previous camera equals current');

            const firstCurrentTexture = skin.boneTexture;
            const firstPreviousTexture = skin.previousBoneTexture;
            check(firstCurrentTexture !== firstPreviousTexture, 'skin owns an independent previous texture');

            joints[0].position.x = 2;
            world.renderer.beginMotionFrame(1);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'second consecutive frame history is valid');
            let current = paletteTranslation(texturePixels(draw, 'boneTexture'), 0);
            let previous = paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0);
            check(close(current[0], 2) && close(previous[0], 0), 'frame 1 palette is (current=2, previous=0)');
            let expected = expectedPaletteTranslation(joints[0]);
            check(close(current[0], expected[0]) && close(current[1], expected[1]) && close(current[2], expected[2]), 'frame 1 current palette matches scalar FK');
            let emulated = emulateVertex(draw, SINGLE_VERTEX[0]);
            check(emulated.motion[0] > 0, 'bone moving +x produces positive horizontal motion');

            joints[0].position.x = 5;
            world.renderer.beginMotionFrame(2);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'third consecutive frame history is valid');
            current = paletteTranslation(texturePixels(draw, 'boneTexture'), 0);
            previous = paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0);
            check(close(current[0], 5) && close(previous[0], 2), 'frame 2 palette is (current=5, previous=2)');
            expected = expectedPaletteTranslation(joints[0]);
            check(close(current[0], expected[0]), 'frame 2 current palette matches scalar FK');
            emulated = emulateVertex(draw, SINGLE_VERTEX[0]);
            check(emulated.motion[0] > 0, 'frame 2 motion is positive');

            // GPU upload happened for both textures in the last draw.
            check(texturePixels(draw, 'boneTexture')[12] === 5, 'uploaded current bone texture contains frame 2 palette');
            check(texturePixels(draw, 'previousBoneTexture')[12] === 2, 'uploaded previous bone texture contains frame 1 palette');
        },
    },
    {
        group: 'frame',
        name: 'repeated id and same-frame node changes do not rotate the frozen palette',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            world.renderer.beginMotionFrame(0);
            render(world);
            check(paletteTranslation(texturePixels(lastDraw(world), 'boneTexture'), 0)[0] === 0, 'frame 0 freezes palette at 0');

            // Same id, same frame: bones changed between passes, palette must not rotate.
            joints[0].position.x = 9;
            world.renderer.beginMotionFrame(0);
            render(world);
            let draw = lastDraw(world);
            check(paletteTranslation(texturePixels(draw, 'boneTexture'), 0)[0] === 0, 'second pass in same frame keeps the first frozen palette');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 0, 'second pass previous palette stays at the freeze');
            check(draw.uniforms.motionHistoryValid === false, 'repeated frame still has no prior history');

            // Advancing the frame freezes the new pose, while its previous pose is frame 0.
            world.renderer.beginMotionFrame(1);
            render(world);
            draw = lastDraw(world);
            check(paletteTranslation(texturePixels(draw, 'boneTexture'), 0)[0] === 9, 'frame 1 freezes the pose at its first draw');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 0, 'frame 1 previous palette is frozen frame 0');
            check(draw.uniforms.motionHistoryValid === true, 'frame 1 history is contiguous');

            // Change bones again in frame 1 and add a second pass; palette stays at 9.
            joints[0].position.x = 20;
            render(world);
            draw = lastDraw(world);
            check(paletteTranslation(texturePixels(draw, 'boneTexture'), 0)[0] === 9, 'frame 1 later pass keeps frozen palette 9');
            check(draw.uniforms.motionHistoryValid === true, 'frame 1 later pass remains valid');
        },
    },
    {
        group: 'frame',
        name: 'skipped frames, reset, and non-contiguous history collapse previous pose',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints, geometry } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });
            const skeleton = skin.skeleton;

            world.renderer.beginMotionFrame(0);
            render(world);
            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === true, 'frames 0 and 1 are contiguous');

            joints[0].position.x = 3;
            world.renderer.beginMotionFrame(3);
            render(world);
            let draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === false, 'skipping frame 2 invalidates history');
            check(paletteTranslation(texturePixels(draw, 'boneTexture'), 0)[0] === 3, 'skipped frame current palette is 3');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 3, 'skipped frame previous palette equals current');
            check(emulateVertex(draw, SINGLE_VERTEX[0]).motion.every((v) => v === 0), 'skipped frame motion output is zero');

            joints[0].position.x = 4;
            world.renderer.beginMotionFrame(4);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'frame 4 after frame 3 is contiguous');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 3, 'frame 4 previous palette is frame 3');

            // Reset invalidates the current-frame freeze and restarts the sequence.
            check(typeof skin.motionHistory.frame === 'number', 'skin has a frozen frame before reset');
            check(world.renderer.resetMotionHistory() === world.renderer, 'resetMotionHistory returns renderer');
            check(world.renderer.resetMotionHistory() === world.renderer, 'resetMotionHistory is idempotent');
            joints[0].position.x = 10;
            world.renderer.beginMotionFrame(10);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === false, 'frame after reset has no valid history');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 10, 'reset collapses previous pose to current');
            check(emulateVertex(draw, SINGLE_VERTEX[0]).motion.every((v) => v === 0), 'reset motion output is zero');

            joints[0].position.x = 11;
            world.renderer.beginMotionFrame(11);
            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === true, 'sequence restarts contiguously after reset');

            check(joints[0].position.x === 11, 'reset does not modify node transforms');
            check(skin.skeleton === skeleton && skin.geometry === geometry && skin.program === program, 'reset does not replace skeleton, geometry or program');
        },
    },
    {
        group: 'frame',
        name: 'visually culled skin does not advance and reappears with collapsed history',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            world.renderer.beginMotionFrame(0);
            render(world);
            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === true, 'frames 0 and 1 contiguous before culling');
            check(drawCount(world) === 2, 'two draws recorded before culling');

            skin.visible = false;
            joints[0].position.x = 2;
            world.renderer.beginMotionFrame(2);
            render(world);
            joints[0].position.x = 3;
            world.renderer.beginMotionFrame(3);
            render(world);
            check(drawCount(world) === 2, 'hidden skin produces no draws and does not advance history');

            skin.visible = true;
            joints[0].position.x = 4;
            world.renderer.beginMotionFrame(4);
            render(world);
            let draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === false, 'reappearing skin is non-contiguous');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 4, 'reappearing skin previous pose equals current');
            check(emulateVertex(draw, SINGLE_VERTEX[0]).motion.every((v) => v === 0), 'reappearing skin motion is zero');

            joints[0].position.x = 5;
            world.renderer.beginMotionFrame(5);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'skin becomes contiguous again on the next frame');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 4, 'next frame previous pose is the reappearance frame');
        },
    },
    {
        group: 'frame',
        name: 'disable and re-enable collapses the previous pose',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            world.renderer.beginMotionFrame(0);
            render(world);
            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === true, 'enabled sequence is valid');

            check(skin.setMotionHistory(false) === skin, 'setMotionHistory returns the skin');
            check(skin.motionEnabled === false, 'motion disabled');
            check(skin.setMotionHistory(true) === skin, 're-enable returns the skin');
            check(skin.motionEnabled === true, 'motion enabled again');

            joints[0].position.x = 2;
            world.renderer.beginMotionFrame(2);
            render(world);
            let draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === false, 're-enabled skin has no borrowed history');
            check(paletteTranslation(texturePixels(draw, 'previousBoneTexture'), 0)[0] === 2, 're-enabled previous pose equals current');

            joints[0].position.x = 3;
            world.renderer.beginMotionFrame(3);
            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === true, 're-enabled skin becomes contiguous next frame');
        },
    },
    {
        group: 'frame',
        name: 'reparented and rotated bones are captured at freeze time',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[1, 0, 0]],
                boneIndices: [0],
            });
            const bone = joints[0];

            world.renderer.beginMotionFrame(0);
            render(world);
            let draw = lastDraw(world);
            let pixels = texturePixels(draw, 'boneTexture');
            check(close(pixels[12], 0) && close(pixels[13], 0), 'bind frame palette translation is zero');
            check(close(pixels[0], 1) && close(pixels[1], 0), 'bind frame palette is identity rotation');

            // Reparent under an offset transform and rotate the bone 90 degrees.
            const newParent = new Transform();
            newParent.setParent(world.scene);
            newParent.position.x = 3;
            bone.setParent(newParent);
            bone.rotation.z = Math.PI / 2;

            world.renderer.beginMotionFrame(1);
            render(world);
            draw = lastDraw(world);
            pixels = texturePixels(draw, 'boneTexture');
            check(draw.uniforms.motionHistoryValid === true, 'reparented frame has contiguous history');
            check(close(pixels[12], 3) && close(pixels[13], 0), 'palette translation follows the new parent');
            check(close(pixels[0], 0, 1e-6) && close(pixels[1], 1, 1e-6), 'palette rotation follows the bone rotation');

            const previous = texturePixels(draw, 'previousBoneTexture');
            check(close(previous[12], 0) && close(previous[1], 0), 'previous palette keeps the pre-change pose');

            const emulated = emulateVertex(draw, { position: [1, 0, 0], indices: [0, 0, 0, 0], weights: [1, 0, 0, 0] });
            check(emulated.valid === true, 'reparented frame simulated shader stays valid');
            check(Number.isFinite(emulated.motion[0]) && Number.isFinite(emulated.motion[1]), 'motion is finite after reparenting');
            check(skin.motionHistory.frame === 1, 'skin history advanced to frame 1');
        },
    },
];

// ---------------------------------------------------------------------------
// binding group: multiple skins, shared programs, required context, release.
// ---------------------------------------------------------------------------

const bindingCases = [
    {
        group: 'binding',
        name: 'shared program rebinds each skin and its own textures per draw',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const a = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
                name: 'a',
            });
            const b = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
                name: 'b',
            });

            world.renderer.beginMotionFrame(0);
            render(world);
            check(world.gl.draws.length === 2, 'two skins drew through one program');
            let drawA = world.gl.draws[0];
            let drawB = world.gl.draws[1];
            check(drawA.uniforms.motionHistoryValid === false && drawB.uniforms.motionHistoryValid === false, 'both first-frame histories invalid');
            check(textureRecord(drawA, 'boneTexture').id === a.skin.boneTexture.texture.id, 'draw A binds skin A current texture');
            check(textureRecord(drawA, 'previousBoneTexture').id === a.skin.previousBoneTexture.texture.id, 'draw A binds skin A previous texture');
            check(textureRecord(drawB, 'boneTexture').id === b.skin.boneTexture.texture.id, 'draw B binds skin B current texture');
            check(textureRecord(drawB, 'previousBoneTexture').id === b.skin.previousBoneTexture.texture.id, 'draw B binds skin B previous texture');

            a.joints[0].position.x = 1;
            b.joints[0].position.y = 2;
            world.renderer.beginMotionFrame(1);
            render(world);
            drawA = world.gl.draws[2];
            drawB = world.gl.draws[3];
            check(drawA.uniforms.motionHistoryValid === true && drawB.uniforms.motionHistoryValid === true, 'both skins have valid second frame');
            check(paletteTranslation(texturePixels(drawA, 'boneTexture'), 0)[0] === 1, 'draw A uploads skin A palette');
            check(paletteTranslation(texturePixels(drawB, 'boneTexture'), 0)[1] === 2, 'draw B uploads skin B palette');
            check(paletteTranslation(texturePixels(drawA, 'previousBoneTexture'), 0)[0] === 0, 'draw A previous palette is its own frame 0');
            check(paletteTranslation(texturePixels(drawB, 'previousBoneTexture'), 0)[0] === 0, 'draw B previous palette is its own frame 0');
            check(textureRecord(drawA, 'boneTexture').id !== textureRecord(drawB, 'boneTexture').id, 'skins never share palette textures');

            const motionA = emulateVertex(drawA, SINGLE_VERTEX[0]);
            const motionB = emulateVertex(drawB, SINGLE_VERTEX[0]);
            check(motionA.motion[0] > 0 && close(motionA.motion[1], 0), 'skin A moves only in x');
            check(motionB.motion[1] > 0 && close(motionB.motion[0], 0), 'skin B moves only in y');

            check(program.uniforms.boneTexture.value === b.skin.boneTexture, 'program ends bound to the last drawn skin');
            check(program.uniforms.previousBoneTexture.value === b.skin.previousBoneTexture, 'previous uniform also rebound to the last skin');
        },
    },
    {
        group: 'binding',
        name: 'disabled skin on a shared program cannot borrow history',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const enabled = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });
            const disabled = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
                motion: false,
            });
            check(disabled.skin.motionEnabled === false, 'second skin has motion off');
            check(disabled.skin.previousBoneTexture == null, 'disabled skin has no previous texture');

            world.renderer.beginMotionFrame(0);
            render(world);
            let drawA = world.gl.draws[0];
            let drawB = world.gl.draws[1];
            check(drawA.uniforms.motionHistoryValid === false, 'enabled skin first frame invalid');
            check(drawB.uniforms.motionHistoryValid === false, 'disabled skin is always invalid');
            check(paletteTranslation(texturePixels(drawB, 'previousBoneTexture'), 0)[0] === 0, 'disabled previous palette is its own current');

            enabled.joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world);
            drawA = world.gl.draws[2];
            drawB = world.gl.draws[3];
            check(drawA.uniforms.motionHistoryValid === true, 'enabled skin is valid in frame 1');
            check(drawB.uniforms.motionHistoryValid === false, 'disabled skin never reports valid history');
            check(textureRecord(drawB, 'boneTexture').id === disabled.skin.boneTexture.texture.id, 'disabled skin binds its own current texture');
            check(textureRecord(drawB, 'previousBoneTexture').id === disabled.skin.boneTexture.texture.id, 'disabled skin previous texture aliases its own current');
            check(paletteTranslation(texturePixels(drawB, 'previousBoneTexture'), 0)[0] === 0, 'disabled skin did not borrow the enabled palette');
            check(emulateVertex(drawB, SINGLE_VERTEX[0]).motion.every((v) => v === 0), 'disabled skin outputs zero motion');
            check(program.uniforms.motionHistoryValid.value === false, 'final state reflects the disabled skin');
        },
    },
    {
        group: 'binding',
        name: 'motion skin requires beginMotionFrame and a camera at real draw time',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            assert.throws(() => skin.draw({ camera: world.camera }), /beginMotionFrame/, 'direct draw before beginMotionFrame throws');
            assert.throws(() => render(world, undefined), /beginMotionFrame/, 'render without frame throws');
            check(true, 'missing beginMotionFrame throws');

            world.renderer.beginMotionFrame(0);
            assert.throws(() => world.renderer.render({ scene: world.scene, frustumCull: false, sort: false, clear: false }), /camera/, 'render without camera throws');
            assert.throws(() => skin.draw({}), /camera/, 'direct draw without camera throws');
            check(true, 'missing camera throws');

            render(world);
            check(lastDraw(world).uniforms.motionHistoryValid === false, 'valid render works');

            world.renderer.resetMotionHistory();
            assert.throws(() => render(world), /beginMotionFrame/, 'reset disables motion rendering until a new frame begins');
            check(true, 'reset requires a fresh frame');

            assert.throws(() => world.renderer.beginMotionFrame(-1), RangeError);
            assert.throws(() => world.renderer.beginMotionFrame(1.5), RangeError);
            assert.throws(() => world.renderer.beginMotionFrame(Number.MAX_SAFE_INTEGER + 1), RangeError);
            check(true, 'illegal ids throw RangeError');
            check(world.renderer.motionFrame === null, 'failed beginMotionFrame leaves history untouched');

            world.renderer.beginMotionFrame(5);
            assert.throws(() => world.renderer.beginMotionFrame(4), RangeError);
            check(world.renderer.motionFrame === 5, 'decreasing id throws and leaves frame unchanged');
            world.renderer.beginMotionFrame(5);
            check(world.renderer.motionFrame === 5, 'repeating the current id is allowed');
        },
    },
    {
        group: 'binding',
        name: 'disabling motion releases only its own previous texture once',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { skin, geometry } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });
            const skeleton = skin.skeleton;
            const currentTexture = skin.boneTexture;
            world.renderer.beginMotionFrame(0);
            render(world);

            const previousId = skin.previousBoneTexture.texture.id;
            check(typeof previousId === 'number', 'previous texture was allocated');

            const deleteCalls = () => world.gl.calls.filter((call) => call.name === 'deleteTexture');
            skin.setMotionHistory(false);
            check(skin.previousBoneTexture == null, 'previous texture released');
            check(deleteCalls().filter((call) => call.id === previousId).length === 1, 'previous texture deleted exactly once');
            check(deleteCalls().every((call) => call.id !== currentTexture.texture.id), 'current bone texture is not deleted');
            check(skin.boneTexture === currentTexture, 'current bone texture retained');
            check(skin.geometry === geometry && skin.program === program && skin.skeleton === skeleton, 'geometry, program and skeleton retained');

            skin.setMotionHistory(false);
            check(deleteCalls().filter((call) => call.id === previousId).length === 1, 'second disable does not delete again');

            skin.setMotionHistory(true);
            check(skin.previousBoneTexture.texture.id !== previousId, 're-enable allocates a fresh previous texture');
            world.renderer.beginMotionFrame(1);
            render(world);
            const freshId = skin.previousBoneTexture.texture.id;
            skin.setMotionHistory(false);
            check(deleteCalls().filter((call) => call.id === freshId).length === 1, 'fresh previous texture deleted exactly once');
            check(deleteCalls().filter((call) => call.id === previousId).length === 1, 'old previous texture not deleted twice');
            check(deleteCalls().every((call) => call.id !== currentTexture.texture.id), 'current texture still never deleted');
        },
    },
];

// ---------------------------------------------------------------------------
// projection group: camera freezing, per-camera histories, divide and sign.
// ---------------------------------------------------------------------------

const projectionCases = [
    {
        group: 'projection',
        name: 'camera freezes projection*view on first render of each frame',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            world.camera.position.set(0, 0, 5);
            world.renderer.beginMotionFrame(0);
            render(world);
            const first = lastDraw(world);
            const expected5 = expectedViewProjection(world.gl, { position: [0, 0, 5] });
            check(matrixClose(first.uniforms.motionViewProjectionMatrix, expected5), 'frozen matrix matches scalar projection*view at z=5');
            check(matrixClose(first.uniforms.previousMotionViewProjectionMatrix, expected5), 'first frame previous matrix equals current');
            const frozen = Array.from(first.uniforms.motionViewProjectionMatrix);

            world.camera.position.set(0, 0, 9);
            render(world);
            let draw = lastDraw(world);
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, frozen), 'same-frame camera move reuses the frozen matrix');
            check(!matrixClose(draw.uniforms.motionViewProjectionMatrix, expectedViewProjection(world.gl, { position: [0, 0, 9] })), 'frozen matrix is not the moved camera matrix');

            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world);
            draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'frame 1 has valid history');
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, expectedViewProjection(world.gl, { position: [0, 0, 9] })), 'frame 1 current matrix freezes the z=9 camera');
            check(matrixClose(draw.uniforms.previousMotionViewProjectionMatrix, expected5), 'frame 1 previous matrix is the frame 0 z=5 camera');

            world.camera.position.set(0, 0, 12);
            render(world);
            draw = lastDraw(world);
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, expectedViewProjection(world.gl, { position: [0, 0, 9] })), 'later frame-1 pass still uses the frozen z=9 matrix');
        },
    },
    {
        group: 'projection',
        name: 'two cameras keep separate histories without mixing',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { joints, skin } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });
            const cameraA = new Camera(world.gl);
            cameraA.position.set(0, 0, 5);
            const cameraB = new Camera(world.gl);
            cameraB.position.set(0, 0, 8);

            const expectedA0 = expectedViewProjection(world.gl, { position: [0, 0, 5] });
            const expectedB = expectedViewProjection(world.gl, { position: [0, 0, 8] });

            world.renderer.beginMotionFrame(0);
            render(world, cameraA);
            const drawA0 = lastDraw(world);
            check(matrixClose(drawA0.uniforms.motionViewProjectionMatrix, expectedA0), 'camera A frame 0 matrix frozen');

            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(1);
            render(world, cameraA);
            const drawA1 = lastDraw(world);
            render(world, cameraB);
            const drawB1 = lastDraw(world);

            check(drawA1.uniforms.motionHistoryValid === true, 'camera A frame 1 is valid');
            check(matrixClose(drawA1.uniforms.motionViewProjectionMatrix, expectedA0), 'camera A current matrix matches its own frozen history');
            check(matrixClose(drawA1.uniforms.previousMotionViewProjectionMatrix, expectedA0), 'camera A previous matrix is its own frame 0');

            check(drawB1.uniforms.motionHistoryValid === false, 'camera B has no frame 0 history');
            check(matrixClose(drawB1.uniforms.motionViewProjectionMatrix, expectedB), 'camera B matrix is its own, not camera A');
            check(matrixClose(drawB1.uniforms.previousMotionViewProjectionMatrix, expectedB), 'camera B previous equals current on invalid history');
            check(!matrixClose(drawB1.uniforms.previousMotionViewProjectionMatrix, expectedA0), 'camera B did not borrow camera A history');
            check(emulateVertex(drawB1, SINGLE_VERTEX[0]).motion.every((v) => v === 0), 'camera B motion is zero');

            // Frame 2 renders B first, then A: each uses its own frame 1 snapshot.
            joints[0].position.x = 2;
            const expectedB1 = expectedB;
            const expectedA1 = expectedA0;
            world.renderer.beginMotionFrame(2);
            render(world, cameraB);
            const drawB2 = lastDraw(world);
            render(world, cameraA);
            const drawA2 = lastDraw(world);
            check(drawB2.uniforms.motionHistoryValid === true, 'camera B frame 2 is now contiguous');
            check(matrixClose(drawB2.uniforms.previousMotionViewProjectionMatrix, expectedB1), 'camera B previous matrix is its frame 1 snapshot');
            check(drawA2.uniforms.motionHistoryValid === true, 'camera A frame 2 is contiguous');
            check(matrixClose(drawA2.uniforms.previousMotionViewProjectionMatrix, expectedA1), 'camera A previous matrix is its frame 1 snapshot');
            check(skin.motionHistory.frame === 2, 'skin history advanced once for frame 2');
        },
    },
    {
        group: 'projection',
        name: 'homogeneous divide and motion sign follow the shader',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            const { joints } = makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[1, 0, 0]],
                boneIndices: [0],
            });
            const vertex = { position: [1, 0, 0], indices: [0, 0, 0, 0], weights: [1, 0, 0, 0] };

            world.renderer.beginMotionFrame(0);
            render(world);
            joints[0].position.x = 2;
            world.renderer.beginMotionFrame(1);
            render(world);
            const draw = lastDraw(world);
            check(draw.uniforms.motionHistoryValid === true, 'history valid for the divide check');

            const result = emulateVertex(draw, vertex);
            const projection = perspective(45, 1, 0.1, 100);
            check(close(result.currentClip[3], 5), 'clip w equals positive view depth 5');
            check(close(result.previousClip[3], 5), 'previous clip w also 5');
            check(close(result.currentNDC[0], result.currentClip[0] / 5), 'current NDC divides by w');
            check(close(result.previousNDC[0], result.previousClip[0] / 5), 'previous NDC divides by w');

            const expectedMotion = (projection[0] * 2) / 5;
            check(close(result.motion[0], expectedMotion), 'motion equals divided NDC delta for +2 x movement');
            check(result.motion[0] > 0, 'bone moving +x gives positive motion');
            const rawClipDelta = result.currentClip[0] - result.previousClip[0];
            check(!close(result.motion[0], rawClipDelta), 'motion is not the raw clip delta (divide actually applied)');

            joints[0].position.x = 1;
            world.renderer.beginMotionFrame(2);
            render(world);
            const back = emulateVertex(lastDraw(world), vertex);
            check(back.motion[0] < 0, 'bone moving -x gives negative motion');
            check(close(back.motion[0], (-projection[0] * 1) / 5), 'negative motion magnitude matches divided delta');

            check(skinMotionVertex.includes('gl_Position = currentClip'), 'shader uses current clip for gl_Position');
            check(skinMotionVertex.includes('currentClip.xy / currentClip.w'), 'shader divides current clip by w');
            check(skinMotionVertex.includes('previousClip.xy / previousClip.w'), 'shader divides previous clip by w');
            check(skinMotionVertex.includes('vMotion = motionHistoryValid ?'), 'shader gates motion on history validity');
            check(skinMotionVertex.includes('vec2(0.0)'), 'shader outputs zero for invalid history');
            check(skinMotionVertex.includes('attribute vec4 skinIndex') && skinMotionVertex.includes('attribute vec4 skinWeight'), 'shader declares four-weight skinning inputs');
            check(!skinMotionVertex.includes('modelMatrix') && !skinMotionVertex.includes('modelViewMatrix'), 'shader keeps the world-space identity convention');
        },
    },
    {
        group: 'projection',
        name: 'camera projection changes mid-frame reuse frozen matrices',
        run(check) {
            const world = makeWorld();
            const program = makeProgram(world.gl);
            makeSkin(world, {
                bindPoses: [[0, 0, 0]],
                program,
                positions: [[0, 0, 0]],
                boneIndices: [0],
            });

            world.camera.perspective({ fov: 45, aspect: 1, near: 0.1, far: 100 });
            world.camera.position.set(0, 0, 5);
            world.renderer.beginMotionFrame(0);
            render(world);
            const frame0 = Array.from(lastDraw(world).uniforms.motionViewProjectionMatrix);
            check(matrixClose(frame0, expectedViewProjection(world.gl, { fov: 45, position: [0, 0, 5] })), 'frame 0 locks fov 45');

            world.camera.perspective({ fov: 60, aspect: 1, near: 0.1, far: 100 });
            world.renderer.beginMotionFrame(1);
            render(world);
            let draw = lastDraw(world);
            const frame1Current = expectedViewProjection(world.gl, { fov: 60, position: [0, 0, 5] });
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, frame1Current), 'frame 1 locks the fov 60 projection on first render');
            check(matrixClose(draw.uniforms.previousMotionViewProjectionMatrix, frame0), 'frame 1 previous is frame 0 fov 45');

            world.camera.perspective({ fov: 30, aspect: 1, near: 0.1, far: 100 });
            render(world);
            draw = lastDraw(world);
            check(matrixClose(draw.uniforms.motionViewProjectionMatrix, frame1Current), 'same-frame projection change does not replace the frozen matrix');
            check(!matrixClose(draw.uniforms.motionViewProjectionMatrix, expectedViewProjection(world.gl, { fov: 30, position: [0, 0, 5] })), 'frozen matrix is not the changed projection');
            check(matrixClose(draw.uniforms.previousMotionViewProjectionMatrix, frame0), 'previous matrix stays frame 0');
        },
    },
];

export default [...frameCases, ...bindingCases, ...projectionCases];
