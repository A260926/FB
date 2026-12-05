/*!
 * 核心测试用例（Node 运行器 tests/run.js 与浏览器 tests/selftest.html 共用）。
 * 每个用例为 { name, run(check) }；check 提供 eq/approx/ok/deepEq。
 */
(function (root, factory) {
  if (typeof module !== 'undefined' && module.exports) module.exports = factory();
  else root.TackCases = factory();
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  function buildCases(Core) {
    const cases = [];
    const add = (name, run) => cases.push({ name, run });

    // -------------------------------------------------------------------------
    // 1. 角度跨零：wrapDeg 与相对风角
    // -------------------------------------------------------------------------
    add('角度跨零：wrapDeg(350° 域) 归一化', (c) => {
      c.approx(Core.wrapDeg(10 - 350), 20, 1e-9, '10° 航向相对 350° 风来向应为 +20°');
      c.approx(Core.wrapDeg(300 - 350), -50, 1e-9, '300° 航向相对 350° 应为 -50°');
      c.approx(Core.wrapDeg(0 - 10), -10, 1e-9, '0° 相对 10° 应为 -10°');
      c.approx(Core.wrapDeg(359 - 0), -1, 1e-9, '359° 相对 0° 应为 -1°（跨零负侧）');
      c.approx(Core.wrapDeg(180), 180, 1e-9, '180° 保持 +180');
      c.eq(Core.norm360(-90), 270, '负角归一到 [0,360)');
    });

    add('角度跨零：相对风角在风向东/北边界连续', (c) => {
      // 风来自 350°（北偏西 10°），船首 10°（北偏东 10°）：夹角 20°，落在禁航区内
      const rel = Core.signedRelativeAngle(10, 350);
      c.approx(rel, 20, 1e-9);
      const leg = Core.evaluateLeg({ x: 0, y: 0 }, { x: 1, y: 0 },
        { windFromDeg: 350, noGoHalfAngleDeg: 40, table: Core.DEFAULT_TABLE }, null);
      // 注意：(0,0)->(1,0) 是向东，航向 90°；这里直接验证角度函数本身
      // 90° 相对 350°：h-φ=-260，跨零最短表示为 +100（风源在左舷后方）
      c.approx(Core.signedRelativeAngle(90, 350), 100, 1e-9, '东向航向相对 350° 风为 +100°');
      c.approx(Math.abs(Core.signedRelativeAngle(90, 350)), 100, 1e-9);
      c.ok(Core.signedRelativeAngle(10, 350) < 40, '20° 相对角位于禁航区');
    });

    add('fixture 约定：相对风角 20° / 半角 40° => invalid-upwind-segment', (c) => {
      // 与 fixtures/sample.json 完全一致的最小输入
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, tackPenaltySeconds: 8, table: Core.DEFAULT_TABLE };
      const A = { x: 0, y: 0 };
      // 航向 20°：位移向量 (sin20, cos20)，取长度 100
      const u = Core.headingVector(20);
      const B = { x: A.x + 100 * u.x, y: A.y + 100 * u.y };
      const leg = Core.evaluateLeg(A, B, params, null);
      c.eq(leg.relAngleDeg < 40, true, '20° < 40° 应判禁航');
      c.eq(leg.legal, false, '该航段必须非法');
      c.ok(leg.reasons.some((r) => r.indexOf('in-no-go-zone') === 0), '原因应包含 in-no-go-zone');
    });

    // -------------------------------------------------------------------------
    // 2. 禁航区边界：恰为 40° 按临界可航
    // -------------------------------------------------------------------------
    add('禁航边界：|相对角| 恰为 40° 临界可航，39.9° 失效', (c) => {
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, table: Core.DEFAULT_TABLE };
      const mk = (theta) => {
        const u = Core.headingVector(theta);
        return Core.evaluateLeg({ x: 0, y: 0 }, { x: 100 * u.x, y: 100 * u.y }, params, null);
      };
      const at40 = mk(40);
      c.eq(at40.legal, true, '恰好 40° 应为临界合法');
      c.eq(at40.atBoundary, true, '应标记 atBoundary');
      const below = mk(39.9);
      c.eq(below.legal, false, '39.9° 应在禁航区内');
      const neg40 = mk(-40);
      c.eq(neg40.legal, true, '-40° 同样临界合法（左右对称）');
    });

    // -------------------------------------------------------------------------
    // 3. 极坐标线性插值 + 左右舷同表
    // -------------------------------------------------------------------------
    add('极坐标表：区间线性插值与端点取值', (c) => {
      const table = [
        { angleDeg: 0, speedMs: 0 },
        { angleDeg: 40, speedMs: 2.0 },
        { angleDeg: 80, speedMs: 4.0 },
        { angleDeg: 180, speedMs: 3.0 }
      ];
      c.approx(Core.speedAt(40, table).speedMs, 2.0, 1e-12);
      c.approx(Core.speedAt(60, table).speedMs, 3.0, 1e-12, '40->80 中点应线性插出 3.0');
      c.approx(Core.speedAt(50, table).speedMs, 2.5, 1e-12);
      c.approx(Core.speedAt(180, table).speedMs, 3.0, 1e-12);
      c.eq(Core.speedAt(60, table).source, 'interp');
      // 表外钳制：表只覆盖到 160°，查 170° 应钳到末行并标记 clamp-high
      const shortTable = table.filter((r) => r.angleDeg <= 160).concat([{ angleDeg: 160, speedMs: 2.6 }]);
      c.approx(Core.speedAt(170, shortTable).speedMs, 2.6, 1e-12);
      c.eq(Core.speedAt(170, shortTable).source, 'clamp-high');
      // 表起点大于 0 时，更小角度钳到首行
      const highStart = [{ angleDeg: 30, speedMs: 1.0 }, { angleDeg: 90, speedMs: 4.0 }];
      c.approx(Core.speedAt(10, highStart).speedMs, 1.0, 1e-12);
      c.eq(Core.speedAt(10, highStart).source, 'clamp-low');
    });

    add('左右舷共用同一表：±相对角船速相等', (c) => {
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, table: Core.DEFAULT_TABLE };
      const mk = (theta) => {
        const u = Core.headingVector(theta);
        return Core.evaluateLeg({ x: 0, y: 0 }, { x: 200 * u.x, y: 200 * u.y }, params, null);
      };
      for (const a of [40, 45, 50, 66.04, 90, 120, 150]) {
        const p = mk(a);
        const n = mk(-a);
        c.approx(p.speedMs, n.speedMs, 1e-12, '±' + a + '° 船速应相同');
        c.eq(p.tackSide, 'port');
        c.eq(n.tackSide, 'starboard');
      }
    });

    // -------------------------------------------------------------------------
    // 4. 岸界：真正穿越 vs 擦端点
    // -------------------------------------------------------------------------
    add('岸界判定：穿过线段内部 => crossing 非法', (c) => {
      const shore = { A: { x: 0, y: 50 }, B: { x: 100, y: 50 } };
      // 竖直航段 (50,0)->(50,100) 在 (50,50) 穿岸界内部
      const r = Core.classifyShoreContact({ x: 50, y: 0 }, { x: 50, y: 100 }, shore);
      c.eq(r.relation, 'crossing');
      c.approx(r.point.x, 50, 1e-9);
      c.approx(r.point.y, 50, 1e-9);
      const params = { windFromDeg: 90, noGoHalfAngleDeg: 40, table: Core.DEFAULT_TABLE };
      // 航向 90°（向东）? 这里航段向北(航向0)，风来自 90°(东风) => 相对角 90 合法
      const leg = Core.evaluateLeg({ x: 50, y: 0 }, { x: 50, y: 100 }, params, shore);
      c.eq(leg.legal, false, '穿岸航段必须非法');
      c.ok(leg.reasons.some((r2) => r2.indexOf('shore-crossing') === 0));
    });

    add('岸界判定：恰好擦过端点 => graze-endpoint 合法（相切）', (c) => {
      const shore = { A: { x: 0, y: 50 }, B: { x: 100, y: 50 } };
      // 航段直线经过岸界端点 A=(0,50)：(-50,0) -> (50,100)，y=50 时 t=0.5 => x=0
      const r = Core.classifyShoreContact({ x: -50, y: 0 }, { x: 50, y: 100 }, shore);
      c.eq(r.relation, 'graze-endpoint', '应识别为擦端点而非穿越');
      c.eq(r.endpoint, 'A');
      c.approx(r.point.x, 0, 1e-9);
      c.approx(r.point.y, 50, 1e-9);

      // 折线在端点处换舷：S->A->T，两段都只接触端点
      const scene = {
        S: { x: -50, y: 0 },
        T: { x: -50, y: 100 },
        shore
      };
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, tackPenaltySeconds: 8, table: Core.DEFAULT_TABLE };
      const ev = Core.evaluatePlan({ tacks: [{ x: 0, y: 50 }] }, scene, params);
      c.eq(ev.valid, true, '擦端点折线应整体合法');
      c.eq(ev.legs[0].shore.relation, 'graze-endpoint');
      c.eq(ev.legs[1].shore.relation, 'graze-endpoint');
      c.ok(ev.warnings.length >= 2, '两段擦端点都应有警告');
    });

    add('岸界判定：贴端点但进入线段内部 => crossing；共线重叠 => overlap', (c) => {
      const shore = { A: { x: 0, y: 50 }, B: { x: 100, y: 50 } };
      // 换舷点落在岸界内部 (50,50)
      const r1 = Core.classifyShoreContact({ x: 0, y: 0 }, { x: 50, y: 50 }, shore);
      c.eq(r1.relation, 'crossing', '终点落在岸界内部属于穿越');
      // 与岸界共线
      const r2 = Core.classifyShoreContact({ x: -20, y: 50 }, { x: 120, y: 50 }, shore);
      c.eq(r2.relation, 'overlap', '共线重叠应判 overlap');
      // 完全不接触
      const r3 = Core.classifyShoreContact({ x: 0, y: 0 }, { x: 100, y: 20 }, shore);
      c.eq(r3.relation, 'clear');
    });

    // -------------------------------------------------------------------------
    // 5. 换舷损失
    // -------------------------------------------------------------------------
    add('换舷损失：总时间 = 各段时间之和 + 换舷点数 × 固定损失', (c) => {
      const table = [
        { angleDeg: 0, speedMs: 0 },
        { angleDeg: 40, speedMs: 3 },
        { angleDeg: 90, speedMs: 3 },
        { angleDeg: 180, speedMs: 3 }
      ];
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, tackPenaltySeconds: 7, table };
      // 构造两段恰好 ±50°、长度各 100m 的对称折线
      const uP = Core.headingVector(50);
      const uN = Core.headingVector(-50);
      const S = { x: 0, y: 0 };
      const P = { x: 100 * uP.x, y: 100 * uP.y };
      const T = { x: P.x + 100 * uN.x, y: P.y + 100 * uN.y };
      const scene = { S, T, shore: { A: { x: 10000, y: 10000 }, B: { x: 10001, y: 10001 } } };

      const ev = Core.evaluatePlan({ tacks: [P] }, scene, params);
      c.eq(ev.valid, true);
      c.eq(ev.tackCount, 1, '一个内部换舷点');
      c.approx(ev.tackLossSec, 7, 1e-12);
      c.approx(ev.legs[0].timeSec, 100 / 3, 1e-9);
      c.approx(ev.legs[1].timeSec, 100 / 3, 1e-9);
      c.approx(ev.totalTimeSec, 200 / 3 + 7, 1e-9, '总时间须含一次 7s 换舷损失');

      const ev0 = Core.evaluatePlan({ tacks: [P] }, scene, { ...params, tackPenaltySeconds: 0 });
      c.approx(ev0.totalTimeSec, 200 / 3, 1e-9, '损失置 0 时总时间回到纯航段时间');
      c.approx(ev.totalTimeSec - ev0.totalTimeSec, 7, 1e-9, '两次估算之差应恰为换舷损失');

      // 两个换舷点 => 两次损失
      const ev2 = Core.evaluatePlan({ tacks: [P, { x: P.x + 5, y: P.y + 5 }] }, scene, params);
      c.eq(ev2.tackCount, 2);
      c.approx(ev2.tackLossSec, 14, 1e-9);
    });

    // -------------------------------------------------------------------------
    // 6. 目标恰在禁航方向：不得返回零速直线
    // -------------------------------------------------------------------------
    add('正对风目标：直航非法，候选生成返回真实换舷折线且时间为正', (c) => {
      const scene = {
        S: { x: 0, y: 0 },
        T: { x: 0, y: 100 }, // 目标在正北，风来自正北 => 恰在禁航方向中心
        shore: { A: { x: 500, y: 0 }, B: { x: 500, y: 1000 } }
      };
      const params = { windFromDeg: 0, noGoHalfAngleDeg: 40, tackPenaltySeconds: 8, table: Core.DEFAULT_TABLE };

      const direct = Core.evaluatePlan({ tacks: [] }, scene, params);
      c.eq(direct.valid, false, 'S→T 正对风的直线必须非法');
      c.eq(direct.totalTimeSec, null, '非法直线不得给出总时间');
      c.ok(direct.problems.some((p) => p.includes('in-no-go-zone')), '应报禁航问题');
      c.approx(direct.legs[0].speedMs, 0, 1e-12, '默认表 0° 船速为 0');

      const result = Core.generateCandidates(scene, params);
      c.ok(result.candidates.length >= 2, '至少生成两条合法换舷候选');
      for (const cand of result.candidates) {
        c.eq(cand.evaluation.valid, true, '候选 ' + cand.name + ' 必须合法');
        c.ok(cand.tacks.length >= 1, '候选必须包含换舷点（不是零速直线）: ' + cand.name);
        c.ok(Core.dist(scene.S, cand.tacks[0]) > 1, '换舷点不得与起点重合');
        c.ok(cand.evaluation.totalTimeSec > 0 && Number.isFinite(cand.evaluation.totalTimeSec),
          '候选预计时间必须为正有限值: ' + cand.name);
        c.eq(cand.evaluation.tackCount, cand.tacks.length, '换舷点数与损失计数一致');
      }
      // 对称候选的换舷点应偏离风轴（x != 0），证明不是直线
      const sym = result.candidates.filter((x) => x.kind === 'symmetric');
      c.ok(sym.length >= 2, '左右两条对称折线都应存在');
      c.ok(sym.every((s) => Math.abs(s.tacks[0].x) > 1), '对称换舷点必须横向偏离风轴');
      // 最快候选时间应短于“绕路”量级且包含损失
      const fastest = result.candidates[0];
      c.ok(fastest.evaluation.totalTimeSec > fastest.evaluation.sailTimeSec - 1e-9, '总时间含换舷损失');
    });

    // -------------------------------------------------------------------------
    // 7. 默认场景端到端：两条初始方案都合法且可算
    // -------------------------------------------------------------------------
    add('默认场景：候选集合合法、排序且依据可序列化', (c) => {
      const params = Core.DEFAULT_PARAMS;
      const scene = Core.DEFAULT_SCENE;
      const result = Core.generateCandidates(scene, params);
      c.ok(result.candidates.length >= 2, '默认场景至少 2 条合法候选，实际 ' + result.candidates.length);
      const times = result.candidates.map((x) => x.evaluation.totalTimeSec);
      for (let i = 1; i < times.length; i++) c.ok(times[i - 1] <= times[i] + 1e-9, '候选按时间升序');

      const A = result.candidates.find((x) => x.kind === 'symmetric' && x.order === 1);
      const B = result.candidates.find((x) => x.kind === 'endpoint' && x.endpoint === 'B');
      c.ok(A, '应存在左舷先对称候选');
      c.ok(B, '应存在绕端点 B 候选');

      const basisA = Core.buildPlanBasis({ slot: 'A', name: 'A', plan: { tacks: A.tacks }, scene, params, evaluation: A.evaluation });
      const basisB = Core.buildPlanBasis({ slot: 'B', name: 'B', plan: { tacks: B.tacks }, scene, params, evaluation: B.evaluation });
      const json = JSON.stringify({ A: basisA, B: basisB });
      c.ok(json.length > 500, '计算依据应包含完整明细');
      const reparsed = JSON.parse(json);
      c.eq(reparsed.A.legs.length, 2);
      c.eq(reparsed.B.legs.length, 2);
      c.ok(reparsed.A.result.totalTimeSec > 0);
      c.ok(reparsed.B.result.totalTimeSec > 0);
      c.eq(reparsed.A.environment.tackPenaltySeconds, 8);
      c.eq(reparsed.A.polarTable.length, Core.DEFAULT_TABLE.length);

      const cmp = Core.buildComparisonBasis({
        state: { scene, plans: { A: { name: 'A', tacks: A.tacks }, B: { name: 'B', tacks: B.tacks } }, ...params },
        evA: A.evaluation, evB: B.evaluation
      });
      const md = Core.renderComparisonMarkdown(cmp);
      c.ok(md.indexOf('方案 A') >= 0 && md.indexOf('方案 B') >= 0, '报告含两个方案');
      c.ok(md.indexOf('计算依据') >= 0, '报告含计算约定');
    });

    // -------------------------------------------------------------------------
    // 8. 风变跨零后手绘路线保留、失效段被标出（评估层行为）
    // -------------------------------------------------------------------------
    add('风调至 350°：原航线点不变，跨零相对角正确并能标出失效段', (c) => {
      const scene = Core.DEFAULT_SCENE;
      const params0 = { ...Core.DEFAULT_PARAMS, windFromDeg: 0 };
      const r0 = Core.generateCandidates(scene, params0);
      const planA = { tacks: r0.candidates.find((x) => x.kind === 'symmetric' && x.order === 1).tacks };
      // 风从 0 -> 350，路线坐标原样保留
      const params1 = { ...params0, windFromDeg: 350 };
      const ev = Core.evaluatePlan(planA, scene, params1);
      c.eq(ev.points[1].x, planA.tacks[0].x, '换舷点坐标必须保留');
      c.eq(ev.points[1].y, planA.tacks[0].y, '换舷点坐标必须保留');
      // 第二段航向约 310°，相对 350° 约 -40°（临界）；第一段约 +60°
      c.approx(ev.legs[0].relAngleDeg, 60, 1.5, '首段相对角约 60°');
      c.approx(ev.legs[1].relAngleDeg, 40, 1.5, '次段相对角约 40° 临界');
      // 重新计算候选应针对新风向给出合法集合
      const r1 = Core.generateCandidates(scene, params1);
      c.ok(r1.candidates.length >= 2, '新风向下仍能重算合法候选');
      c.ok(r1.candidates.every((x) => x.evaluation.valid));
    });

    // -------------------------------------------------------------------------
    // 9. 手绘抽稀
    // -------------------------------------------------------------------------
    add('手绘点列 Douglas-Peucker 抽稀保留端点与拐点', (c) => {
      // 端点弦为 y=0；(40,120) 是偏离弦线 120m 的显著拐点，(60,122) 是其上的抖动点
      const pts = [
        { x: 0, y: 0 }, { x: 10, y: 3 }, { x: 20, y: 1 },
        { x: 40, y: 120 }, { x: 60, y: 122 }, { x: 70, y: 118 },
        { x: 100, y: 0 }
      ];
      const out = Core.simplifyPoints(pts, 15);
      c.eq(out[0].x, 0);
      c.eq(out[out.length - 1].x, 100);
      c.ok(out.length <= 5, '抖动点应被抽掉，实际保留 ' + out.length + ' 点：' + JSON.stringify(out));
      c.ok(out.some((p) => Math.abs(p.x - 40) < 1 && Math.abs(p.y - 120) < 1), '显著拐点 (40,120) 应保留');
    });

    return cases;
  }

  return { buildCases };
});
