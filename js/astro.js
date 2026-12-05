/*!
 * 德式赤道仪过中天翻转演示 —— 天文/支架运动学核心（无 DOM、无依赖）
 *
 * 坐标约定（与中文教学资料一致）：
 *  - 地面坐标系 ENU：E=东 (1,0,0)，N=北 (0,1,0)，U=天顶 (0,0,1)，右手系 E×N=U。
 *  - 纬度 φ（北纬为正）。本简化模型的德式赤道仪按北半球建模：
 *      极轴 K 指向北天极，K = (0, cosφ, sinφ)，仰角恰为 φ。
 *  - M：子午面内天赤道的上中天方向（φ>0 时朝南、仰角 90°−φ）：
 *      M = (0, −sinφ, cosφ)，且 K×M = J = (1,0,0) = 东。
 *  - 时角 H = 恒星时 θ − 赤经 α；H=0 为上中天，H 增大方向向西
 *    （目标向量中 H 项沿 M×K = −J = 西）。
 *  - 方位角 A 从北点向东量：N=0°、E=90°、S=180°、W=270°。
 *
 * 支架两支路（所有角度均为度；向量运算内部转弧度）：
 *  - 基准支架系 (J, K, M) 为右手系（J×K=M）。
 *  - RA 转角 a：绕 K 的右手转角，a=0 时 DEC 轴取向 J。
 *      壳体轴：xh = R_K(a)·J = cos a·J − sin a·M（DEC 轴有向 +端/鞍座端）
 *              zh = R_K(a)·M = cos a·M + sin a·J（DEC 零位的镜筒参考方向）
 *  - DEC 转角 β 按 f = cosβ·zh + sinβ·K 定义（从 zh 向 K 为正）。
 *  - 目标 (H, δ) 的两组解：
 *      支路 A（常规）：a_A = −H,        β_A = δ
 *      支路 B（翻转）：a_B = 180° − H,  β_B = 180° − δ
 *    两支路给出完全相同的光轴 f；支路 B 的支架框 (xt, yt) 相对 A 严格取反，
 *    即相机绕光轴恰好相差 180°，鞍座端换到 DEC 轴另一端（东/西侧互换）。
 *  - 相机安装角 γ 绕光轴 f 叠加：
 *      Ucam =  cosγ·yt + sinγ·xt   （传感器上轴）
 *      Rcam = −sinγ·yt + cosγ·xt   （传感器右轴）
 *    满足 Rcam × Ucam = f。
 *
 * 该文件同时以 UMD 暴露给浏览器（window.Astro）和 Node（module.exports），
 * 供页面与 node:test 共用同一套实现。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.Astro = factory();
  }
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';

  const D2R = Math.PI / 180;
  const R2D = 180 / Math.PI;

  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const rad = (d) => d * D2R;
  const deg = (r) => r * R2D;

  /** 归一化到 [0,360) */
  function norm360(d) {
    let x = d % 360;
    if (x < 0) x += 360;
    return x;
  }

  /** 归一化到 (−180, 180] */
  function wrap180(d) {
    const x = norm360(d);
    return x > 180 ? x - 360 : x;
  }

  /**
   * 解卷绕序列：首值原样保留，后续值选择与上一个“已展开值”最接近的等价角。
   * 用于角度读数/滚转跟踪，避免 atan2 主值在 ±180° 处产生整圈突跳。
   */
  function unwrapSequence(values) {
    const out = [];
    let prev = null;
    for (const v of values) {
      if (prev === null) {
        out.push(v);
        prev = v;
      } else {
        out.push(unwrapNext(prev, v));
        prev = out[out.length - 1];
      }
    }
    return out;
  }

  /** 给定上一个已展开角 prevUnwrapped 与新的主值 principal，返回连续的新展开角 */
  function unwrapNext(prevUnwrapped, principal) {
    let k = Math.round((prevUnwrapped - principal) / 360);
    return principal + 360 * k;
  }

  function fmtDeg(d, digits = 1) {
    const v = Number(d);
    if (!Number.isFinite(v)) return '—';
    return v.toFixed(digits) + '°';
  }

  /** 度 → 时/分（赤经、恒星时按 15°/h） */
  function degToHours(degVal) {
    return norm360(degVal) / 15;
  }

  function formatHMS(degVal, withSeconds = true) {
    const totalHours = norm360(degVal) / 15;
    let h = Math.floor(totalHours);
    let m = Math.floor((totalHours - h) * 60);
    let s = Math.round(((totalHours - h) * 60 - m) * 60);
    if (s === 60) { s = 0; m += 1; }
    if (m === 60) { m = 0; h = (h + 1) % 24; }
    const base = `${h}h ${String(m).padStart(2, '0')}m`;
    return withSeconds ? `${base} ${String(s).padStart(2, '0')}s` : base;
  }

  // ---- 三维向量（分量名 E/N/U） -------------------------------------------

  const v3 = {
    add: (a, b) => ({ E: a.E + b.E, N: a.N + b.N, U: a.U + b.U }),
    sub: (a, b) => ({ E: a.E - b.E, N: a.N - b.N, U: a.U - b.U }),
    scale: (a, k) => ({ E: a.E * k, N: a.N * k, U: a.U * k }),
    dot: (a, b) => a.E * b.E + a.N * b.N + a.U * b.U,
    cross: (a, b) => ({
      E: a.N * b.U - a.U * b.N,
      N: a.U * b.E - a.E * b.U,
      U: a.E * b.N - a.N * b.E,
    }),
    length: (a) => Math.hypot(a.E, a.N, a.U),
    unit(a) {
      const l = Math.hypot(a.E, a.N, a.U);
      if (l < 1e-12) return { E: 0, N: 0, U: 0 };
      return { E: a.E / l, N: a.N / l, U: a.U / l };
    },
    angleDeg(a, b) {
      const c = clamp(v3.dot(v3.unit(a), v3.unit(b)), -1, 1);
      return deg(Math.acos(c));
    },
    /** 绕单位轴 axis 右手旋转 angleRad（Rodrigues） */
    rotateAxis(v, axis, angleRad) {
      const c = Math.cos(angleRad), s = Math.sin(angleRad);
      const dot = v3.dot(axis, v);
      const cr = v3.cross(axis, v);
      return v3.add(
        v3.add(v3.scale(v, c), v3.scale(cr, s)),
        v3.scale(axis, dot * (1 - c))
      );
    },
  };

  /** 站点赤道基准架（K 极轴 / M 子午赤道方向 / J=K×M 向东） */
  function siteBasis(latitudeDeg) {
    const p = rad(latitudeDeg);
    const sp = Math.sin(p), cp = Math.cos(p);
    const K = { E: 0, N: cp, U: sp };
    const M = { E: 0, N: -sp, U: cp };
    const J = v3.cross(K, M); // 恒为 (1,0,0)
    return { K, M, J, sinPhi: sp, cosPhi: cp };
  }

  /**
   * 由时角 H（度，可超过 ±180，三角函数周期）与赤纬 δ 求目标单位方向（ENU）。
   * r = cosδ·(cosH·M − sinH·J) + sinδ·K
   */
  function targetVector(latitudeDeg, Hdeg, decDeg) {
    const { K, M, J } = siteBasis(latitudeDeg);
    const H = rad(Hdeg), d = rad(decDeg);
    const cH = Math.cos(H), sH = Math.sin(H);
    const cd = Math.cos(d), sd = Math.sin(d);
    const equatorial = v3.scale(v3.add(v3.scale(M, cH), v3.scale(J, -sH)), cd);
    return v3.unit(v3.add(equatorial, v3.scale(K, sd)));
  }

  /** 单位方向 → 高度角 h 与方位角 A（A 从北向东，[0,360)） */
  function horizontalFromVector(r) {
    const alt = deg(Math.asin(clamp(r.U, -1, 1)));
    const az = norm360(deg(Math.atan2(r.E, r.N)));
    return { alt, az };
  }

  /** 地平坐标 → ENU 向量 */
  function vectorFromHorizontal(altDeg, azDeg) {
    const a = rad(altDeg), A = rad(azDeg);
    return {
      E: Math.cos(a) * Math.sin(A),
      N: Math.cos(a) * Math.cos(A),
      U: Math.sin(a),
    };
  }

  /**
   * 完整 赤道(θ,α,δ) → 地平(h,A)。
   * 入参 lstDeg/raDeg 可用任意实数（内部按周期处理）；返回 H 主值与未取模原始差。
   */
  function equatorialToHorizontal(input) {
    const { latitudeDeg, lstDeg, raDeg, decDeg } = input;
    const Hraw = lstDeg - raDeg;
    const H = wrap180(Hraw);
    const r = targetVector(latitudeDeg, Hraw, decDeg);
    const { alt, az } = horizontalFromVector(r);
    return { H, Hraw, alt, az, r };
  }

  /** ENU 向量 → 赤道 (δ, H, α)，需要恒星时以恢复赤经 */
  function vectorToEquatorial(input) {
    const { latitudeDeg, lstDeg, r } = input;
    const { K, M } = siteBasis(latitudeDeg);
    const delta = deg(Math.asin(clamp(v3.dot(r, K), -1, 1)));
    const x = v3.dot(r, M);                 // cosδ·cosH
    const y = v3.dot(r, v3.cross(M, K));    // cosδ·sinH（M×K = −J = 向西）
    const H = wrap180(deg(Math.atan2(y, x)));
    const ra = norm360(lstDeg - H);
    return { delta, H, ra, r };
  }

  /** 地平 (h,A) + 恒星时 → 赤道 (α,δ,H)（坐标往返测试用） */
  function horizontalToEquatorial(input) {
    const r = vectorFromHorizontal(input.altDeg, input.azDeg);
    return vectorToEquatorial({
      latitudeDeg: input.latitudeDeg,
      lstDeg: input.lstDeg,
      r,
    });
  }

  /**
   * 由任意关节角 (a, β) 正向构建支架/镜筒框架。
   * 返回的 xt=DEC 轴有向 +端（鞍座侧），yt=镜筒参考轴，zt=f=光轴。
   * 翻转动画在两支路解之间插值时也走这里，保证姿态始终满足同一套运动学。
   */
  function poseFromJoints(input) {
    const { latitudeDeg, aDeg, betaDeg } = input;
    const { K, M, J } = siteBasis(latitudeDeg);
    const a = rad(aDeg), b = rad(betaDeg);
    const ca = Math.cos(a), sa = Math.sin(a);
    const cb = Math.cos(b), sb = Math.sin(b);

    // RA 壳体（绕 K 右手转 a）
    const xt = v3.unit(v3.add(v3.scale(J, ca), v3.scale(M, -sa))); // DEC 轴 +x
    const zh = v3.unit(v3.add(v3.scale(M, ca), v3.scale(J, sa)));  // DEC 零位参考

    // DEC 旋转 β 后的镜筒框
    const yt = v3.unit(v3.add(v3.scale(K, cb), v3.scale(zh, -sb)));
    const f = v3.unit(v3.add(v3.scale(zh, cb), v3.scale(K, sb)));

    // 校验右手系 xt × yt = f（数值上由构造保证）
    return {
      latitudeDeg,
      aDeg,
      betaDeg,
      K, M, J,
      xh: xt, zh,
      xt, yt, zt: f, f,
    };
  }

  /**
   * 求目标 (H,δ) 在指定支路下的完整装置姿态（两组解之一）。
   * branch: 'A' 常规解 / 'B' 中天翻转解。
   */
  function mountPose(input) {
    const { latitudeDeg, Hdeg, decDeg } = input;
    const branch = input.branch === 'B' ? 'B' : 'A';
    let aDeg, betaDeg;
    if (branch === 'A') {
      aDeg = -Hdeg;
      betaDeg = decDeg;
    } else {
      aDeg = 180 - Hdeg;
      betaDeg = 180 - decDeg;
    }
    const pose = poseFromJoints({ latitudeDeg, aDeg, betaDeg });
    pose.branch = branch;
    pose.Hdeg = Hdeg;
    pose.decDeg = decDeg;
    pose.target = targetVector(latitudeDeg, Hdeg, decDeg);
    return pose;
  }

  /**
   * 相机/传感器框架：在镜筒框上叠加相机安装角 γ。
   * 返回 right（传感器右轴）、up（传感器上轴）、f（光轴）。
   */
  function cameraFrame(pose, gammaDeg) {
    const g = rad(gammaDeg);
    const cg = Math.cos(g), sg = Math.sin(g);
    const { xt, yt, f } = pose;
    const up = v3.unit(v3.add(v3.scale(yt, cg), v3.scale(xt, sg)));
    const right = v3.unit(v3.add(v3.scale(yt, -sg), v3.scale(xt, cg)));
    return { f, right, up, gammaDeg: gammaDeg };
  }

  /** 矩形视场的四个天空方向角点（直线投影，半宽取 tan(FOV/2)） */
  function fovCornerVectors(cam, fovWidthDeg, fovHeightDeg) {
    const tx = Math.tan(rad(fovWidthDeg / 2));
    const ty = Math.tan(rad(fovHeightDeg / 2));
    const corners = [];
    for (const sx of [-1, 1]) {
      for (const sy of [-1, 1]) {
        const v = v3.add(cam.f, v3.add(v3.scale(cam.right, sx * tx), v3.scale(cam.up, sy * ty)));
        corners.push(v3.unit(v));
      }
    }
    // 顺序：(R-,U-) (R-,U+) (R+,U-) (R+,U+)
    return corners;
  }

  /**
   * 天顶等距（azimuthal equidistant）投影：返回以“天顶距度数”为单位的平面坐标，
   * x 向东为正、y 向南为正（SVG 屏幕 y 向下时直接用 y）。
   * 天顶处 rh=0 时坐标收敛到 (0,0)，不会因方位角奇异产生跳变。
   */
  function projectZenith(r) {
    const z = deg(Math.acos(clamp(r.U, -1, 1)));
    const rh = Math.hypot(r.E, r.N);
    if (rh < 1e-10) return { x: 0, y: 0, z };
    return { x: (z * r.E) / rh, y: (z * r.N) / rh, z };
  }

  /** 简化支架模型的示意尺寸（单位为任意场景单位，仅用于绘图与净空检查） */
  const MODEL_DIMS = {
    pierHeight: 1.2,    // 墩顶 P 的高度
    raLength: 1.5,      // 极轴 P→C 长度
    decHalf: 1.0,       // DEC 轴半长
    saddleOffset: 0.78, // 鞍座/镜筒中心距 C 沿 +xt 的距离
    tubeHalf: 0.7,      // 镜筒半长
    camLength: 0.24,    // 后端相机长度
    camRadius: 0.06,    // 相机半厚（净空用）
    tubeRadius: 0.1,    // 镜筒半径（净空用）
    cwStart: 0.72,      // 重锤杆起点（C − cwStart·xt）
    cwEnd: 1.62,        // 重锤杆末端
    weight1: 1.15,      // 重锤 1 中心距
    weight2: 1.5,       // 重锤 2 中心距
    weightRadius: 0.17,
    groundRadius: 3.6,
  };

  /** 由姿态计算简化模型各关键世界点（绘图与净空检查共用） */
  function modelPoints(pose, dims = MODEL_DIMS) {
    const P = { E: 0, N: 0, U: dims.pierHeight };
    const C = v3.add(P, v3.scale(pose.K, dims.raLength));
    const S = v3.add(C, v3.scale(pose.xt, dims.saddleOffset)); // 镜筒中心/鞍座
    const tubeFront = v3.add(S, v3.scale(pose.f, dims.tubeHalf));
    const tubeRear = v3.sub(S, v3.scale(pose.f, dims.tubeHalf));
    const camBack = v3.sub(S, v3.scale(pose.f, dims.tubeHalf + dims.camLength));
    const cwA = v3.sub(C, v3.scale(pose.xt, dims.cwStart));
    const cwB = v3.sub(C, v3.scale(pose.xt, dims.cwEnd));
    const w1 = v3.sub(C, v3.scale(pose.xt, dims.weight1));
    const w2 = v3.sub(C, v3.scale(pose.xt, dims.weight2));
    return { P, C, S, tubeFront, tubeRear, camBack, cwA, cwB, weights: [w1, w2] };
  }

  /** 简化净空检查：镜筒后端/相机/重锤相对地面 U=0 的余量（仅作教学提示） */
  function clearanceReport(pose, dims = MODEL_DIMS) {
    const pts = modelPoints(pose, dims);
    const parts = [
      { id: 'tubeRear', name: '镜筒后端', p: pts.tubeRear, radius: dims.tubeRadius },
      { id: 'camBack', name: '相机后端', p: pts.camBack, radius: dims.camRadius },
      { id: 'weight1', name: '重锤①', p: pts.weights[0], radius: dims.weightRadius },
      { id: 'weight2', name: '重锤②', p: pts.weights[1], radius: dims.weightRadius },
      { id: 'cwEnd', name: '重锤杆端', p: pts.cwB, radius: 0.05 },
    ];
    const bad = [];
    let minClear = Infinity;
    for (const part of parts) {
      const clear = part.p.U - part.radius;
      minClear = Math.min(minClear, clear);
      if (clear < 0.08) bad.push({ ...part, clear });
    }
    return { minClear, bad, points: pts };
  }

  /**
   * 综合可达性评估（页面在每次状态变化后调用）。
   * error 级问题 → 页面明确标红“不可达”；warn 级 → 琥珀色提示。
   */
  function evaluateState(s) {
    const phi = Number(s.latitudeDeg);
    const H = s.lstDeg - s.raDeg;
    const r = targetVector(phi, H, s.decDeg);
    const horiz = horizontalFromVector(r);
    const issues = [];

    if (!Number.isFinite(phi)) {
      issues.push({ id: 'latNaN', level: 'error', title: '纬度无效', text: '请输入有效观测纬度。' });
    } else if (phi < 0 || phi > 85) {
      const k = siteBasis(phi).K;
      issues.push({
        id: 'latitudeRange',
        level: 'error',
        title: '观测纬度超出北半球德式模型范围',
        text: `φ=${fmtDeg(phi)}：本演示极轴 K 按北天极建模，其仰角应为 φ，当前 K 的高度分量为 ${k.U.toFixed(2)}（${phi < 0 ? '极轴指向地平线下，支架无法这样架设' : '纬度超过模型简化上限 85°'}）。请把纬度调回 0°–85°，或改用南半球镜像模型。`,
      });
    }

    if (Number.isFinite(horiz.alt) && horiz.alt < -0.05) {
      issues.push({
        id: 'targetBelowHorizon',
        level: 'error',
        title: '目标位于地平线以下，不可达',
        text: `当前高度角 h=${horiz.alt.toFixed(1)}°（方位 A=${horiz.az.toFixed(1)}°）。地平线下的目标任何支架支路都无法指向；请推进恒星时、更换目标或降低观测纬度要求。`,
      });
    } else if (horiz.alt < 6) {
      issues.push({
        id: 'targetLow',
        level: 'warn',
        title: '目标接近地平线',
        text: `高度角仅 ${horiz.alt.toFixed(1)}°，大气折射与简化支架的擦地风险需要注意。`,
      });
    }

    const poseA = mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: s.decDeg, branch: 'A' });
    const poseB = mountPose({ latitudeDeg: phi, Hdeg: H, decDeg: s.decDeg, branch: 'B' });
    const clA = clearanceReport(poseA);
    const clB = clearanceReport(poseB);
    const current = s.branch === 'B' ? poseB : poseA;
    const clCurrent = s.branch === 'B' ? clB : clA;
    // 卡通尺寸的净空结果只作为琥珀色教学提示；硬性“不可达”由纬度范围与地平判定。
    for (const b of clCurrent.bad) {
      issues.push({
        id: 'clear-' + b.id,
        level: 'warn',
        title: `${b.name}净空提示`,
        text: `按简化示意尺寸，${b.name}最低点距地面约 ${b.clear.toFixed(2)} 个场景单位（${b.clear < 0 ? '示意中已低于地面，真实支架需检查限位' : '偏近地面'}）；可尝试翻转到另一支路对比。`,
        partId: b.id,
        clear: b.clear,
      });
    }

    return {
      H, Hdisp: wrap180(H),
      r, horiz, issues,
      ok: !issues.some((i) => i.level === 'error'),
      poseA, poseB, pose: current,
      clearanceA: clA, clearanceB: clB, clearance: clCurrent,
    };
  }

  /** 两组教学参数：赤道附近（目标 δ≈φ，中天过天顶）与高纬（同样设计为过天顶，便于对比极轴倾角） */
  const TEACHING_PRESETS = {
    equator: {
      id: 'equator',
      label: '赤道附近 φ=2°',
      latitudeDeg: 2,
      raDeg: 180,      // 12h
      decDeg: 2,       // ≈ φ → H=0 时正好过天顶
      lstDeg: 166,     // H = −14°，目标在中天前、东侧
      gammaDeg: 0,
      fovWidthDeg: 3.2,
      fovHeightDeg: 2.4,
      branch: 'A',
      note: '赤道附近：极轴几乎水平；δ=φ 的目标过中天时穿过天顶，是观察方位角奇异与翻转连续性的理想案例。',
    },
    highLat: {
      id: 'highLat',
      label: '高纬 φ=60°',
      latitudeDeg: 60,
      raDeg: 200,      // 13h20m
      decDeg: 60,      // ≈ φ → 同样过天顶
      lstDeg: 186,     // H = −14°
      gammaDeg: 0,
      fovWidthDeg: 3.2,
      fovHeightDeg: 2.4,
      branch: 'A',
      note: '高纬：极轴仰起 60°；同一“过天顶”情节下支架姿态明显不同，可对比纬度对装置摆放的影响。',
    },
    /** 暂停改纬度的不可达演示素材：低赤纬目标在高纬、远离中天时落入地平线下 */
    latitudeChallenge: {
      id: 'latitudeChallenge',
      label: '纬度突变素材',
      latitudeDeg: 2,
      raDeg: 150,      // 10h
      decDeg: -25,
      lstDeg: 220,     // H = +70°
      gammaDeg: 12,
      fovWidthDeg: 3.2,
      fovHeightDeg: 2.4,
      branch: 'A',
      note: 'φ=2° 时目标高度约 17° 可达；把纬度改为 60° 后高度约 −12°，立即标记不可达。',
    },
  };

  return {
    D2R, R2D, clamp, rad, deg,
    norm360, wrap180, unwrapSequence, unwrapNext, fmtDeg, degToHours, formatHMS,
    v3, siteBasis, targetVector, horizontalFromVector, vectorFromHorizontal,
    equatorialToHorizontal, vectorToEquatorial, horizontalToEquatorial,
    poseFromJoints, mountPose, cameraFrame, fovCornerVectors, projectZenith,
    MODEL_DIMS, modelPoints, clearanceReport, evaluateState,
    TEACHING_PRESETS,
  };
});
