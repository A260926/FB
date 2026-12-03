'use strict';

/*
 * trackedLookAt 行为校验（与 baseline.cjs 同风格，零依赖）。
 * 运行： node task_support/tracked-lookat-check.cjs
 * 任一断言失败进程以非零码退出。
 */

const assert = require('node:assert/strict');
const mat = require('../index');
const createTracker = require('../trackedLookAt');
const step = require('../trackedLookAt').step;
const createState = require('../trackedLookAt').createState;

const EPS64 = 1e-12;
const DEG = 180 / Math.PI;

function f64() { return new Float64Array(16); }
function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
function angleDeg(a, b) {
    const d = Math.max(-1, Math.min(1, dot(a, b)));
    return Math.acos(d) * DEG;
}
function axesOf(state) {
    return { x: state.x.slice(), y: state.y.slice(), z: state.z.slice() };
}
function productError(view, inv) {
    const p1 = f64(), p2 = f64();
    mat.multiply(p1, view, inv);
    mat.multiply(p2, inv, view);
    let e = 0;
    for (let i = 0; i < 16; i++) {
        const id = (i === 0 || i === 5 || i === 10 || i === 15) ? 1 : 0;
        e = Math.max(e, Math.abs(p1[i] - id), Math.abs(p2[i] - id));
    }
    return e;
}
function assertOrthonormalRightHanded(basis, label) {
    for (const key of ['x', 'y', 'z']) {
        const v = basis[key];
        assert.ok(Math.abs(Math.hypot(v[0], v[1], v[2]) - 1) < 1e-10, `${label}: ${key} 非单位轴`);
    }
    assert.ok(Math.abs(dot(basis.x, basis.y)) < 1e-10, `${label}: x·y != 0`);
    assert.ok(Math.abs(dot(basis.y, basis.z)) < 1e-10, `${label}: y·z != 0`);
    assert.ok(Math.abs(dot(basis.z, basis.x)) < 1e-10, `${label}: z·x != 0`);
    // x × y = z  ⇒ 右手系
    const crossXY = [
        basis.x[1] * basis.y[2] - basis.x[2] * basis.y[1],
        basis.x[2] * basis.y[0] - basis.x[0] * basis.y[2],
        basis.x[0] * basis.y[1] - basis.x[1] * basis.y[0]
    ];
    assert.ok(Math.abs(dot(crossXY, basis.z) - 1) < 1e-10, `${label}: 非右手正交基`);
}

let checks = 0;
function check(name, fn) {
    fn();
    checks += 1;
    console.log(`PASS ${String(checks).padStart(2)} ${name}`);
}

// 1. 首帧 + 有效 up：与现有 mat.lookAt 同基、同 view，且 inverse 即其逆。
check('first-frame matches mat.lookAt with valid up', () => {
    const eye = [2, 4, 5], target = [0, 0, 0], up = [0, 1, 0];
    const view = f64(), inv = f64();
    const tracker = createTracker();
    const info = tracker.update(view, inv, eye, target, up);
    assert.equal(info.ok, true);

    const stockView = f64();
    mat.lookAt(stockView, eye, target, up);
    for (let i = 0; i < 16; i++) {
        assert.ok(Math.abs(view[i] - stockView[i]) < 1e-12, `view[${i}] 与 lookAt 不一致`);
    }
    const stockInv = f64();
    assert.notEqual(mat.invert(stockInv, stockView), null);
    for (let i = 0; i < 16; i++) {
        assert.ok(Math.abs(inv[i] - stockInv[i]) < 1e-10, `inv[${i}] 与 invert(lookAt) 不一致`);
    }
    assert.ok(productError(view, inv) < EPS64);
});

// 2. 首帧 up 与视线共线：改用 |axis·z| 最小的固定世界坐标轴起步。
check('first-frame collinear up falls back to least-aligned world axis', () => {
    const view = f64(), inv = f64();
    const tracker = createTracker();
    const info = tracker.update(view, inv, [0, 10, 0], [0, 0, 0], [0, 1, 0]);
    assert.equal(info.ok, true);
    // z = (0,1,0)；|dot| 最小的轴是 X（与 Z 世界轴并列 0，取第一个 X）。
    const b = axesOf(tracker.state);
    assert.ok(Math.abs(b.z[1] - 1) < 1e-12);
    assert.ok(Math.abs(b.x[2] - 1) < 1e-12, '备用基 x 应为世界 +Z');
    assert.ok(Math.abs(b.y[0] - 1) < 1e-12, '备用基 y 应为世界 +X');
    assertOrthonormalRightHanded(b, 'fallback');

    // 完全不传 up 时行为相同。
    const tracker2 = createTracker();
    const view2 = f64(), inv2 = f64();
    tracker2.update(view2, inv2, [0, 10, 0], [0, 0, 0]);
    assert.deepEqual(tracker2.state.x, tracker.state.x);
    assert.deepEqual(tracker2.state.y, tracker.state.y);
    assert.deepEqual(tracker2.state.z, tracker.state.z);
});

// 3. 越极连续性：θ=-4 -> 0 -> +4，额度 0（不纠偏），极点不跳变，
//    且越极后保持连续分支，而不是 gl-mat4 固定 up 的另一侧分支。
check('over-pole carry stays continuous and survives exact pole', () => {
    const tracker = createTracker({ maxCorrection: 0 });
    const view = f64(), inv = f64();
    const eyeAt = (deg) => {
        const t = deg * Math.PI / 180;
        return [0, 10 * Math.cos(t), 10 * Math.sin(t)];
    };
    const frames = [];
    for (const theta of [-4, 0, 4]) {
        const info = tracker.update(view, inv, eyeAt(theta), [0, 0, 0], [0, 1, 0], 0);
        assert.equal(info.ok, true);
        frames.push(axesOf(tracker.state));
        assertOrthonormalRightHanded(frames[frames.length - 1], `theta=${theta}`);
    }
    // 极点帧：右轴保持 -世界 X，上轴 = +世界 Z。
    assert.ok(Math.abs(frames[1].x[0] + 1) < 1e-10);
    assert.ok(Math.abs(frames[1].y[2] - 1) < 1e-10);
    // θ=+4 连续分支的上轴 ≈ (0, -sin4°, cos4°)。
    const s = Math.sin(4 * Math.PI / 180), c = Math.cos(4 * Math.PI / 180);
    assert.ok(Math.abs(frames[2].y[1] + s) < 1e-10);
    assert.ok(Math.abs(frames[2].y[2] - c) < 1e-10);
    // 相邻上轴夹角均约 4°，没有 180° 跳变。
    assert.ok(Math.abs(angleDeg(frames[0].y, frames[1].y) - 4) < 1e-6);
    assert.ok(Math.abs(angleDeg(frames[1].y, frames[2].y) - 4) < 1e-6);

    // 对照：现有 lookAt 在 θ=+4 给出的是相反分支（极点处则直接退化）。
    const stock = f64();
    mat.lookAt(stock, eyeAt(4), [0, 0, 0], [0, 1, 0]);
    const stockY = [stock[1], stock[5], stock[9]]; // view 行 1 = y 轴
    assert.ok(Math.abs(stockY[1] - s) < 1e-10);
    assert.ok(Math.abs(stockY[2] + c) < 1e-10);
    const poleStock = f64();
    mat.lookAt(poleStock, eyeAt(0), [0, 0, 0], [0, 1, 0]);
    assert.equal(mat.invert(f64(), poleStock), null, '旧 lookAt 在正上方应退化');
});

// 4. 精确反向帧：以旧相机上轴作半转轴（不传 up，排除纠偏干扰）。
check('exact reversal uses old camera up as half-turn axis', () => {
    const tracker = createTracker();
    const view = f64(), inv = f64();
    const eyeA = [2, 4, 5];
    tracker.update(view, inv, eyeA, [0, 0, 0]);
    const basisA = axesOf(tracker.state);

    const infoB = tracker.update(view, inv, [-2, -4, -5], [0, 0, 0]);
    assert.equal(infoB.ok, true);
    assert.equal(infoB.carry.mode, 'reverse-halfturn');
    const basisB = axesOf(tracker.state);

    assert.ok(angleDeg(basisA.y, basisB.y) < 1e-8, '旧上轴应保持');
    assert.ok(angleDeg(basisA.x, basisB.x) > 179.9, '右轴应半转');
    assert.ok(angleDeg(basisA.z, basisB.z) > 179.9, '视轴应反向');
    assertOrthonormalRightHanded(basisB, 'reverse');
    assert.ok(productError(view, inv) < EPS64);
});

// 5. 非法输入（eye==target / NaN）原子性：缓冲与前帧状态不变。
check('invalid frame leaves buffers and previous state untouched', () => {
    const tracker = createTracker();
    const view = mat.create(); // Float32 习惯缓冲
    const inv = mat.create();
    tracker.update(view, inv, [2, 4, 5], [0, 0, 0], [0, 1, 0]);
    const viewSnap = Float32Array.from(view);
    const invSnap = Float32Array.from(inv);
    const frame = tracker.state.frame;
    const basisSnap = JSON.stringify(axesOf(tracker.state));

    const bad1 = tracker.update(view, inv, [9, 9, 9], [9, 9, 9], [0, 1, 0]);
    assert.equal(bad1.ok, false);
    assert.equal(bad1.reason, 'eye-target-coincident');
    const bad2 = tracker.update(view, inv, [Number.POSITIVE_INFINITY, 0, 0], [0, 0, 0]);
    assert.equal(bad2.ok, false);
    assert.equal(bad2.reason, 'bad-eye-target');
    const bad3 = tracker.update(view, inv, [1, 2, 3], [0, 0, 0], [0, 0, 0]);
    assert.equal(bad3.ok, false, '零向量 up 应判非法');

    for (let i = 0; i < 16; i++) {
        assert.equal(view[i], viewSnap[i]);
        assert.equal(inv[i], invSnap[i]);
    }
    assert.equal(tracker.state.frame, frame);
    assert.equal(JSON.stringify(axesOf(tracker.state)), basisSnap);

    const resume = tracker.update(view, inv, [3, 0, 0], [0, 0, 0]);
    assert.equal(resume.ok, true);
    assert.equal(tracker.state.frame, frame + 1);
});

// 6. 纠偏额度硬上限 + 共线跳过/离极恢复 + options 袋与逐帧额度覆盖。
check('up correction is capped, skipped at collinearity, resumes after pole', () => {
    const state = createState({ maxCorrection: 0.05 });
    const view = f64(), inv = f64();
    const eyeAt = (deg) => {
        const t = deg * Math.PI / 180;
        return [0, 10 * Math.cos(t), 10 * Math.sin(t)];
    };
    let poleInfo = null;
    for (const theta of [-3, 0, 3, 6]) {
        const info = step(view, inv, state, eyeAt(theta), [0, 0, 0], [0, 1, 0]);
        assert.equal(info.ok, true);
        if (theta === 0) {
            poleInfo = info;
            assert.equal(info.correction.skipped, 'collinear');
            assert.equal(info.correction.angle, 0);
        } else if (theta > 0) {
            assert.notEqual(info.correction.skipped, 'collinear');
            assert.ok(info.correction.angle <= 0.05 + 1e-12, '纠偏超过 state 默认额度');
        }
    }
    // 逐调用额度覆盖 + options 袋
    const info2 = step(f64(), f64(), createState(), [0, 0, 10], [0, 0, 0],
        { up: [0, 1, 0], maxCorrection: 0.01 });
    assert.equal(info2.ok, true);
    assert.ok(info2.correction.angle <= 0.01 + 1e-12);
    // 首帧即有效 up 时纠偏为 0（基已按 up 建立）。
    assert.equal(info2.correction.angle, 0);
});

// 7. 任意连续帧：view/inv 乘积偏差与行列式、正交基性质。
check('random-ish orbit frames keep product identity and orthonormal basis', () => {
    const tracker = createTracker({ maxCorrection: 0.3 });
    const view = f64(), inv = f64();
    for (let i = 0; i < 60; i++) {
        const a = i * 0.37;
        const eye = [12 * Math.cos(a), 7 * Math.sin(i * 0.9), 12 * Math.sin(a)];
        const up = i % 3 === 0 ? [0, 1, 0] : [0.2 * Math.sin(i), 1, 0.2 * Math.cos(i)];
        const info = tracker.update(view, inv, eye, [0.5, 0.2, -0.3], up, 0.3);
        assert.equal(info.ok, true, info.reason);
        assert.ok(productError(view, inv) < 1e-11, `frame ${i} 乘积偏差`);
        assert.ok(Math.abs(mat.determinant(inv) - 1) < 1e-9, `frame ${i} 逆行列式`);
        assertOrthonormalRightHanded(tracker.state, `frame ${i}`);
        // 相机正前 (-z) 精确指向 target：|normalize(target-eye) + z| 极小。
        const fwd = [
            (0.5 - eye[0]), (0.2 - eye[1]), (-0.3 - eye[2])
        ];
        const fl = Math.hypot(fwd[0], fwd[1], fwd[2]);
        const z = tracker.state.z;
        assert.ok(Math.abs(fwd[0] / fl + z[0]) < 1e-12);
        assert.ok(Math.abs(fwd[1] / fl + z[1]) < 1e-12);
        assert.ok(Math.abs(fwd[2] / fl + z[2]) < 1e-12);
    }
});

// 8. 包导出形态：index.trackedLookAt 即工厂；.step/.createState 可用。
check('package exports factory plus explicit-state step', () => {
    assert.equal(typeof mat.trackedLookAt, 'function');
    assert.equal(typeof mat.trackedLookAt.step, 'function');
    assert.equal(typeof mat.trackedLookAt.createState, 'function');
    const camera = mat.trackedLookAt();
    assert.equal(typeof camera.update, 'function');
    assert.equal(camera.state.has, false);
    camera.reset();
    assert.equal(camera.state.frame, 0);
});

console.log('');
console.log(`TRACKED_LOOKAT_CHECK checks=${checks} productTol=${EPS64} ALL=1`);
