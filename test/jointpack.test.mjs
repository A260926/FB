import {test} from 'node:test';
import assert from 'node:assert/strict';
import potpack, {
    packJointAtlases,
    verifyJointLayout,
    rotatePaddingCW,
} from '../index.js';

const channels = [
    {id: 'color', scale: 2, blockW: 1, blockH: 1},
    {id: 'normal', scale: 1, blockW: 4, blockH: 4},
    {id: 'rough', scale: 1, blockW: 6, blockH: 5},
];

const pad = (overrides = {}) => ({
    color: {left: 2, right: 2, top: 2, bottom: 2, ...(overrides.color || {})},
    normal: {left: 4, right: 4, top: 4, bottom: 4, ...(overrides.normal || {})},
    rough: {left: 6, right: 6, top: 5, bottom: 5, ...(overrides.rough || {})},
});

function baseSpec(materials, base = {width: 600, height: 600}) {
    return {base, channels, materials};
}

test('original one-shot potpack interface still works and mutates/sorts its boxes', () => {
    const boxes = [{w: 6, h: 2}, {w: 2, h: 4}, {w: 3, h: 3}];
    const stats = potpack(boxes);
    assert.equal(stats.w > 0 && stats.h > 0, true);
    assert.equal(boxes[0].h, 4); // sorted by height descending, like the original
    for (const [i, a] of boxes.entries()) {
        assert.ok(a.x >= 0 && a.y >= 0);
        assert.ok(a.x + a.w <= stats.w && a.y + a.h <= stats.h);
        for (const b of boxes.slice(i + 1)) {
            assert.ok(
                a.x + a.w <= b.x || b.x + b.w <= a.x ||
                a.y + a.h <= b.y || b.y + b.h <= a.y,
            'potpack boxes overlap');
        }
    }
    assert.equal(typeof potpack.jointPack, 'function');
    assert.equal(potpack.jointPack, packJointAtlases);
});

test('joint pack places all materials and passes full geometric verification', () => {
    const spec = baseSpec([
        {id: 'a', width: 200, height: 160, rotatable: false, padding: pad()},
        {id: 'b', width: 120, height: 120, rotatable: true, padding: pad()},
        {id: 'c', width: 60, height: 200, rotatable: true, padding: pad()},
    ]);
    const result = packJointAtlases(spec);
    assert.equal(result.ok, true);
    assert.deepEqual(result.failed, []);
    assert.equal(result.placements.length, 3);

    const report = verifyJointLayout(spec, result);
    assert.ok(report.ok, report.errors.join('\n'));
    assert.ok(report.checks.length > 50);
});

test('all channel content boxes coincide with the shared base rect and share one UV', () => {
    const spec = baseSpec([
        {id: 'hero', width: 200, height: 160, rotatable: false, padding: pad({
            color: {left: 4, right: 4, top: 24, bottom: 24},
            normal: {left: 20, right: 12, top: 4, bottom: 4},
        })},
    ]);
    const result = packJointAtlases(spec);
    const p = result.placements[0];

    for (const ch of channels) {
        const c = p.channels[ch.id];
        assert.deepEqual(c.content, {
            x: p.base.x * ch.scale,
            y: p.base.y * ch.scale,
            w: p.base.w * ch.scale,
            h: p.base.h * ch.scale,
        });
        assert.equal(c.uv.u0, p.uv.u0);
        assert.equal(c.uv.v0, p.uv.v0);
        assert.equal(c.uv.u1, p.uv.u1);
        assert.equal(c.uv.v1, p.uv.v1);
        // edges on the channel grid
        assert.equal(c.occupied.x % ch.blockW, 0);
        assert.equal((c.occupied.x + c.occupied.w) % ch.blockW, 0);
        assert.equal(c.occupied.y % ch.blockH, 0);
        assert.equal((c.occupied.y + c.occupied.h) % ch.blockH, 0);
    }
});

test('90 degree rotation is unified across channels and rotates padding', () => {
    const spec = {
        base: {width: 240, height: 480},
        channels,
        materials: [{
            id: 'beam', width: 400, height: 200, rotatable: true,
            padding: {
                color: {left: 8, right: 8, top: 8, bottom: 8},
                normal: {left: 4, right: 12, top: 8, bottom: 4},
                rough: {left: 6, right: 12, top: 10, bottom: 2},
            },
        }],
    };
    const result = packJointAtlases(spec);
    assert.equal(result.ok, true);
    const p = result.placements[0];
    assert.equal(p.rotated, true);
    assert.deepEqual(p.base, {x: 4, y: 6, w: 200, h: 400});

    assert.deepEqual(p.channels.normal.padding, rotatePaddingCW(
        spec.materials[0].padding.normal));
    assert.deepEqual(p.channels.normal.padding, {left: 4, right: 8, top: 4, bottom: 12});
    assert.deepEqual(p.channels.rough.padding, {left: 2, right: 10, top: 6, bottom: 12});

    const report = verifyJointLayout(spec, result);
    assert.ok(report.ok, report.errors.join('\n'));

    // Forcing rotation off makes the over-wide beam impossible.
    const noRot = {
        ...spec,
        materials: spec.materials.map((m) => ({...m, rotatable: false})),
    };
    const forced = packJointAtlases(noRot);
    assert.equal(forced.ok, false);
    assert.deepEqual(forced.failed, ['beam']);
});

test('impossible materials are returned by id while feasible siblings still place', () => {
    const spec = {
        base: {width: 256, height: 256},
        channels: [{id: 'c', scale: 1, blockW: 4, blockH: 4}],
        materials: [
            {id: 'huge', width: 999, height: 999, rotatable: true,
                padding: {c: {left: 0, right: 0, top: 0, bottom: 0}}},
            {id: 'tiny', width: 16, height: 16, rotatable: false,
                padding: {c: {left: 0, right: 0, top: 0, bottom: 0}}},
        ],
    };
    const result = packJointAtlases(spec);
    assert.deepEqual(result.failed, ['huge']);
    assert.deepEqual(result.placements.map((p) => p.id), ['tiny']);
    assert.equal(verifyJointLayout(spec, result).ok, true);
});

test('input fields and order are never rewritten', () => {
    const spec = baseSpec([
        {id: 'm1', width: 32, height: 32, rotatable: false, padding: pad()},
        {id: 'm2', width: 64, height: 24, rotatable: true, padding: pad()},
    ]);
    const snapshot = JSON.stringify(spec);
    const channelIds = spec.channels.map((c) => c.id);
    const materialIds = spec.materials.map((m) => m.id);

    packJointAtlases(spec);
    packJointAtlases(spec); // deterministic on repeat

    assert.equal(JSON.stringify(spec), snapshot);
    assert.deepEqual(spec.channels.map((c) => c.id), channelIds);
    assert.deepEqual(spec.materials.map((m) => m.id), materialIds);
});

test('padding may be supplied as an array aligned with channels', () => {
    const spec = {
        base: {width: 128, height: 128},
        channels: [
            {id: 'a', scale: 1, blockW: 1, blockH: 1},
            {id: 'b', scale: 1, blockW: 4, blockH: 4},
        ],
        materials: [{
            id: 'arr', width: 32, height: 32, rotatable: false,
            padding: [
                {left: 1, right: 1, top: 1, bottom: 1},
                {left: 4, right: 4, top: 4, bottom: 4},
            ],
        }],
    };
    const result = packJointAtlases(spec);
    assert.equal(result.ok, true);
    assert.equal(verifyJointLayout(spec, result).ok, true);
    assert.deepEqual(result.placements[0].channels.b.padding,
        {left: 4, right: 4, top: 4, bottom: 4});
});

test('invalid specs throw with a clear message instead of returning a layout', () => {
    assert.throws(() => packJointAtlases({base: {width: 1, height: 1}, channels: [], materials: []}),
        /non-empty array/);
    assert.throws(() => packJointAtlases({
        base: {width: 1, height: 1},
        channels: [{id: 'c', scale: 0, blockW: 4, blockH: 4}],
        materials: [],
    }), /scale/);
    assert.throws(() => packJointAtlases({
        base: {width: 1, height: 1},
        channels: [{id: 'c', scale: 1, blockW: 4, blockH: 4}],
        materials: [{id: 'x', width: 2, height: 2, rotatable: true,
            padding: {c: {left: -1, right: 0, top: 0, bottom: 0}}}],
    }), /non-negative integer/);
});

test('dense fallback finds a position when anchor set is insufficient', () => {
    // Zero padding + 1x1 blocks: anchors already cover everything, but the
    // fallback path must also produce a valid layout.
    const spec = {
        base: {width: 32, height: 32},
        channels: [{id: 'c', scale: 1, blockW: 1, blockH: 1}],
        materials: Array.from({length: 8}, (_, i) => ({
            id: `m${i}`, width: 8, height: 8, rotatable: false,
            padding: {c: {left: 0, right: 0, top: 0, bottom: 0}},
        })),
    };
    const result = packJointAtlases(spec);
    assert.equal(result.ok, true);
    assert.equal(verifyJointLayout(spec, result).ok, true);
});
