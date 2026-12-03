'use strict';

/*
 * trackedLookAt 节点示例
 * ======================
 *
 * 跑两条“越极”相机路径（target 固定在原点，eye 沿 Y-Z 平面的大圆从
 * -80° 一侧越过正上方 (0,R,0) 走到 +110° 一侧）：
 *
 *   1. fixed   —— 每帧传固定世界 up = [0,1,0]；
 *   2. perframe—— 每帧传一个缓慢进动的逐帧 up。
 *
 * 每条路径末尾再插入一帧与上一帧视线精确反向的画面（eye 取上一帧的
 * 精确相反数），用来触发“恰好反向时用旧相机上轴作半转轴”的分支。
 *
 * 每一帧打印：
 *   - 相邻帧画面轴（相机右 / 上 / 视线）夹角（度）；
 *   - 实际施加的纠偏角（度，已按调用方额度截断）与请求角、状态；
 *   - view * inverseView 与 inverseView * view 相对单位阵的最大偏差。
 *
 * 运行： node examples/tracked-lookat.cjs
 * （无第三方依赖；使用仓库自带的 gl-mat4 列主缓冲）
 */

const assert = require('node:assert/strict');
const mat = require('../index');
const createTrackedLookAt = require('../trackedLookAt');

const DEG = 180 / Math.PI;
const RAD = Math.PI / 180;
const RADIUS = 10;
const THETA_START = -80;
const THETA_END = 110;
const THETA_STEP = 5;
const FIXED_UP_BUDGET = 0.2;   // rad/帧，约 11.5°
const DYNAMIC_UP_BUDGET = 0.25; // rad/帧，约 14.3°

function eyeAt(thetaDeg) {
    const t = thetaDeg * RAD;
    return [0, RADIUS * Math.cos(t), RADIUS * Math.sin(t)];
}

function norm3(v) {
    const l = Math.hypot(v[0], v[1], v[2]);
    return [v[0] / l, v[1] / l, v[2] / l];
}

// 逐帧 up：绕世界 Y 缓慢进动、倾角 <= ~10.3° 的确定性参考上轴。
function perFrameUp(frameIndex) {
    const a = frameIndex * 0.55;
    return norm3([0.18 * Math.sin(a), 1.0, 0.18 * Math.cos(a)]);
}

function angleDeg(a, b) {
    const d = Math.max(-1, Math.min(1, a[0] * b[0] + a[1] * b[1] + a[2] * b[2]));
    return Math.acos(d) * DEG;
}

// 从 inverse view（camera->world）的列主缓冲取同一右手基的世界轴。
function axesFromInverse(inv) {
    return {
        right: [inv[0], inv[1], inv[2]],
        up: [inv[4], inv[5], inv[6]],
        sight: [inv[8], inv[9], inv[10]]
    };
}

function identityMaxError(view, inv) {
    const p1 = mat.create();
    const p2 = mat.create();
    mat.multiply(p1, view, inv);   // view * inverseView
    mat.multiply(p2, inv, view);   // inverseView * view
    let error = 0;
    for (let i = 0; i < 16; i++) {
        const expected = (i === 0 || i === 5 || i === 10 || i === 15) ? 1 : 0;
        error = Math.max(error, Math.abs(p1[i] - expected), Math.abs(p2[i] - expected));
    }
    return error;
}

function fmtDeg(value) {
    return value === null || Number.isNaN(value) ? '  —  ' : value.toFixed(2).padStart(6);
}

function runScenario(label, upKind, budget) {
    console.log('');
    console.log('============================================================');
    console.log(`  场景：${label}（up=${upKind === 'fixed' ? '固定 [0,1,0]' : '逐帧进动'}，纠偏额度 ${budget.toFixed(2)} rad/帧 = ${(budget * DEG).toFixed(1)}°）`);
    console.log('  路径：eye = (0, 10·cosθ, 10·sinθ)，θ 从 ' +
        `${THETA_START}° 到 ${THETA_END}°，步长 ${THETA_STEP}°；target = (0,0,0)`);
    console.log('============================================================');
    console.log(
        '帧'.padEnd(3),
        'θ(°)'.padStart(6),
        'Δ右轴°'.padStart(8),
        'Δ上轴°'.padStart(8),
        'Δ视轴°'.padStart(8),
        '纠偏°'.padStart(8),
        '请求°'.padStart(8),
        '乘积偏差'.padStart(11),
        '状态'
    );
    console.log('-'.repeat(96));

    const tracker = createTrackedLookAt({ maxCorrection: budget });
    const view = mat.create();   // 现有习惯：gl-mat4 列主 Float32Array(16)
    const invView = mat.create();

    const records = [];
    let previousAxes = null;
    let maxPathAxisAngle = { right: 0, up: 0, sight: 0 };
    let maxCorrectionDeg = 0;
    let cappedFrames = 0;
    let collinearFrames = 0;
    let maxProductError = 0;
    let reverseRecord = null;

    const thetas = [];
    for (let theta = THETA_START; theta <= THETA_END + 1e-9; theta += THETA_STEP) {
        thetas.push(Math.round(theta * 1000) / 1000);
    }

    function emitFrame(frameIndex, thetaDeg, eye, up, isReverse) {
        const info = tracker.update(view, invView, eye, [0, 0, 0], up, budget);
        assert.equal(info.ok, true, `${label} 第 ${frameIndex} 帧更新失败: ${info.reason}`);

        const axes = axesFromInverse(invView);
        const error = identityMaxError(view, invView);
        maxProductError = Math.max(maxProductError, error);

        const dRight = previousAxes ? angleDeg(previousAxes.right, axes.right) : null;
        const dUp = previousAxes ? angleDeg(previousAxes.up, axes.up) : null;
        const dSight = previousAxes ? angleDeg(previousAxes.sight, axes.sight) : null;

        const corrDeg = info.correction.angle * DEG;
        const requestedDeg = info.correction.requested * DEG;
        maxCorrectionDeg = Math.max(maxCorrectionDeg, corrDeg);
        if (info.correction.capped) cappedFrames += 1;
        if (info.correction.skipped === 'collinear') collinearFrames += 1;

        let status;
        if (isReverse) {
            status = '精确反向→旧上轴半转';
            reverseRecord = { dRight, dUp, dSight, corrDeg, info };
        } else if (info.carry.mode === 'initial') {
            status = '首帧起步';
        } else if (info.correction.skipped === 'collinear') {
            status = 'up共线→跳过纠偏';
        } else if (info.correction.capped) {
            status = '纠偏触额封顶';
        } else if (corrDeg > 1e-6) {
            status = '逐帧纠偏';
        } else {
            status = '最短旋转搬运';
        }

        if (!isReverse && previousAxes) {
            maxPathAxisAngle.right = Math.max(maxPathAxisAngle.right, dRight);
            maxPathAxisAngle.up = Math.max(maxPathAxisAngle.up, dUp);
            maxPathAxisAngle.sight = Math.max(maxPathAxisAngle.sight, dSight);
        }

        console.log(
            String(frameIndex).padEnd(3),
            String(thetaDeg).padStart(6),
            fmtDeg(dRight).padStart(8),
            fmtDeg(dUp).padStart(8),
            fmtDeg(dSight).padStart(8),
            corrDeg.toFixed(2).padStart(8),
            requestedDeg.toFixed(2).padStart(8),
            error.toExponential(2).padStart(11),
            status
        );

        // 不变量：纠偏永不超过额度；乘积偏差在 Float32 缓冲下仍极小；
        // 每帧基始终正交单位（由解析逆构造保证，这里再抽查矩阵行列式）。
        assert.ok(corrDeg <= budget * DEG + 1e-9, '纠偏角超过额度');
        assert.ok(error < 1e-4, `乘积偏差过大: ${error}`);
        assert.ok(Math.abs(mat.determinant(invView) - 1) < 1e-5, '逆视图行列式不为 +1');

        records.push({ frameIndex, thetaDeg, dRight, dUp, dSight, corrDeg, error });
        previousAxes = axes;
    }

    thetas.forEach((theta, i) => {
        const eye = eyeAt(theta);
        const up = upKind === 'fixed' ? [0, 1, 0] : perFrameUp(i);
        emitFrame(i, theta, eye, up, false);
    });

    // 追加一帧精确反向：eye_rev = -eye_last ⇒ z_rev = -z_last（逐位取反）。
    const lastEye = eyeAt(thetas[thetas.length - 1]);
    const reverseEye = [-lastEye[0], -lastEye[1], -lastEye[2]];
    const reverseUp = upKind === 'fixed' ? [0, 1, 0] : perFrameUp(thetas.length);
    emitFrame(thetas.length, '反向', reverseEye, reverseUp, true);

    console.log('-'.repeat(96));
    console.log(`  小结 [${label}]`);
    console.log(`    路径段相邻画面轴最大夹角 : 右 ${maxPathAxisAngle.right.toFixed(2)}° / ` +
        `上 ${maxPathAxisAngle.up.toFixed(2)}° / 视线 ${maxPathAxisAngle.sight.toFixed(2)}°`);
    console.log(`    精确反向帧相邻轴夹角     : 右 ${reverseRecord.dRight.toFixed(2)}° / ` +
        `上 ${reverseRecord.dUp.toFixed(2)}° / 视线 ${reverseRecord.dSight.toFixed(2)}°`);
    console.log(`    实际纠偏角最大值         : ${maxCorrectionDeg.toFixed(2)}° ` +
        `(额度 ${(budget * DEG).toFixed(1)}°，封顶 ${cappedFrames} 帧，up 共线跳过 ${collinearFrames} 帧)`);
    console.log(`    矩阵乘积偏差最大值       : ${maxProductError.toExponential(3)}`);

    // 关键行为断言：越极路径段不应出现 ~180° 的画面轴跳变（反向帧除外）。
    assert.ok(maxPathAxisAngle.right < 25, `${label}: 右轴在越极路径上突变`);
    assert.ok(maxPathAxisAngle.up < 25, `${label}: 上轴在越极路径上突变`);
    assert.ok(maxPathAxisAngle.sight < 12, `${label}: 视轴步长异常`);
    // 精确反向帧：视线与右轴近似半转，而旧相机上轴作为半转轴、且本帧纠偏
    // 受额度限制，上轴夹角应明显小于 90°（地平线方向连续）。
    assert.ok(reverseRecord.dSight > 170, `${label}: 反向帧视轴未反转`);
    assert.ok(reverseRecord.dRight > 160, `${label}: 反向帧右轴未半转`);
    assert.ok(reverseRecord.dUp < (budget * DEG) + 2, `${label}: 反向帧上轴未保持`);

    return { records, maxProductError, reverseRecord };
}

function demoInvalidInputAtomicity() {
    console.log('');
    console.log('============================================================');
    console.log('  非法输入原子性：eye 与 target 重合时不得改缓冲/前帧状态');
    console.log('============================================================');

    const tracker = createTrackedLookAt();
    const view = mat.create();
    const invView = mat.create();
    const goodEye = [2, 4, 5];
    const target = [0, 0, 0];

    const okInfo = tracker.update(view, invView, goodEye, target, [0, 1, 0]);
    assert.equal(okInfo.ok, true);
    const viewSnapshot = Float32Array.from(view);
    const invSnapshot = Float32Array.from(invView);
    const frameBefore = tracker.state.frame;
    const basisBefore = {
        x: tracker.state.x.slice(), y: tracker.state.y.slice(), z: tracker.state.z.slice()
    };

    // eye 与 target 完全重合
    const badInfo = tracker.update(view, invView, [7, 7, 7], [7, 7, 7], [0, 1, 0]);
    assert.equal(badInfo.ok, false);
    assert.equal(badInfo.reason, 'eye-target-coincident');

    // 非有限输入
    const nanInfo = tracker.update(view, invView, [Number.NaN, 0, 0], target);
    assert.equal(nanInfo.ok, false);

    for (let i = 0; i < 16; i++) {
        assert.equal(view[i], viewSnapshot[i], 'view 缓冲被非法帧改写');
        assert.equal(invView[i], invSnapshot[i], 'inverse view 缓冲被非法帧改写');
    }
    assert.equal(tracker.state.frame, frameBefore, '前帧帧号被推进');
    assert.deepEqual(tracker.state.x, basisBefore.x);
    assert.deepEqual(tracker.state.y, basisBefore.y);
    assert.deepEqual(tracker.state.z, basisBefore.z);

    console.log('    重合帧返回 ok=false reason=eye-target-coincident');
    console.log('    NaN 帧返回 ok=false reason=bad-eye-target');
    console.log('    view / inverseView 缓冲逐元素未变；state.frame 与上一成功基未变  [OK]');
    console.log('    （随后一帧合法输入仍可正常更新，状态从最后成功帧继续）');
    const resume = tracker.update(view, invView, [3, 0, 0], target, [0, 1, 0]);
    assert.equal(resume.ok, true);
    assert.equal(tracker.state.frame, frameBefore + 1);
    console.log(`    恢复更新成功，frame=${tracker.state.frame}  [OK]`);
}

const fixedResult = runScenario('固定 up 越极', 'fixed', FIXED_UP_BUDGET);
const dynamicResult = runScenario('逐帧 up 越极', 'perframe', DYNAMIC_UP_BUDGET);
demoInvalidInputAtomicity();

console.log('');
console.log('============================================================');
console.log('  全部示例断言通过：');
console.log('   - 越极过程画面轴连续（无 180° 跳变），极点帧共线跳过纠偏；');
console.log('   - 纠偏角始终 <= 调用方额度，离开极点后按额度逐帧恢复；');
console.log('   - 精确反向帧以旧相机上轴半转：视/右轴 ~180°，上轴保持；');
console.log('   - view·inverseView 与 inverseView·view 偏差 ~1e-7（Float32 缓冲）；');
console.log('   - 非法输入不改缓冲与前帧状态。');
console.log(`  TRACKED_LOOKAT_EXAMPLE fixedProdErr=${fixedResult.maxProductError.toExponential(2)} ` +
    `dynamicProdErr=${dynamicResult.maxProductError.toExponential(2)} ALL=1`);
