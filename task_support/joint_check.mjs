import assert from 'node:assert/strict';
import potpack, {packJointAtlases, verifyJointLayout} from '../index.js';

// Compact smoke + invariant check for the joint associated-atlas entry.
// Run: node task_support/joint_check.mjs
const spec = {
    base: {width: 240, height: 480},
    channels: [
        {id: 'albedo', scale: 2, blockW: 1, blockH: 1},
        {id: 'normal', scale: 1, blockW: 4, blockH: 4},
        {id: 'roughness', scale: 1, blockW: 6, blockH: 5},
    ],
    materials: [
        {
            id: 'beam', width: 400, height: 200, rotatable: true,
            padding: {
                albedo: {left: 8, right: 8, top: 8, bottom: 8},
                normal: {left: 4, right: 12, top: 8, bottom: 4},
                roughness: {left: 6, right: 12, top: 10, bottom: 2},
            },
        },
        {
            id: 'rivet', width: 48, height: 48, rotatable: true,
            padding: {
                albedo: {left: 2, right: 2, top: 2, bottom: 2},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
    ],
};

const snapshot = JSON.stringify(spec);
const result = packJointAtlases(spec);
assert.equal(result.ok, true);
assert.deepEqual(result.failed, []);
assert.equal(result.placements[0].id, 'beam');
assert.equal(result.placements[0].rotated, true);

const report = verifyJointLayout(spec, result);
assert.ok(report.ok, report.errors.join('\n'));
assert.equal(JSON.stringify(spec), snapshot, 'input was mutated');
assert.equal(potpack.jointPack, packJointAtlases);

// Without the unified rotation the over-wide beam must be reported by id.
const noRotation = {
    ...spec,
    materials: spec.materials.map((m) => ({...m, rotatable: false})),
};
const blocked = packJointAtlases(noRotation);
assert.equal(blocked.ok, false);
assert.deepEqual(blocked.failed, ['beam']);

console.log(`JOINT_CHECK materials=2 placed=${result.placements.length} ` +
    `geometryChecks=${report.checks.length}/${report.checks.length} rotatedBeam=1 ` +
    `rotationRequired=${blocked.failed.join(',')}`);
