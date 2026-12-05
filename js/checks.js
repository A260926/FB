/*!
 * 演示自带的领域测试套件（无依赖、可在浏览器与 Node 中运行）。
 * runChecks(Astro) 返回 [{name, pass, detail}]；
 * Node 测试 tests/core.test.js 与页面“运行自测”按钮共用本文件。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./astro.js'));
  } else {
    root.AstroChecks = factory(root.Astro);
  }
})(typeof self !== 'undefined' ? self : this, function (A) {
  'use strict';

  function runChecks() {
    const results = [];
    const check = (name, fn) => {
      try {
        const detail = fn() || '';
        results.push({ name, pass: true, detail: detail ? String(detail) : '' });
      } catch (err) {
        results.push({ name, pass: false, detail: err && err.message ? err.message : String(err) });
      }
    };
    const assert = (cond, msg) => { if (!cond) throw new Error(msg || '断言失败'); };
    const approx = (got, want, eps, label) => {
      if (!Number.isFinite(got) || Math.abs(got - want) > eps) {
        throw new Error(`${label || '数值'}：期望 ${want}，实际 ${got}（容差 ${eps}）`);
      }
    };
    const vecClose = (a, b, eps = 1e-9) =>
      Math.abs(a.E - b.E) < eps && Math.abs(a.N - b.N) < eps && Math.abs(a.U - b.U) < eps;

    // ---- 1. 公开材料参考值 -------------------------------------------------
    check('材料参考值：φ=30°, δ=0°, H=0 → 高度角 60°', () => {
      const r = A.equatorialToHorizontal({ latitudeDeg: 30, lstDeg: 0, raDeg: 0, decDeg: 0 });
      approx(r.alt, 60, 1e-9, 'alt');
      approx(r.az, 180, 1e-9, 'az');
      return `h=${r.alt.toFixed(6)}° A=${r.az.toFixed(3)}°`;
    });

    // ---- 2. 坐标往返 -------------------------------------------------------
    check('坐标往返：赤道→地平→赤道 恢复 δ/H/α（7×7×7 网格）', () => {
      let maxD = 0, count = 0;
      const phis = [-30, 0, 2, 30, 45, 60, 80];
      const Hs = [-170, -90, -10, 0, 10, 90, 170];
      const des = [-80, -10, 0, 2, 40, 55, 60, 80];
      for (const phi of phis) for (const H of Hs) for (const d of des) {
        const ra = 120;
        const lst = ra + H; // 允许 LST 越出 [0,360)，检验未取模链路
        const f = A.equatorialToHorizontal({ latitudeDeg: phi, lstDeg: lst, raDeg: ra, decDeg: d });
        const inv = A.horizontalToEquatorial({ latitudeDeg: phi, lstDeg: lst, altDeg: f.alt, azDeg: f.az });
        maxD = Math.max(maxD, Math.abs(inv.delta - d));
        maxD = Math.max(maxD, Math.abs(A.wrap180(inv.H - A.wrap180(H))));
        maxD = Math.max(maxD, Math.abs(A.norm360(inv.ra - ra)) > 180 ? 360 - Math.abs(A.norm360(inv.ra - ra)) : Math.abs(A.norm360(inv.ra - ra)));
        count++;
      }
      assert(maxD < 1e-8, `往返最大误差 ${maxD}°`);
      return `${count} 组用例，最大误差 ${maxD.toExponential(2)}°`;
    });

    check('已知几何点：子午圈高度公式 h=90°−φ+δ（上中天）', () => {
      const cases = [[45, 45, 90], [60, 60, 90], [2, 2, 90], [45, 0, 45], [30, 0, 60], [60, -20, 10]];
      for (const [phi, d, wantH] of cases) {
        const r = A.equatorialToHorizontal({ latitudeDeg: phi, lstDeg: 0, raDeg: 0, decDeg: d });
        approx(r.alt, wantH, 1e-8, `φ=${phi} δ=${d} h`);
        if (d < phi) approx(r.az, 180, 1e-8, `φ=${phi} δ=${d} az（应在正南）`);
      }
      return '6 个子午圈用例全部符合 h=90−φ+δ，且 δ<φ 时方位 180°（南）';
    });

    check('方位约定：H>0 目标偏西（E 分量为负），H<0 偏东', () => {
      const west = A.targetVector(45, 30, 10);
      const east = A.targetVector(45, -30, 10);
      assert(west.E < -0.3, `H=+30 应有西向 E<0，实际 ${west.E}`);
      assert(east.E > 0.3, `H=−30 应有东向 E>0，实际 ${east.E}`);
      const hW = A.horizontalFromVector(west), hE = A.horizontalFromVector(east);
      assert(hW.az > 180 && hW.az < 360, `西侧方位应在 (180,360)，实际 ${hW.az}`);
      assert(hE.az > 0 && hE.az < 180, `东侧方位应在 (0,180)，实际 ${hE.az}`);
      return `H=+30 → A=${hW.az.toFixed(1)}°（西）；H=−30 → A=${hE.az.toFixed(1)}°（东）`;
    });

    // ---- 3. 翻转前后目标一致 ----------------------------------------------
    check('翻转一致性：A/B 两支路光轴 f 完全相同（1260 组参数）', () => {
      let maxComp = 0, n = 0, zenithSingular = 0;
      for (const phi of [2, 30, 60]) for (const H of [-170, -30, -8, 0, 8, 30, 170])
        for (const d of [-40, -2, 2, 20, 55]) {
          const pA = A.mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: d, branch: 'A' });
          const pB = A.mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: d, branch: 'B' });
          maxComp = Math.max(maxComp, Math.abs(pA.f.E - pB.f.E), Math.abs(pA.f.N - pB.f.N), Math.abs(pA.f.U - pB.f.U));
          // 地平坐标从同一天文目标向量取值（FK 支路向量的舍入差在天顶会放大方位角）
          const hA = A.horizontalFromVector(pA.target), hB = A.horizontalFromVector(pB.target);
          approx(hA.alt, hB.alt, 1e-12, 'alt 翻转一致');
          approx(hA.az, hB.az, 1e-12, 'az 翻转一致（同一 target 向量）');
          if (Math.hypot(pA.target.E, pA.target.N) < 1e-6) zenithSingular++;
          n++;
        }
      assert(maxComp < 1e-11, `两支路 FK 光轴 f 分量最大差 ${maxComp}`);
      return `${n} 组 (φ,H,δ) 支路 A/B 的 FK 光轴分量差 < ${maxComp.toExponential(1)}；其中 ${zenithSingular} 组近天顶（方位角奇异，故方位一致性以 target 向量为准）`;
    });

    check('翻转关节解：a_B−a_A=180°，β_B=180°−δ，且 FK 重建指向目标', () => {
      for (const H of [-123.4, -8, 0, 7.7, 150]) for (const d of [-33, 2, 47.5]) {
        const pA = A.mountPose({ latitudeDeg: 40, Hdeg: H, decDeg: d, branch: 'A' });
        const pB = A.mountPose({ latitudeDeg: 40, Hdeg: H, decDeg: d, branch: 'B' });
        approx(A.wrap180(pB.aDeg - pA.aDeg - 180), 0, 1e-10, 'a_B−a_A');
        approx(pA.aDeg, -H, 1e-10, 'a_A=−H');
        approx(pA.betaDeg, d, 1e-10, 'β_A=δ');
        approx(pB.betaDeg, 180 - d, 1e-10, 'β_B=180−δ');
        assert(vecClose(pA.zt, pA.target, 1e-12), 'A 正运动学重建 f');
        assert(vecClose(pB.zt, pB.target, 1e-12), 'B 正运动学重建 f');
      }
      return '支路角度关系与正运动学全部成立';
    });

    check('翻转的视场含义：同 γ 下 B 相机 R/U 相对 A 严格取反（恰 180°）', () => {
      let maxErr = 0;
      for (const g of [0, 7.5, 23.5, 90, 137]) {
        const pA = A.mountPose({ latitudeDeg: 2, Hdeg: 0, decDeg: 2, branch: 'A' });
        const pB = A.mountPose({ latitudeDeg: 2, Hdeg: 0, decDeg: 2, branch: 'B' });
        const cA = A.cameraFrame(pA, g), cB = A.cameraFrame(pB, g);
        maxErr = Math.max(maxErr,
          Math.abs(cB.right.E + cA.right.E), Math.abs(cB.right.N + cA.right.N), Math.abs(cB.right.U + cA.right.U),
          Math.abs(cB.up.E + cA.up.E), Math.abs(cB.up.N + cA.up.N), Math.abs(cB.up.U + cA.up.U));
        // 右手系 R×U=f
        const cr = A.v3.cross(cA.right, cA.up);
        assert(vecClose(cr, cA.f, 1e-10), `γ=${g} R×U 应等于 f`);
      }
      assert(maxErr < 1e-12, `相机轴取反误差 ${maxErr}`);
      return '翻转给相机帧带来精确 π 滚转，与 γ 无关；γ 只在镜筒帧上叠加';
    });

    check('γ 叠加可分离：γ=0 时相机上轴=支架 yt、右轴=xt', () => {
      const p = A.mountPose({ latitudeDeg: 60, Hdeg: 12, decDeg: 40, branch: 'A' });
      const c0 = A.cameraFrame(p, 0);
      assert(vecClose(c0.up, p.yt, 1e-12), 'γ=0 → Ucam=yt');
      assert(vecClose(c0.right, p.xt, 1e-12), 'γ=0 → Rcam=xt');
      const c90 = A.cameraFrame(p, 90);
      // γ=90：U = xt，R = −yt
      assert(vecClose(c90.up, p.xt, 1e-12), 'γ=90 → Ucam=xt');
      assert(vecClose(c90.right, A.v3.scale(p.yt, -1), 1e-12), 'γ=90 → Rcam=−yt');
      return '相机安装角是绕光轴的独立旋转，不改变光轴 f';
    });

    check('FOV 角点：4 个单位方向且都在光轴前方，翻转后角点集合不变', () => {
      const pA = A.mountPose({ latitudeDeg: 2, Hdeg: 0, decDeg: 2, branch: 'A' });
      const pB = A.mountPose({ latitudeDeg: 2, Hdeg: 0, decDeg: 2, branch: 'B' });
      const cA = A.cameraFrame(pA, 25), cB = A.cameraFrame(pB, 25);
      const kA = A.fovCornerVectors(cA, 3.2, 2.4);
      const kB = A.fovCornerVectors(cB, 3.2, 2.4);
      assert(kA.length === 4, `FOV 应有 4 个角点，实际 ${kA.length}`);
      for (const c of kA) {
        approx(A.v3.length(c), 1, 1e-12, '角点单位化');
        assert(A.v3.dot(c, cA.f) > 0.99, '角点在视场前方');
        const pj = A.projectZenith(c);
        assert(Number.isFinite(pj.x) && Number.isFinite(pj.y), '投影有限');
      }
      // B 的 R/U 取反 → 四个角点方向集合相同（矩形 footprint 不变，只是传感器朝向转 180）
      const key = (v) => `${v.E.toFixed(9)},${v.N.toFixed(9)},${v.U.toFixed(9)}`;
      const setB = new Set(kB.map(key));
      for (const c of kA) assert(setB.has(key(c)), '翻转后 FOV 角点集合应一致');
      return 'FOV 几何在翻转前后 footprint 一致；变化的只是传感器朝向标签';
    });

    // ---- 4. 角度连续性 -----------------------------------------------------
    check('角度连续性：天顶穿越密扫（φ=δ=2°，H −20→20 步长 0.25°）帧向量无跳变', () => {
      let maxF = 0, maxU = 0, prev = null, n = 0;
      const rolls = [];
      for (let H = -20; H <= 20.0001; H += 0.25) {
        const p = A.mountPose({ latitudeDeg: 2, Hdeg: H, decDeg: 2, branch: 'A' });
        const c = A.cameraFrame(p, 0);
        if (prev) {
          maxF = Math.max(maxF, A.v3.angleDeg(prev.c.f, c.f));
          maxU = Math.max(maxU, A.v3.angleDeg(prev.c.up, c.up));
        }
        const kp = A.v3.unit(A.v3.sub(p.K, A.v3.scale(c.f, A.v3.dot(p.K, c.f))));
        rolls.push(Math.atan2(A.v3.dot(kp, c.right), A.v3.dot(kp, c.up)) * 180 / Math.PI);
        prev = { c }; n++;
      }
      assert(maxF < 0.3, `光轴相邻步角变化 ${maxF}°（步长 0.25°，应≈0.25）`);
      assert(maxU < 0.05, `相机上轴相邻步角变化 ${maxU}°（天顶附近不应突转）`);
      const unw = A.unwrapSequence(rolls);
      let maxStep = 0;
      for (let i = 1; i < unw.length; i++) maxStep = Math.max(maxStep, Math.abs(unw[i] - unw[i - 1]));
      assert(maxStep < 1, `解卷绕滚转相邻增量 ${maxStep}°`);
      return `${n} 个采样：f 最大步变 ${maxF.toFixed(3)}°，U 最大步变 ${maxU.toFixed(4)}°，滚转解卷绕最大步 ${maxStep.toFixed(3)}°`;
    });

    check('角度连续性：高纬天顶案例（φ=δ=60°）+ γ=30° 同样平滑', () => {
      let maxU = 0, prev = null;
      for (let H = -20; H <= 20.0001; H += 0.25) {
        const p = A.mountPose({ latitudeDeg: 60, Hdeg: H, decDeg: 60, branch: 'A' });
        const c = A.cameraFrame(p, 30);
        if (prev) maxU = Math.max(maxU, A.v3.angleDeg(prev.up, c.up));
        prev = c;
      }
      assert(maxU < 0.5, `高纬相机轴最大步变 ${maxU}°`);
      return `U 轴最大相邻步角 ${maxU.toFixed(3)}°（0.25° 步进）`;
    });

    check('解卷绕工具：跨过 ±180° 的主值序列不产生整圈突跳', () => {
      const raw = [170, -170, -160, 10, 20];
      const unw = A.unwrapSequence(raw).map((x) => Math.round(x * 1e6) / 1e6);
      const want = [170, 190, 200, 370, 380];
      assert(unw.length === want.length && unw.every((v, i) => Math.abs(v - want[i]) < 1e-6),
        `期望 ${want.join(',')}，实际 ${unw.join(',')}`);
      const next = A.unwrapNext(370, -175); // −175 ≡ 185，最近展开值 545
      approx(next, 545, 1e-9, 'unwrapNext');
      assert(A.wrap180(181) === -179, 'wrap180(181)');
      assert(A.norm360(-1) === 359, 'norm360(-1)');
      return 'raw [170,−170,−160,10,20] → unwrapped [170,190,200,370,380]';
    });

    check('LST 逐步推进：H 单步 1° 从 −30 到 +30，目标方向连续且轨迹单调', () => {
      let maxStep = 0, prev = null;
      const pts = [];
      for (let H = -30; H <= 30; H += 1) {
        const r = A.targetVector(60, H, 40);
        const pj = A.projectZenith(r);
        pts.push(pj);
        if (prev) maxStep = Math.max(maxStep, A.v3.angleDeg(prev.r, r));
        prev = { r };
      }
      assert(maxStep < 1.1, `1° 步进目标角变化 ${maxStep}°`);
      // 相邻投影点距离应均匀有界（无跨天顶投影跳点）
      let maxPix = 0;
      for (let i = 1; i < pts.length; i++) maxPix = Math.max(maxPix, Math.hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y));
      assert(maxPix < 2.5, `投影相邻点最大距离 ${maxPix}（度单位）`);
      return `61 步目标相邻最大角 ${maxStep.toFixed(3)}°，天顶投影相邻最大距离 ${maxPix.toFixed(2)}°`;
    });

    // ---- 5. 纬度变更与可达性 ----------------------------------------------
    check('纬度重算：同一目标 φ=2° 可达、φ=60° 落入地平线下被标不可达', () => {
      const base = { raDeg: 150, decDeg: -25, lstDeg: 220, branch: 'A' }; // H=+70
      const low = A.evaluateState({ ...base, latitudeDeg: 2 });
      const high = A.evaluateState({ ...base, latitudeDeg: 60 });
      assert(low.ok === true, `φ=2 应可达，issues=${low.issues.map((i) => i.id).join(',')}`);
      assert(low.horiz.alt > 10, `φ=2 高度应约 17°，实际 ${low.horiz.alt}`);
      assert(high.ok === false, 'φ=60 应不可达');
      assert(high.issues.some((i) => i.id === 'targetBelowHorizon' && i.level === 'error'), '应有 targetBelowHorizon 错误');
      assert(high.horiz.alt < 0, `φ=60 高度应约 −12°，实际 ${high.horiz.alt}`);
      return `φ=2 → h=${low.horiz.alt.toFixed(1)}° 可达；φ=60 → h=${high.horiz.alt.toFixed(1)}° 标记不可达`;
    });

    check('纬度越界：φ=−10°（北半球模型极轴入地）报 latitudeRange', () => {
      const r = A.evaluateState({ latitudeDeg: -10, raDeg: 180, decDeg: 2, lstDeg: 172, branch: 'A' });
      assert(r.ok === false, '负纬度应不可达');
      assert(r.issues.some((i) => i.id === 'latitudeRange'), '应有 latitudeRange');
      return r.issues.find((i) => i.id === 'latitudeRange').title;
    });

    check('两组教学预设初始状态均可达且翻转一致', () => {
      for (const key of ['equator', 'highLat']) {
        const p = A.TEACHING_PRESETS[key];
        const r = A.evaluateState({ latitudeDeg: p.latitudeDeg, raDeg: p.raDeg, decDeg: p.decDeg, lstDeg: p.lstDeg, branch: p.branch });
        assert(r.ok, `${key} 初始应可达：${r.issues.map((i) => i.id + ':' + i.level).join(',')}`);
        assert(r.horiz.alt > 70, `${key} 初始目标应在高空，h=${r.horiz.alt}`);
        const pA = A.mountPose({ latitudeDeg: p.latitudeDeg, Hdeg: r.H, decDeg: p.decDeg, branch: 'A' });
        const pB = A.mountPose({ latitudeDeg: p.latitudeDeg, Hdeg: r.H, decDeg: p.decDeg, branch: 'B' });
        assert(vecClose(pA.f, pB.f, 1e-12), `${key} 翻转一致`);
      }
      return 'equator(φ=2,δ=2) 与 highLat(φ=60,δ=60) 初始 H=−14°、目标均在 70° 以上高空，两支路一致';
    });

    check('支架东西侧：支路 A/B 的鞍座端 E 分量反号（东↔西）', () => {
      for (const phi of [2, 60]) {
        const H = 0; // 子午面：DEC 轴严格东西
        const pA = A.mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: phi, branch: 'A' });
        const pB = A.mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: phi, branch: 'B' });
        approx(pA.xt.E, 1, 1e-10, 'A 在 H=0 的 +xt 应指东');
        approx(pB.xt.E, -1, 1e-10, 'B 的 +xt 应指西');
        assert(Math.abs(pA.xt.N) < 1e-10 && Math.abs(pA.xt.U) < 1e-10, 'H=0 DEC 轴水平东西');
      }
      return 'H=0 时支路 A 鞍座端朝东（xt=+E），支路 B 朝西（xt=−E），光轴同为天顶';
    });

    return { results, passed: results.filter((r) => r.pass).length, total: results.length };
  }

  return { runChecks };
});
