/*!
 * 离线布光练习台 —— 领域模型（纯 JavaScript，无 DOM / 无网络依赖）
 *
 * 档位约定：所有档位都用「三分之一档整数坐标」表示，滑杆每走一格 = 1/3 档。
 *   快门坐标 s : 曝光时间 t = 2^(-s/3) 秒   （s 越大，快门越快；s=0 为 1″）
 *   光圈坐标 a : 光圈值 N = 2^(a/6)        （a 每 +3，N 乘 √2，缩小 1 档）
 *   ISO 坐标 i : ISO = 100 * 2^(i/3)
 *   减光坐标 d : 减光档数 = d/3，镜片透过率 τ = 2^(-d/3)
 *   闪光功率 p : 功率比 P = 2^(-p/3)        （p=0 即 1/1 全功率）
 *
 * 关键性质：
 *  1) 每路的「档差坐标」都是整数（见 evaluate），不存在反复四舍五入；
 *  2) 线性亮度每次都由整数坐标直接 Math.pow(2, d3/3) 得到，不逐档累乘；
 *  3) 两路先在线性域相加 C = L_A + L_F，再用 log2(C) 转成档差；
 *  4) 快门只进入环境光项；光圈 / ISO / 减光镜同时进入两路；闪光功率只进入闪光项。
 */
(function (root, factory) {
  const api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) root.LightBench = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  /** 一个三分之一档 = 1/3 EV */
  const THIRD = 1 / 3;

  /* ------------------------------------------------------------------ */
  /* 基础数学：坐标 ↔ 线性 / 档                                          */
  /* ------------------------------------------------------------------ */

  /** 三分之一档整数坐标 -> 线性倍率（每次直接求幂，不做递推累乘） */
  function pow2Third(d3) {
    return Math.pow(2, d3 / 3);
  }

  /** 线性倍率 -> 档差（以 2 为底） */
  function stopsOfLinear(linear) {
    return Math.log2(linear);
  }

  /** 给某一路线性亮度施加 N 档变化（N 可为小数；公开样例用 shutterStops=-1） */
  function applyStops(linear, stops) {
    return linear * Math.pow(2, stops);
  }

  /** 两路线性亮度在【线性域】相加 —— 这是合成的唯一入口 */
  function combineLinear(ambientLinear, flashLinear) {
    return ambientLinear + flashLinear;
  }

  /** 线性合成值 -> 相对参考线性值的档差 */
  function stopDelta(nowLinear, refLinear) {
    return Math.log2(nowLinear / refLinear);
  }

  /** 把三分之一档整数坐标格式化为带符号的档数字符串，如 -2 -> "-0.7 档" */
  function formatThirdStops(d3) {
    const sign = d3 > 0 ? '+' : d3 < 0 ? '−' : '';
    const abs = Math.abs(d3);
    const value = abs % 3 === 0 ? String(abs / 3) : (abs / 3).toFixed(1);
    return sign + value + ' 档';
  }

  /** 普通档数（可能是合成产生的非三分之一整数）格式化 */
  function formatStops(stops, digits) {
    const d = digits == null ? 2 : digits;
    const sign = stops > 0 ? '+' : stops < 0 ? '−' : '';
    return sign + Math.abs(stops).toFixed(d) + ' 档';
  }

  /* ------------------------------------------------------------------ */
  /* 档位网格、显示标签与取值范围                                        */
  /* ------------------------------------------------------------------ */

  // 快门坐标范围：-15（约 32″，标称 30″）.. 23（约 1/202s，标称 1/200 同步上限）
  const SHUTTER_MIN = -15;
  const SHUTTER_DEFAULT_MAX = 23; // 同步速度 1/200s 对应的最快坐标
  const SHUTTER_LABELS = {
    '-15': '30″', '-14': '25″', '-13': '20″', '-12': '15″', '-11': '13″',
    '-10': '10″', '-9': '8″', '-8': '6″', '-7': '5″', '-6': '4″',
    '-5': '3.2″', '-4': '2.5″', '-3': '2″', '-2': '1.6″', '-1': '1.3″',
    '0': '1″', '1': '0.8″', '2': '0.6″', '3': '0.5″', '4': '0.4″',
    '5': '1/3″', '6': '1/4″', '7': '1/5″', '8': '1/6″', '9': '1/8″',
    '10': '1/10″', '11': '1/13″', '12': '1/15″', '13': '1/20″', '14': '1/25″',
    '15': '1/30″', '16': '1/40″', '17': '1/50″', '18': '1/60″', '19': '1/80″',
    '20': '1/100″', '21': '1/125″', '22': '1/160″', '23': '1/200″', '24': '1/250″'
  };

  // 光圈坐标 a：N = 2^(a/6)，a=3 -> f/1.414（标称 f/1.4），a=30 -> f/32
  const APERTURE_MIN = 3;
  const APERTURE_MAX = 30;
  const APERTURE_LABELS = {
    3: 'f/1.4', 4: 'f/1.6', 5: 'f/1.8', 6: 'f/2', 7: 'f/2.2',
    8: 'f/2.5', 9: 'f/2.8', 10: 'f/3.2', 11: 'f/3.5', 12: 'f/4',
    13: 'f/4.5', 14: 'f/5', 15: 'f/5.6', 16: 'f/6.3', 17: 'f/7.1',
    18: 'f/8', 19: 'f/9', 20: 'f/10', 21: 'f/11', 22: 'f/13',
    23: 'f/14', 24: 'f/16', 25: 'f/18', 26: 'f/20', 27: 'f/22',
    28: 'f/25', 29: 'f/29', 30: 'f/32'
  };

  // ISO 坐标 i：ISO = 100*2^(i/3)，0..18 覆盖 ISO100..6400
  const ISO_MIN = 0;
  const ISO_MAX = 18;
  const ISO_LABELS = {
    0: 'ISO 100', 1: 'ISO 125', 2: 'ISO 160', 3: 'ISO 200', 4: 'ISO 250',
    5: 'ISO 320', 6: 'ISO 400', 7: 'ISO 500', 8: 'ISO 640', 9: 'ISO 800',
    10: 'ISO 1000', 11: 'ISO 1250', 12: 'ISO 1600', 13: 'ISO 2000',
    14: 'ISO 2500', 15: 'ISO 3200', 16: 'ISO 4000', 17: 'ISO 5000', 18: 'ISO 6400'
  };

  // 减光镜坐标 d：d/3 档，0..30 覆盖 0..10 档
  const ND_MIN = 0;
  const ND_MAX = 30;
  const ND_NAMED = {
    0: '无减光', 3: 'ND2', 6: 'ND4', 9: 'ND8', 12: 'ND16', 15: 'ND32',
    18: 'ND64', 21: 'ND128', 24: 'ND256', 27: 'ND512', 30: 'ND1024'
  };

  // 闪光功率坐标 p：P = 2^(-p/3)，0..21 覆盖 1/1 .. 1/128
  const FLASH_MIN = 0;
  const FLASH_MAX = 21;
  const FLASH_LABELS = {
    0: '1/1（全功率）', 1: '1/1.3', 2: '1/1.6', 3: '1/2', 4: '1/2.5',
    5: '1/3.2', 6: '1/4', 7: '1/5', 8: '1/6.3', 9: '1/8', 10: '1/10',
    11: '1/13', 12: '1/16', 13: '1/20', 14: '1/25', 15: '1/32', 16: '1/40',
    17: '1/50', 18: '1/64', 19: '1/80', 20: '1/100', 21: '1/128'
  };

  const SYNC_OPTIONS = [
    { s: 23, label: '1/200 s（常见）' },
    { s: 24, label: '1/250 s' }
  ];

  function shutterLabel(s) {
    if (SHUTTER_LABELS[s] != null) return SHUTTER_LABELS[s];
    const seconds = Math.pow(2, -s / 3);
    return seconds >= 1 ? seconds.toFixed(1) + '″' : '1/' + Math.round(1 / seconds) + '″';
  }
  function apertureLabel(a) {
    return APERTURE_LABELS[a] || 'f/' + Math.pow(2, a / 6).toFixed(1);
  }
  function isoLabel(i) {
    return ISO_LABELS[i] || ('ISO ' + Math.round(100 * Math.pow(2, i / 3)));
  }
  function ndLabel(d) {
    const stops = d / 3;
    const stopText = d % 3 === 0 ? String(stops) : stops.toFixed(1);
    const name = ND_NAMED[d];
    const transmission = (pow2Third(-d) * 100);
    const base = name ? name + '（' + stopText + ' 档）' : '减光 ' + stopText + ' 档';
    return base + '，透过率 ' + (transmission >= 10 ? transmission.toFixed(0) : transmission.toFixed(1)) + '%';
  }
  function flashLabel(p) {
    const frac = FLASH_LABELS[p] || ('1/' + Math.round(1 / pow2Third(-p)));
    return frac + '（' + formatThirdStops(-p) + '）';
  }

  /** 每个学员参数的元数据：作用通道是本练习台的核心规则 */
  const PARAM_KEYS = ['shutterS', 'apertureA', 'isoI', 'ndD', 'flashP'];
  const KEY_META = {
    shutterS: {
      key: 'shutterS', name: '快门', short: '快门',
      channels: ['ambient'], effect: '仅环境光',
      min: SHUTTER_MIN, max: SHUTTER_DEFAULT_MAX,
      label: shutterLabel,
      affectsText: '只改变环境光分量；手动闪光在同步速度内不受快门影响'
    },
    apertureA: {
      key: 'apertureA', name: '光圈', short: '光圈',
      channels: ['ambient', 'flash'], effect: '环境光 + 闪光',
      min: APERTURE_MIN, max: APERTURE_MAX,
      label: apertureLabel,
      affectsText: '光圈同时控制两路进光量（f 值越小越亮）'
    },
    isoI: {
      key: 'isoI', name: 'ISO 感光度', short: 'ISO',
      channels: ['ambient', 'flash'], effect: '环境光 + 闪光',
      min: ISO_MIN, max: ISO_MAX,
      label: isoLabel,
      affectsText: 'ISO 增益同时放大两路信号'
    },
    ndD: {
      key: 'ndD', name: '镜头前减光镜', short: 'ND',
      channels: ['ambient', 'flash'], effect: '环境光 + 闪光',
      min: ND_MIN, max: ND_MAX,
      label: ndLabel,
      affectsText: '镜头前 ND 对两路光同等衰减'
    },
    flashP: {
      key: 'flashP', name: '闪光功率（手动）', short: '闪光功率',
      channels: ['flash'], effect: '仅闪光',
      min: FLASH_MIN, max: FLASH_MAX,
      label: flashLabel,
      affectsText: '手动闪光功率只改变闪光分量；不模拟任何品牌协议'
    }
  };

  /** 某参数在给定测光/同步配置下的合法坐标范围 */
  function rangeOf(key, meter) {
    if (key === 'shutterS') {
      const syncS = meter && meter.syncS != null ? meter.syncS : SHUTTER_DEFAULT_MAX;
      return [SHUTTER_MIN, Math.max(SHUTTER_MIN, syncS)];
    }
    const meta = KEY_META[key];
    return [meta.min, meta.max];
  }

  function clampInt(v, lo, hi) {
    v = Math.round(Number(v));
    if (Number.isNaN(v)) v = lo;
    return Math.min(hi, Math.max(lo, v));
  }

  /** 把状态钳制到合法网格（同步速度约束在这里强制） */
  function clampState(state, meter) {
    const out = Object.assign({}, state);
    for (const key of PARAM_KEYS) {
      const [lo, hi] = rangeOf(key, meter);
      out[key] = clampInt(out[key], lo, hi);
    }
    return out;
  }

  /* ------------------------------------------------------------------ */
  /* 老师给定的测光值与逆光人像范例                                      */
  /* ------------------------------------------------------------------ */

  /**
   * 默认老师测光（与逆光人像范例配套）：
   *  - 环境光测光推荐：1/60″ · f/5.6 · ISO100（黄昏逆光背景）
   *  - 闪光测光：手动灯 1/1 全功率、ISO100、无 ND 时，入射闪光测光为 f/8
   *  - 同步速度上限 1/200″（不模拟品牌）
   */
  const DEFAULT_METER = {
    syncS: SHUTTER_DEFAULT_MAX,
    ambient: { shutterS: 18, apertureA: 15, isoI: 0 },
    flash: { apertureA: 18, powerP: 0, isoI: 0 }
  };

  /**
   * 逆光人像合成参数（教学范例，两路恰好等亮）：
   *  快门 1/60″（s=18，与环境光测光快门相同）
   *  光圈 f/5.6（a=15，与环境光测光光圈相同；比闪光测光 f/8 大 1 档）
   *  ISO 100（i=0）、无 ND（d=0）
   *  闪光功率 1/2（p=3，比全功率低 1 档，正好抵消 f/8→f/5.6 的 1 档光圈差）
   *  -> 环境 Δ=0、闪光 Δ=0，L_A=L_F=1，合成线性 C=2，即比单路基准亮 1 档
   */
  const BACKLIT_PORTRAIT = {
    id: 'backlit-portrait',
    title: '逆光人像（黄昏）· 两路等亮合成',
    meter: {
      syncS: SHUTTER_DEFAULT_MAX,
      ambient: { shutterS: 18, apertureA: 15, isoI: 0 },
      flash: { apertureA: 18, powerP: 0, isoI: 0 }
    },
    state: { shutterS: 18, apertureA: 15, isoI: 0, ndD: 0, flashP: 3 },
    table: [
      { name: '环境光测光值', value: '1/60″ · f/5.6 · ISO 100', note: '老师对黄昏逆光背景的测光推荐' },
      { name: '闪光测光值', value: '1/1 功率 · f/8 · ISO 100', note: '手动闪光入射测光（无 ND）' },
      { name: '学员快门', value: '1/60″（坐标 s=18）', note: '未快于 1/200″ 同步上限；只作用环境光' },
      { name: '学员光圈', value: 'f/5.6（坐标 a=15）', note: '对环境与闪光同时生效' },
      { name: '学员 ISO', value: 'ISO 100（坐标 i=0）', note: '对两路同时生效' },
      { name: '减光镜', value: '无（d=0）', note: '若加装则两路同时衰减' },
      { name: '闪光功率', value: '1/2（坐标 p=3，−1 档）', note: '只作用闪光；抵消 f/8→f/5.6 的 1 档差' },
      { name: '合成结果', value: 'Δ环境=0.00 档，Δ闪光=0.00 档', note: 'L_A=1.000、L_F=1.000；C=2.000 → +1.00 档' }
    ],
    story: '黄昏逆光下背景明亮、人物正面欠光。环境光按测光设定 1/60″ f/5.6 ISO100 恰好准确；' +
      '闪光测光表在全功率时给出 f/8，而学员把光圈开到 f/5.6（进光多 1 档），于是把手动闪光降到 1/2（少 1 档），' +
      '两路分量都落在各自的测光基准上。线性相加后合成亮度是单路的 2 倍（+1 档），背景曝光与正面补光均衡。'
  };

  /* ------------------------------------------------------------------ */
  /* 核心求值：整数坐标 -> 两路档差 -> 线性 -> 线性相加 -> 合成档差       */
  /* ------------------------------------------------------------------ */

  /**
   * 计算当前状态下两路分量与合成亮度。
   *
   * 档差坐标（单位：1/3 档，整数）推导（q 为相对老师测光基准的线性曝光比）：
   *   dA3 = (sRefA + aRefA) - (s + a) + (i - iRefA) - d
   *   dF3 = (pRefF - p) + (aRefF - a) + (i - iRefF) - d
   * 其中快门 s 只出现在 dA3；闪光功率 p 只出现在 dF3；
   * 光圈 a / ISO i / ND d 同时出现在两式中。
   */
  function evaluate(state, meter) {
    const m = meter || DEFAULT_METER;
    const st = state || BACKLIT_PORTRAIT.state;
    const am = m.ambient || DEFAULT_METER.ambient;
    const fl = m.flash || DEFAULT_METER.flash;

    const dA3 =
      (am.shutterS + am.apertureA) -
      (st.shutterS + st.apertureA) +
      (st.isoI - (am.isoI != null ? am.isoI : 0)) -
      st.ndD;

    const dF3 =
      ((fl.powerP != null ? fl.powerP : 0) - st.flashP) +
      (fl.apertureA - st.apertureA) +
      (st.isoI - (fl.isoI != null ? fl.isoI : 0)) -
      st.ndD;

    const ambientLinear = pow2Third(dA3);
    const flashLinear = pow2Third(dF3);
    const combinedLinear = ambientLinear + flashLinear;

    return {
      dA3: dA3,
      dF3: dF3,
      ambientStops: dA3 / 3,
      flashStops: dF3 / 3,
      ambientLinear: ambientLinear,
      flashLinear: flashLinear,
      combinedLinear: combinedLinear,
      // 以「单路达到测光基准（线性=1）」为 0 档的合成档差
      combinedStops: Math.log2(combinedLinear),
      // 以「两路同时在基准（C=2）」为 0 的相对档差
      combinedVsEqualRef: Math.log2(combinedLinear / 2),
      ambientShare: ambientLinear / combinedLinear,
      flashShare: flashLinear / combinedLinear
    };
  }

  /* ------------------------------------------------------------------ */
  /* 锁定 / 自由量说明                                                   */
  /* ------------------------------------------------------------------ */

  function locksOf(locks) {
    return PARAM_KEYS.filter(function (k) { return locks && locks[k]; });
  }
  function freeKeysOf(locks) {
    return PARAM_KEYS.filter(function (k) { return !(locks && locks[k]); });
  }

  /** 生成锁定项与自由量的结构化说明（UI 与补偿器共用） */
  function freedomSummary(locks) {
    return {
      locked: locksOf(locks).map(function (k) {
        return { key: k, name: KEY_META[k].name, effect: KEY_META[k].effect };
      }),
      free: freeKeysOf(locks).map(function (k) {
        return { key: k, name: KEY_META[k].name, effect: KEY_META[k].effect, affects: KEY_META[k].channels };
      })
    };
  }

  /* ------------------------------------------------------------------ */
  /* 自动补偿规划：只允许改动未锁定的杠杆，在 1/3 档网格上就近命中目标      */
  /* ------------------------------------------------------------------ */

  /**
   * 规划补偿。
   * @param {object} o
   * @param {object} o.state   当前学员状态
   * @param {object} o.meter   老师测光值
   * @param {string} o.lever   使用的补偿杠杆 key；'auto' 表示在所有自由量中选残留最小者
   * @param {number} o.targetLinear 目标合成线性亮度 C*
   * @param {object} o.locks   锁定表 {shutterS:bool,...}
   * @returns {object} 规划结果；nextState 只可能改动 lever 一个键，锁定键原样保留
   */
  function planCompensation(o) {
    const state = o.state;
    const meter = o.meter || DEFAULT_METER;
    const locks = o.locks || {};
    const lever = o.lever || 'auto';
    const targetLinear = Number(o.targetLinear);

    const lockedKeys = locksOf(locks);
    const freeKeys = freeKeysOf(locks);

    if (!(targetLinear > 0) || !isFinite(targetLinear)) {
      return { ok: false, reason: 'BAD_TARGET', lockedKeys: lockedKeys, freeKeys: freeKeys };
    }
    if (lever !== 'auto' && locks[lever]) {
      return {
        ok: false, reason: 'LEVER_LOCKED', lever: lever,
        lockedKeys: lockedKeys, freeKeys: freeKeys,
        message: KEY_META[lever].name + ' 已锁定，不能作为补偿杠杆'
      };
    }

    const candidateKeys = lever === 'auto' ? freeKeys : [lever];
    if (candidateKeys.length === 0) {
      return { ok: false, reason: 'NO_FREE_LEVER', lockedKeys: lockedKeys, freeKeys: freeKeys };
    }

    const before = evaluate(state, meter);
    let best = null;

    for (const key of candidateKeys) {
      const range = rangeOf(key, meter);
      for (let x = range[0]; x <= range[1]; x += 1) {
        const nextState = Object.assign({}, state);
        nextState[key] = x;
        const ev = evaluate(nextState, meter);
        const residualStops = Math.log2(ev.combinedLinear / targetLinear);
        const absErr = Math.abs(residualStops);
        const movement = Math.abs(x - state[key]);
        // 主目标是合成亮度残差最小；残差相同时选移动步数最少的
        const score = absErr * 1000 + movement * 1e-6;
        if (!best || score < best.score) {
          best = { key: key, to: x, ev: ev, residualStops: residualStops, absErr: absErr, movement: movement, score: score };
        }
      }
    }

    const nextState = Object.assign({}, state);
    nextState[best.key] = best.to;
    const after = evaluate(nextState, meter);

    // 硬保证：锁定参数在结果状态中与输入完全一致
    for (const k of lockedKeys) {
      if (nextState[k] !== state[k]) {
        return { ok: false, reason: 'LOCK_VIOLATION', lockedKeys: lockedKeys, freeKeys: freeKeys };
      }
    }

    return {
      ok: true,
      lever: best.key,
      leverName: KEY_META[best.key].name,
      from: state[best.key],
      to: best.to,
      movedSteps: best.movement,
      nextState: nextState,
      before: before,
      after: after,
      targetLinear: targetLinear,
      residualStops: best.residualStops,
      residualAbsStops: best.absErr,
      exact: best.absErr < 1e-9,
      lockedKeys: lockedKeys,
      freeKeys: freeKeys,
      freedom: freedomSummary(locks)
    };
  }

  /* ------------------------------------------------------------------ */
  /* 内置自检（浏览器按钮与 Node 测试共用同一套断言）                    */
  /* ------------------------------------------------------------------ */

  function runSelfTests() {
    const results = [];
    function check(name, cond, detail) {
      results.push({ name: name, pass: !!cond, detail: detail == null ? '' : String(detail) });
    }
    const approx = (a, b, eps) => Math.abs(a - b) <= (eps == null ? 1e-12 : eps);

    // 1. 逆光预设两路恰好等亮于测光基准
    const presetEval = evaluate(BACKLIT_PORTRAIT.state, BACKLIT_PORTRAIT.meter);
    check('逆光预设：环境/闪光档差坐标均为 0',
      presetEval.dA3 === 0 && presetEval.dF3 === 0,
      'dA3=' + presetEval.dA3 + ', dF3=' + presetEval.dF3);
    check('逆光预设：两路线性均为 1.000',
      approx(presetEval.ambientLinear, 1) && approx(presetEval.flashLinear, 1),
      'LA=' + presetEval.ambientLinear + ', LF=' + presetEval.flashLinear);

    // 2. 两路等亮 -> 线性相加为 2 -> 合成 +1 档
    const equalC = combineLinear(1, 1);
    check('两路等亮：线性合成 = 1+1 = 2', equalC === 2, 'C=' + equalC);
    check('两路等亮：合成档差 = log2(2) = +1 档',
      approx(stopsOfLinear(equalC), 1), 'D=' + stopsOfLinear(equalC));

    // 3. 公开样例 fixtures/sample.json 的数值约定（快门 -1 档只压环境光）
    const ambientAfterShutter = applyStops(1, -1);
    const sampleCombined = combineLinear(ambientAfterShutter, 1);
    check('样例约定：快门 -1 档后环境光线性 = 0.5', approx(ambientAfterShutter, 0.5),
      'A=' + ambientAfterShutter);
    check('样例约定：合成线性 = 0.5 + 1 = 1.5', approx(sampleCombined, 1.5),
      'C=' + sampleCombined);

    // 4. 快门补偿：加快 1 档（s+3）只让环境光 -1 档，闪光不变
    const faster = clampState(Object.assign({}, BACKLIT_PORTRAIT.state, { shutterS: BACKLIT_PORTRAIT.state.shutterS + 3 }), BACKLIT_PORTRAIT.meter);
    const fastEval = evaluate(faster, BACKLIT_PORTRAIT.meter);
    check('快门 +3 坐标（快 1 档）：dA3=-3', fastEval.dA3 === -3, 'dA3=' + fastEval.dA3);
    check('快门变化不影响闪光：dF3 仍为 0', fastEval.dF3 === 0, 'dF3=' + fastEval.dF3);
    check('快门补偿后：环境线性 0.5、闪光线性 1、合成 1.5',
      approx(fastEval.ambientLinear, 0.5) && approx(fastEval.flashLinear, 1) && approx(fastEval.combinedLinear, 1.5),
      'LA=' + fastEval.ambientLinear + ' LF=' + fastEval.flashLinear + ' C=' + fastEval.combinedLinear);

    // 5. 光圈同时作用两路（开大 1 档 a-3 -> 两路各 +1 档）
    const wider = Object.assign({}, BACKLIT_PORTRAIT.state, { apertureA: BACKLIT_PORTRAIT.state.apertureA - 3 });
    const widerEval = evaluate(wider, BACKLIT_PORTRAIT.meter);
    check('光圈开大 1 档：两路 d3 各 +3', widerEval.dA3 === 3 && widerEval.dF3 === 3,
      'dA3=' + widerEval.dA3 + ' dF3=' + widerEval.dF3);

    // 6. ISO 同时作用两路
    const isoUp = Object.assign({}, BACKLIT_PORTRAIT.state, { isoI: 3 });
    const isoEval = evaluate(isoUp, BACKLIT_PORTRAIT.meter);
    check('ISO +1 档：两路 d3 各 +3', isoEval.dA3 === 3 && isoEval.dF3 === 3,
      'dA3=' + isoEval.dA3 + ' dF3=' + isoEval.dF3);

    // 7. ND 同时衰减两路
    const ndOn = Object.assign({}, BACKLIT_PORTRAIT.state, { ndD: 3 });
    const ndEval = evaluate(ndOn, BACKLIT_PORTRAIT.meter);
    check('ND +1 档：两路 d3 各 -3', ndEval.dA3 === -3 && ndEval.dF3 === -3,
      'dA3=' + ndEval.dA3 + ' dF3=' + ndEval.dF3);

    // 8. 闪光功率只作用闪光（功率降 1 档 p+3 -> dF3=-3）
    const powerDown = Object.assign({}, BACKLIT_PORTRAIT.state, { flashP: BACKLIT_PORTRAIT.state.flashP + 3 });
    const powerEval = evaluate(powerDown, BACKLIT_PORTRAIT.meter);
    check('闪光功率 -1 档：dF3=-3 且 dA3 不变',
      powerEval.dF3 === -3 && powerEval.dA3 === 0, 'dA3=' + powerEval.dA3 + ' dF3=' + powerEval.dF3);

    // 9. 线性相加后再转档差：非等档组合不能用档位直接相加
    const mixed = evaluate({ shutterS: 18, apertureA: 15, isoI: 0, ndD: 0, flashP: 2 }, BACKLIT_PORTRAIT.meter);
    // flashP=2 -> dF3 = 0-2 + 18-15 = 1 -> LF = 2^(1/3)
    const expectedC = 1 + pow2Third(1);
    check('合成先线性相加：C = 1 + 2^(1/3)', approx(mixed.combinedLinear, expectedC),
      'C=' + mixed.combinedLinear);
    check('合成档差来自 log2(线性和)，不等于分量档差之和',
      approx(mixed.combinedStops, Math.log2(expectedC)) && Math.abs(mixed.combinedStops - (0 + 1 / 3)) > 0.5,
      'D=' + mixed.combinedStops.toFixed(4));

    // 10. 多次往返调节：整数坐标往返后结果逐位一致，无累积偏差
    const start = Object.assign({}, BACKLIT_PORTRAIT.state);
    const cursor = Object.assign({}, start);
    // 每段都是“走出再原路撤回”的成对路径，起点附近均不触界，保证严格可逆
    const excursions = [
      ['shutterS', 2], ['shutterS', -2],
      ['apertureA', 2], ['apertureA', -2],
      ['isoI', 2], ['isoI', -2],
      ['ndD', 2], ['ndD', -2],
      ['flashP', 2], ['flashP', -2],
      // 组合路径：先沿五个键各走一格，再按逆序精确撤回
      ['shutterS', 3], ['apertureA', -2], ['isoI', 1], ['ndD', 2], ['flashP', 2],
      ['flashP', -2], ['ndD', -2], ['isoI', -1], ['apertureA', 2], ['shutterS', -3]
    ];
    for (let cycle = 0; cycle < 60; cycle++) {
      for (const pair of excursions) {
        const key = pair[0];
        const delta = pair[1];
        const range = rangeOf(key, BACKLIT_PORTRAIT.meter);
        cursor[key] = clampInt(cursor[key] + delta, range[0], range[1]);
      }
    }
    check('60 轮成对往返后坐标回到起点', PARAM_KEYS.every(function (k) { return cursor[k] === start[k]; }),
      JSON.stringify(cursor));
    const evStart = evaluate(start, BACKLIT_PORTRAIT.meter);
    const evBack = evaluate(cursor, BACKLIT_PORTRAIT.meter);
    check('往返后两路线性/合成与起点完全相同（无累积舍入）',
      evBack.ambientLinear === evStart.ambientLinear &&
      evBack.flashLinear === evStart.flashLinear &&
      evBack.combinedLinear === evStart.combinedLinear,
      'C_start=' + evStart.combinedLinear + ' C_back=' + evBack.combinedLinear);

    // 11. 逐键 ±1 档往返 100 次
    let drift = false;
    for (const key of PARAM_KEYS) {
      const [lo, hi] = rangeOf(key, BACKLIT_PORTRAIT.meter);
      let x = clampInt(start[key] + 1, lo, hi);
      const baseEv = evaluate(Object.assign({}, start, { [key]: x }), BACKLIT_PORTRAIT.meter);
      for (let n = 0; n < 100; n++) {
        x = clampInt(x + (n % 2 === 0 ? 1 : -1), lo, hi);
      }
      // 100 次奇偶往返：+1/-1 成对，应回到 start+1 附近被钳制的值
      const expectX = clampInt(start[key] + 1, lo, hi);
      const evAgain = evaluate(Object.assign({}, start, { [key]: x }), BACKLIT_PORTRAIT.meter);
      if (x !== expectX || evAgain.combinedLinear !== baseEv.combinedLinear) drift = true;
    }
    check('每个参数 100 次 ±1 往返无偏差', !drift);

    // 12. 同步速度约束：默认配置快门最快坐标为 23（1/200）
    const syncState = clampState({ shutterS: 99 }, BACKLIT_PORTRAIT.meter);
    check('快门被钳制在同步上限 s=23', syncState.shutterS === 23, 's=' + syncState.shutterS);
    const sync250 = clampState({ shutterS: 99 }, { syncS: 24 });
    check('老师选 1/250 同步时上限为 s=24', sync250.shutterS === 24, 's=' + sync250.shutterS);

    // 13. 补偿规划：演示②场景（快门已快 1 档，C=1.5），锁定光圈，用闪光功率补回目标 C=2
    const demo2 = clampState(Object.assign({}, BACKLIT_PORTRAIT.state, { shutterS: BACKLIT_PORTRAIT.state.shutterS + 3 }), BACKLIT_PORTRAIT.meter);
    const targetC = evaluate(BACKLIT_PORTRAIT.state, BACKLIT_PORTRAIT.meter).combinedLinear; // 2
    const plan = planCompensation({
      state: demo2, meter: BACKLIT_PORTRAIT.meter, lever: 'flashP',
      targetLinear: targetC, locks: { apertureA: true }
    });
    check('补偿规划成功且杠杆为闪光功率', plan.ok && plan.lever === 'flashP',
      plan.ok ? 'p: ' + plan.from + ' -> ' + plan.to : plan.reason);
    check('补偿不改动被锁定的光圈（a=15）', plan.nextState.apertureA === 15,
      'a=' + plan.nextState.apertureA);
    check('补偿不改动未参与的快门（s=21）', plan.nextState.shutterS === 21,
      's=' + plan.nextState.shutterS);
    check('补偿后合成接近目标 2（网格残差 < 0.1 档）',
      plan.after && Math.abs(plan.residualStops) < 0.1,
      'C_after=' + (plan.after && plan.after.combinedLinear) + ' residual=' + plan.residualStops.toFixed(4));
    check('自由量清单包含快门/ISO/ND/闪光，不含光圈',
      plan.freeKeys.join(',') === 'shutterS,isoI,ndD,flashP' &&
      plan.lockedKeys.join(',') === 'apertureA',
      'locked=' + plan.lockedKeys.join('|') + ' free=' + plan.freeKeys.join('|'));

    // 14. 锁定杠杆被直接指定时拒绝补偿
    const lockedLeverPlan = planCompensation({
      state: demo2, meter: BACKLIT_PORTRAIT.meter, lever: 'apertureA',
      targetLinear: targetC, locks: { apertureA: true }
    });
    check('对锁定杠杆执行补偿被拒绝', !lockedLeverPlan.ok && lockedLeverPlan.reason === 'LEVER_LOCKED',
      lockedLeverPlan.reason);

    // 15. auto 补偿在任意锁定组合下都不碰锁定键
    let lockViolation = false;
    const lockPatterns = [
      { shutterS: true }, { isoI: true }, { ndD: true }, { flashP: true },
      { shutterS: true, apertureA: true }, { isoI: true, ndD: true, flashP: true }
    ];
    for (const locks of lockPatterns) {
      const p = planCompensation({ state: demo2, meter: BACKLIT_PORTRAIT.meter, lever: 'auto', targetLinear: targetC, locks: locks });
      if (!p.ok) { lockViolation = true; continue; }
      for (const k of PARAM_KEYS) {
        if (locks[k] && p.nextState[k] !== demo2[k]) lockViolation = true;
      }
    }
    check('auto 补偿在 6 种锁定组合下均不修改锁定参数', !lockViolation);

    // 16. 标签覆盖所有网格坐标且非空
    let labelOk = true;
    for (let s = SHUTTER_MIN; s <= SHUTTER_DEFAULT_MAX; s++) if (!shutterLabel(s)) labelOk = false;
    for (let a = APERTURE_MIN; a <= APERTURE_MAX; a++) if (!apertureLabel(a)) labelOk = false;
    for (let i = ISO_MIN; i <= ISO_MAX; i++) if (!isoLabel(i)) labelOk = false;
    for (let d = ND_MIN; d <= ND_MAX; d++) if (!ndLabel(d)) labelOk = false;
    for (let p = FLASH_MIN; p <= FLASH_MAX; p++) if (!flashLabel(p)) labelOk = false;
    check('全部网格坐标都有显示标签', labelOk);

    return results;
  }

  return {
    // 常量 / 网格
    THIRD: THIRD,
    PARAM_KEYS: PARAM_KEYS,
    KEY_META: KEY_META,
    SHUTTER_MIN: SHUTTER_MIN, SHUTTER_MAX: SHUTTER_DEFAULT_MAX,
    APERTURE_MIN: APERTURE_MIN, APERTURE_MAX: APERTURE_MAX,
    ISO_MIN: ISO_MIN, ISO_MAX: ISO_MAX,
    ND_MIN: ND_MIN, ND_MAX: ND_MAX,
    FLASH_MIN: FLASH_MIN, FLASH_MAX: FLASH_MAX,
    SYNC_OPTIONS: SYNC_OPTIONS,
    SHUTTER_LABELS: SHUTTER_LABELS, APERTURE_LABELS: APERTURE_LABELS,
    ISO_LABELS: ISO_LABELS, ND_NAMED: ND_NAMED, FLASH_LABELS: FLASH_LABELS,
    // 标签与范围
    shutterLabel: shutterLabel, apertureLabel: apertureLabel, isoLabel: isoLabel,
    ndLabel: ndLabel, flashLabel: flashLabel, rangeOf: rangeOf, clampInt: clampInt,
    clampState: clampState,
    // 数学
    pow2Third: pow2Third, stopsOfLinear: stopsOfLinear, applyStops: applyStops,
    combineLinear: combineLinear, stopDelta: stopDelta,
    formatThirdStops: formatThirdStops, formatStops: formatStops,
    // 模型
    DEFAULT_METER: DEFAULT_METER, BACKLIT_PORTRAIT: BACKLIT_PORTRAIT,
    evaluate: evaluate,
    freedomSummary: freedomSummary, locksOf: locksOf, freeKeysOf: freeKeysOf,
    planCompensation: planCompensation,
    runSelfTests: runSelfTests
  };
});
