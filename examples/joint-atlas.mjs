#!/usr/bin/env node
/**
 * Node 示例：关联图集的联合放置（底色 / 法线 / 粗糙度共用一套 UV）。
 *
 * 运行：  node examples/joint-atlas.mjs
 *
 * 演示内容：
 *   场景一  5 个材质、3 个通道（底色 2x 密度、法线 BC5 4x4、粗糙度
 *           ASTC 风格 6x5）。其中 mat_hero 的“横向最严格留边”来自
 *           低分辨率法线页，“纵向最严格留边”来自高分辨率底色页。
 *           打印每个材质在每层上的内容框、占用框和共同 UV。
 *   对照    保留的原始 potpack 一次性接口分别打包各层、再把坐标除以
 *           比例，直观复现“小层卡在半个压缩块上”的问题。
 *   场景二  一个固定页：宽梁材质未旋转时宽度超过基准页，只有所有通道
 *           按同一方向（90° CW）一致旋转并同步旋转四边留边才放得下；
 *           对每个通道做独立几何检查。
 *
 * 脚本自带断言与几何复核，任何约束不满足都会以非零状态退出。
 */

import assert from 'node:assert/strict';
import potpack, {
    packJointAtlases,
    verifyJointLayout,
    rotatePaddingCW,
} from '../index.js';

// 命名入口与挂载在默认 potpack 函数上的入口是同一个实现。
assert.equal(typeof potpack.jointPack, 'function');
assert.equal(potpack.jointPack, packJointAtlases);

const box = (r) => `[${r.x}, ${r.y}, ${r.w}, ${r.h}]`;
const uvRange = (uv) =>
    `u∈[${uv.u0.toFixed(4)}, ${uv.u1.toFixed(4)}] ` +
    `v∈[${uv.v0.toFixed(4)}, ${uv.v1.toFixed(4)}]`;
const padStr = (p) => `L${p.left} R${p.right} T${p.top} B${p.bottom}`;

function rule(title) {
    console.log(`\n${'='.repeat(78)}\n${title}\n${'='.repeat(78)}`);
}

function printChannelHeader(spec) {
    console.log(`基准页（base）: ${spec.base.width} x ${spec.base.height} base px`);
    for (const ch of spec.channels) {
        console.log(
            `  - ${ch.id.padEnd(10)} scale=${String(ch.scale).padEnd(2)} ` +
            `页尺寸=${spec.base.width * ch.scale}x${spec.base.height * ch.scale} ` +
            `压缩块=${ch.blockW}x${ch.blockH}${ch.label ? `  (${ch.label})` : ''}`);
    }
}

/**
 * 打印一次联合布局：每个材质的共同 UV / 基准内容框，以及每个通道的
 * 内容框、有效（旋转后）留边和网格对齐后的占用框。
 */
function printLayout(title, spec, result) {
    rule(title);
    printChannelHeader(spec);
    console.log(`放置结果: ok=${result.ok}  已放置=${result.placements.length}  ` +
        `未放置ID=[${result.failed.join(', ')}]`);

    for (const p of result.placements) {
        const mat = spec.materials[p.index];
        console.log(
            `\n● ${p.id}  (input#${p.index}, 声明可转向=${mat.rotatable}, ` +
            `实际转向=${p.rotated ? '90° CW' : '无'})`);
        console.log(`  共同 UV（基准页左上原点）: ${uvRange(p.uv)}`);
        console.log(`  基准内容框 base rect      : ${box(p.base)}  ` +
            `(输入内容尺寸 ${mat.width}x${mat.height}${p.rotated ? '，宽高已互换' : ''})`);
        for (const ch of spec.channels) {
            const c = p.channels[ch.id];
            console.log(
                `  [${ch.id.padEnd(10)}] 内容框=${box(c.content).padEnd(18)} ` +
                `占用框=${box(c.occupied).padEnd(18)} ` +
                `有效留边(${padStr(c.padding)})`);
            console.log(
                `  ${' '.repeat(ch.id.length + 4)} 通道UV=${uvRange(c.uv)}` +
                `  ${c.uv.u0 === p.uv.u0 && c.uv.v0 === p.uv.v0 &&
                 c.uv.u1 === p.uv.u1 && c.uv.v1 === p.uv.v1 ? '✓ 与共同UV逐分量相等' : '✗ UV不一致'}`);
        }
    }

    console.log('\n各通道占用面积利用率（含留边与对齐空边）:');
    for (const ch of spec.channels) {
        const s = result.stats.channels[ch.id];
        console.log(`  - ${ch.id.padEnd(10)} ${(s.fill * 100).toFixed(2)}%  ` +
            `占用面积=${s.occupiedArea} / 页面积=${s.width * s.height}`);
    }
}

/** 运行独立几何复核并打印检查清单；有任何失败立即抛错。 */
function checkGeometry(label, spec, result, {verbose = false} = {}) {
    const report = verifyJointLayout(spec, result);
    const passed = report.checks.filter((c) => c.ok).length;
    console.log(`\n几何检查 [${label}]: ${passed}/${report.checks.length} 项通过`);
    if (verbose) {
        for (const c of report.checks) {
            console.log(`  ${c.ok ? '✓' : '✗'} ${c.name}${c.detail ? `  — ${c.detail}` : ''}`);
        }
    } else if (!report.ok) {
        for (const c of report.checks.filter((c) => !c.ok)) {
            console.log(`  ✗ ${c.name} — ${c.detail}`);
        }
    }
    assert.ok(report.ok, `几何检查失败 [${label}]:\n${report.errors.join('\n')}`);
    return report;
}

// ---------------------------------------------------------------------------
// 场景一：多材质关联图集；横向最严留边来自低分辨率，纵向来自高分辨率
// ---------------------------------------------------------------------------

const specA = {
    base: {width: 600, height: 600},
    channels: [
        {id: 'albedo', label: '底色 / base color', scale: 2, blockW: 1, blockH: 1},
        {id: 'normal', label: '法线 / BC5', scale: 1, blockW: 4, blockH: 4},
        {id: 'roughness', label: '粗糙度 / ASTC 6x5 风格', scale: 1, blockW: 6, blockH: 5},
    ],
    materials: [
        {
            id: 'mat_hero', width: 200, height: 160, rotatable: false,
            padding: {
                // 高分辨率底色页：纵向留边在基准坐标下最重
                albedo: {left: 4, right: 4, top: 24, bottom: 24},
                // 低分辨率法线页：横向留边在基准坐标下最重（20+12 通道像素
                // 除以 scale=1，相当于 32 个基准像素）
                normal: {left: 20, right: 12, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
        {
            id: 'mat_plank', width: 220, height: 80, rotatable: true,
            padding: {
                albedo: {left: 2, right: 2, top: 2, bottom: 2},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
        {
            id: 'mat_brick', width: 120, height: 120, rotatable: true,
            padding: {
                albedo: {left: 2, right: 2, top: 4, bottom: 4},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
        {
            id: 'mat_pipe', width: 60, height: 200, rotatable: true,
            padding: {
                albedo: {left: 2, right: 2, top: 2, bottom: 2},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
        {
            id: 'mat_trim', width: 96, height: 48, rotatable: false,
            padding: {
                albedo: {left: 2, right: 2, top: 2, bottom: 2},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
    ],
};

// 记录输入快照：联合放置不得改写字段或顺序（对照 potpack 会就地排序）。
const snapshotA = JSON.stringify(specA);
const channelOrderA = specA.channels.map((c) => c.id).join(',');
const materialOrderA = specA.materials.map((m) => m.id).join(',');

const resultA = packJointAtlases(specA);

printLayout('场景一：底色(2x) + 法线(4x4块) + 粗糙度(6x5块) 联合放置', specA, resultA);

// —— 校验题目要求的留边来源特征 ——
const hero = specA.materials[0];
assert.equal(hero.id, 'mat_hero');
const hLoad = {}; // 横向留边负荷，折算到基准像素：(L+R)/scale
const vLoad = {}; // 纵向留边负荷：(T+B)/scale
for (const ch of specA.channels) {
    const p = hero.padding[ch.id];
    hLoad[ch.id] = (p.left + p.right) / ch.scale;
    vLoad[ch.id] = (p.top + p.bottom) / ch.scale;
}
const hStrictId = Object.keys(hLoad).sort((a, b) => hLoad[b] - hLoad[a])[0];
const vStrictId = Object.keys(vLoad).sort((a, b) => vLoad[b] - vLoad[a])[0];
const hStrictCh = specA.channels.find((c) => c.id === hStrictId);
const vStrictCh = specA.channels.find((c) => c.id === vStrictId);
const minScale = Math.min(...specA.channels.map((c) => c.scale));
const maxScale = Math.max(...specA.channels.map((c) => c.scale));

console.log('\n留边权威分析（mat_hero，留边折算到基准像素 = 通道像素 / scale）:');
console.log('  通道        scale  横向(L+R)/s  纵向(T+B)/s');
for (const ch of specA.channels) {
    console.log(`  ${ch.id.padEnd(10)} ${String(ch.scale).padEnd(5)} ${String(hLoad[ch.id]).padEnd(12)} ${String(vLoad[ch.id]).padEnd(12)}`);
}
console.log(`  => 横向最严格留边来自 ${hStrictId} (scale=${hStrictCh.scale}, 最低分辨率=${minScale})`);
console.log(`  => 纵向最严格留边来自 ${vStrictId} (scale=${vStrictCh.scale}, 最高分辨率=${maxScale})`);
assert.equal(hStrictCh.scale, minScale, '横向最严格留边必须来自低分辨率通道');
assert.equal(vStrictCh.scale, maxScale, '纵向最严格留边必须来自高分辨率通道');

// 输入未被改写、顺序保持。
assert.equal(JSON.stringify(specA), snapshotA, 'packJointAtlases 改写了输入内容');
assert.equal(specA.channels.map((c) => c.id).join(','), channelOrderA);
assert.equal(specA.materials.map((m) => m.id).join(','), materialOrderA);
assert.deepEqual(resultA.placements.map((p) => p.id), materialOrderA.split(','),
    'placements 必须保持输入顺序');

// 场景一完整几何检查（每个通道的重合 / 网格 / 边界 / 互不重叠）。
checkGeometry('场景一', specA, resultA);

// 关键不变量的显式断言（不依赖 verifier 的结论）。
assert.equal(resultA.ok, true);
assert.deepEqual(resultA.failed, []);
const heroPlacement = resultA.placements.find((p) => p.id === 'mat_hero');
for (const ch of specA.channels) {
    const c = heroPlacement.channels[ch.id];
    assert.equal(c.content.x, heroPlacement.base.x * ch.scale);
    assert.equal(c.content.y, heroPlacement.base.y * ch.scale);
    assert.equal(c.content.w, heroPlacement.base.w * ch.scale);
    assert.equal(c.content.h, heroPlacement.base.h * ch.scale);
    assert.equal(c.occupied.x % ch.blockW, 0);
    assert.equal((c.occupied.x + c.occupied.w) % ch.blockW, 0);
    assert.equal(c.occupied.y % ch.blockH, 0);
    assert.equal((c.occupied.y + c.occupied.h) % ch.blockH, 0);
    assert.ok(c.occupied.x >= 0 && c.occupied.y >= 0);
    assert.ok(c.occupied.x + c.occupied.w <= specA.base.width * ch.scale);
    assert.ok(c.occupied.y + c.occupied.h <= specA.base.height * ch.scale);
}

// ---------------------------------------------------------------------------
// 对照：保留的原始 potpack 一次性接口，各通道分别打包后除比例
// ---------------------------------------------------------------------------

rule('对照：分别调用原始 potpack（底色层）再把坐标除以比例 —— 小层卡块');
{
    // 只把最高分辨率的底色层（含留边的尺寸）交给原 potpack；
    // potpack 会就地排序/增写 x,y，所以传入拷贝。
    const naiveBoxes = specA.materials.map((m) => {
        const p = m.padding.albedo;
        return {id: m.id, w: m.width * 2 + p.left + p.right, h: m.height * 2 + p.top + p.bottom};
    });
    const stats = potpack(naiveBoxes); // 原始一次性接口，行为保持不变
    console.log(`potpack(底色层) 容器 ${stats.w}x${stats.h}, fill=${stats.fill.toFixed(3)}`);

    let misaligned = 0;
    const examples = [];
    for (const b of naiveBoxes) {
        const m = specA.materials.find((mm) => mm.id === b.id);
        const pa = m.padding.albedo;
        // 底色打包框是“含留边框”的左上；还原内容原点后除以 scale=2 回到基准。
        const bx = (b.x + pa.left) / 2;
        const by = (b.y + pa.top) / 2;
        for (const ch of specA.channels.filter((c) => c.id !== 'albedo')) {
            const p = m.padding[ch.id];
            const cx = bx * ch.scale;
            const cy = by * ch.scale;
            const ox = Math.floor((cx - p.left) / ch.blockW) * ch.blockW;
            const oy = Math.floor((cy - p.top) / ch.blockH) * ch.blockH;
            const or = Math.ceil((cx + m.width * ch.scale + p.right) / ch.blockW) * ch.blockW;
            const ob = Math.ceil((cy + m.height * ch.scale + p.bottom) / ch.blockH) * ch.blockH;
            const ok = ox % ch.blockW === 0 && or % ch.blockW === 0 &&
                oy % ch.blockH === 0 && ob % ch.blockH === 0 && ox >= 0 && oy >= 0;
            if (!ok) {
                misaligned++;
                if (examples.length < 4) {
                    examples.push(`${m.id}/${ch.id}: 基准原点(${bx},${by}) -> 占用框${box({x: ox, y: oy, w: or - ox, h: ob - oy})}`);
                }
            }
        }
    }
    console.log(`分别打包再除比例后，法线/粗糙度出现 ${misaligned} 个不满足块网格或越界的通道项（示例）:`);
    for (const e of examples) console.log(`  ✗ ${e}`);
    console.log('结论：坐标相除无法同时满足各通道自己的块网格与留边；联合放置入口直接在基准锚点上');
    console.log('      逐通道计算网格对齐占用框并做跨通道耦合的碰撞检查。');
    assert.ok(misaligned > 0, '对照数据应能复现 naive 方案的对齐问题');
}

// ---------------------------------------------------------------------------
// 场景二：只能同向（统一 90°）旋转才放得下的固定页 + 逐通道几何检查
// ---------------------------------------------------------------------------

const specB = {
    base: {width: 240, height: 480}, // 窄高固定页
    channels: [
        {id: 'albedo', label: '底色 / 2x', scale: 2, blockW: 1, blockH: 1},
        {id: 'normal', label: '法线 / BC5 4x4', scale: 1, blockW: 4, blockH: 4},
        {id: 'roughness', label: '粗糙度 / 6x5', scale: 1, blockW: 6, blockH: 5},
    ],
    materials: [
        {
            // 长梁：未旋转 400 宽 > 基准页宽 240；旋转后 200x400 才进入页面。
            id: 'mat_beam', width: 400, height: 200, rotatable: true,
            padding: {
                albedo: {left: 8, right: 8, top: 8, bottom: 8},
                // 非对称留边，便于核对旋转方向：
                // CW 后应为 L=oldB=4, R=oldT=8, T=oldL=4, B=oldR=12
                normal: {left: 4, right: 12, top: 8, bottom: 4},
                // CW 后应为 L=oldB=2, R=oldT=10, T=oldL=6, B=oldR=12
                roughness: {left: 6, right: 12, top: 10, bottom: 2},
            },
        },
        {
            id: 'mat_rivet', width: 48, height: 48, rotatable: true,
            padding: {
                albedo: {left: 2, right: 2, top: 2, bottom: 2},
                normal: {left: 4, right: 4, top: 4, bottom: 4},
                roughness: {left: 6, right: 6, top: 5, bottom: 5},
            },
        },
    ],
};

const resultB = packJointAtlases(specB);
printLayout('场景二：固定窄页 —— 仅当所有通道同向 90° 旋转才放得下', specB, resultB);

// 详细的逐通道几何检查（打印 verifier 的每一条检查）。
checkGeometry('场景二（完整清单）', specB, resultB, {verbose: true});

// 针对梁材质的逐通道独立几何复核：重算旋转留边映射、内容重合、网格边、页界。
rule('场景二：mat_beam 逐通道几何复核（独立重算）');
{
    const beam = resultB.placements.find((p) => p.id === 'mat_beam');
    const beamSpec = specB.materials[0];
    assert.equal(beam.rotated, true, '梁必须以 90° 旋转放置');
    assert.deepEqual(beam.base, {x: 4, y: 6, w: 200, h: 400}); // 与算法输出一致的确定性锚点

    for (const ch of specB.channels) {
        const c = beam.channels[ch.id];
        const inputPad = beamSpec.padding[ch.id];
        const expectedPad = rotatePaddingCW(inputPad);
        const pageW = specB.base.width * ch.scale;
        const pageH = specB.base.height * ch.scale;

        const recomputedContent = {
            x: beam.base.x * ch.scale, y: beam.base.y * ch.scale,
            w: beam.base.w * ch.scale, h: beam.base.h * ch.scale,
        };
        const recomputedPadded = {
            x: recomputedContent.x - expectedPad.left,
            y: recomputedContent.y - expectedPad.top,
            w: recomputedContent.w + expectedPad.left + expectedPad.right,
            h: recomputedContent.h + expectedPad.top + expectedPad.bottom,
        };
        const recomputedOccupied = {
            x: Math.floor(recomputedPadded.x / ch.blockW) * ch.blockW,
            y: Math.floor(recomputedPadded.y / ch.blockH) * ch.blockH,
            w: Math.ceil((recomputedPadded.x + recomputedPadded.w) / ch.blockW) * ch.blockW -
               Math.floor(recomputedPadded.x / ch.blockW) * ch.blockW,
            h: Math.ceil((recomputedPadded.y + recomputedPadded.h) / ch.blockH) * ch.blockH -
               Math.floor(recomputedPadded.y / ch.blockH) * ch.blockH,
        };

        const edgeAligned =
            c.occupied.x % ch.blockW === 0 && (c.occupied.x + c.occupied.w) % ch.blockW === 0 &&
            c.occupied.y % ch.blockH === 0 && (c.occupied.y + c.occupied.h) % ch.blockH === 0;
        const inPage = c.occupied.x >= 0 && c.occupied.y >= 0 &&
            c.occupied.x + c.occupied.w <= pageW && c.occupied.y + c.occupied.h <= pageH;
        const containsPadding =
            c.occupied.x <= c.padded.x && c.occupied.y <= c.padded.y &&
            c.occupied.x + c.occupied.w >= c.padded.x + c.padded.w &&
            c.occupied.y + c.occupied.h >= c.padded.y + c.padded.h;

        console.log(`\n[${ch.id}] ${ch.label}`);
        console.log(`  输入留边(未旋转)            : ${padStr(inputPad)}`);
        console.log(`  CW 旋转后期望留边           : ${padStr(expectedPad)}`);
        console.log(`  输出有效留边                : ${padStr(c.padding)}  ${
            JSON.stringify(c.padding) === JSON.stringify(expectedPad) ? '✓ 旋转一致' : '✗ 留边旋转错误'}`);
        console.log(`  内容框 输出=${box(c.content)} 重算=${box(recomputedContent)}  ${
            JSON.stringify(c.content) === JSON.stringify(recomputedContent) ? '✓ 等于基准框×scale' : '✗'}`);
        console.log(`  占用框 输出=${box(c.occupied)} 重算=${box(recomputedOccupied)}  ${
            JSON.stringify(c.occupied) === JSON.stringify(recomputedOccupied) ? '✓ 向外网格吸附' : '✗'}`);
        console.log(`  压缩网格 ${ch.blockW}x${ch.blockH} 四边对齐: ${edgeAligned ? '✓' : '✗'}`);
        console.log(`  页内 (页 ${pageW}x${pageH}): ${inPage ? '✓' : '✗'}`);
        console.log(`  占用框包含内容+留边         : ${containsPadding ? '✓' : '✗'}`);
        console.log(`  该通道 UV ${uvRange(c.uv)}  vs 共同 UV ${uvRange(beam.uv)}  ${
            c.uv.u0 === beam.uv.u0 && c.uv.v0 === beam.uv.v0 &&
            c.uv.u1 === beam.uv.u1 && c.uv.v1 === beam.uv.v1 ? '✓' : '✗'}`);

        assert.deepEqual(c.padding, expectedPad, `${ch.id}: 留边未随统一旋转转动`);
        assert.deepEqual(c.content, recomputedContent, `${ch.id}: 内容框未与基准重合`);
        assert.deepEqual(c.occupied, recomputedOccupied, `${ch.id}: 占用框网格吸附错误`);
        assert.ok(edgeAligned, `${ch.id}: 占用边界未对齐压缩网格`);
        assert.ok(inPage, `${ch.id}: 占用框越出页界`);
        assert.ok(containsPadding, `${ch.id}: 占用框未包含留边`);
    }

    // 两材质在每个通道上的占用框互不重叠（verifier 已查，这里再显式断言）。
    const rivet = resultB.placements.find((p) => p.id === 'mat_rivet');
    for (const ch of specB.channels) {
        const a = beam.channels[ch.id].occupied;
        const b = rivet.channels[ch.id].occupied;
        const overlap = !(a.x + a.w <= b.x || b.x + b.w <= a.x ||
                          a.y + a.h <= b.y || b.y + b.h <= a.y);
        assert.ok(!overlap, `${ch.id}: beam 与 rivet 占用框重叠`);
        console.log(`  非重叠 [${ch.id}]: beam=${box(a)} rivet=${box(b)} ✓`);
    }
}

// —— 反证：同一固定页禁止转向时，梁必然放置失败，返回其 ID ——
{
    const specBNoRotation = {
        ...specB,
        materials: specB.materials.map((m) => ({
            ...m,
            rotatable: false,
            padding: Object.fromEntries(
                Object.entries(m.padding).map(([cid, p]) => [cid, {...p}])),
        })),
    };
    const resultNoRot = packJointAtlases(specBNoRotation);
    console.log(`\n反证（全部 rotatable=false）: ok=${resultNoRot.ok}, failed=[${resultNoRot.failed.join(', ')}], ` +
        `已放置=[${resultNoRot.placements.map((p) => p.id).join(', ')}]`);
    assert.equal(resultNoRot.ok, false);
    assert.deepEqual(resultNoRot.failed, ['mat_beam']);
    assert.equal(resultNoRot.placements.find((p) => p.id === 'mat_beam'), undefined);
    // 原始 specB 未被这次反证改写。
    assert.equal(specB.materials[0].rotatable, true);
    console.log('✓ 未旋转时 mat_beam 内容宽 400 > 基准页宽 240，确实无法放置；' +
        '只有所有通道同向 90° 旋转的联合布局可行。');
}

rule('全部示例检查通过 ✔  joint atlas example OK');
console.log('已打印：场景一每层内容框/占用框/共同 UV 与留边权威分析；');
console.log('       场景二旋转页每个通道的旋转留边、重合、网格、页界、非重叠几何检查。');
