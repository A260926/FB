/**
 * src/core.mjs — 合成交通票价解释核心（纯函数 / 同构 ESM，无 Node 内置依赖）
 *
 * 约定：
 *  - 所有金额均为整数分；minute 是从虚构第 0 日 00:00 起的整数分钟，不含时区。
 *  - 服务日以每天 04:00 分界：serviceDay = floor((minute - serviceDayStartMinute) / 1440)。
 *    fixture 的 serviceDayStartMinute=240（即 04:00）。
 *  - 乘次按 (minute, id) 升序。
 *  - 每张票覆盖一段连续、系统匹配、不跨服务日的乘次；所有乘次必须恰好被一张票覆盖。
 *  - 多次票的后续乘次必须严格早于 firstMinute + windowMinutes（恰在截止点不合法）。
 *  - dailyCap 按服务日分别累计 capEligible 票的实收；不合资格票照常收费且不占额度。
 */

export const MINUTES_PER_DAY = 1440;

/** 计算某 minute 所属的服务日序号（负数也用 floor，保证 04:00 分界正确）。 */
export function serviceDayIndex(minute, serviceDayStartMinute) {
  return Math.floor((Number(minute) - Number(serviceDayStartMinute)) / MINUTES_PER_DAY);
}

/** 某服务日的绝对分钟区间 [startMinute, endMinute)。 */
export function serviceDayBounds(day, serviceDayStartMinute) {
  const startMinute = Number(serviceDayStartMinute) + day * MINUTES_PER_DAY;
  return { serviceDay: day, startMinute, endMinute: startMinute + MINUTES_PER_DAY };
}

/** 把绝对分钟换算成一天内的 HH:MM（仅用于展示，不涉及时区）。 */
export function clockOf(minute) {
  const m = ((Number(minute) % MINUTES_PER_DAY) + MINUTES_PER_DAY) % MINUTES_PER_DAY;
  const h = Math.floor(m / 60);
  const mm = m % 60;
  return `${String(h).padStart(2, '0')}:${String(mm).padStart(2, '0')}`;
}

/** 分 → 元字符串（仅展示用）。 */
export function fenToYuan(fen) {
  return (Number(fen) / 100).toFixed(2);
}

function compareString(a, b) {
  if (a < b) return -1;
  if (a > b) return 1;
  return 0;
}

/** 按 minute 再按 id 排序，返回新数组。 */
export function sortRides(rides) {
  return [...(rides || [])].sort((a, b) => (a.minute - b.minute) || compareString(String(a.id), String(b.id)));
}

function isInteger(n) {
  return typeof n === 'number' && Number.isInteger(n);
}

/** 校验并归一化票价输入；失败时 errors 非空。 */
export function normalizeFareInput(input) {
  const errors = [];
  if (!input || typeof input !== 'object') {
    return { ok: false, errors: [{ code: 'INVALID_INPUT', message: '票价输入必须是对象' }], serviceDayStartMinute: null, dailyCap: null, products: [], rides: [] };
  }

  const serviceDayStartMinute = input.serviceDayStartMinute;
  if (!isInteger(serviceDayStartMinute)) {
    errors.push({ code: 'INVALID_INPUT', field: 'serviceDayStartMinute', message: 'serviceDayStartMinute 必须是整数分钟（例如 240 表示 04:00 分界）' });
  }

  const dailyCap = input.dailyCap;
  if (!isInteger(dailyCap) || dailyCap < 0) {
    errors.push({ code: 'INVALID_INPUT', field: 'dailyCap', message: 'dailyCap 必须是非负整数分' });
  }

  const rawProducts = Array.isArray(input.products) ? input.products : null;
  if (!rawProducts || rawProducts.length === 0) {
    errors.push({ code: 'INVALID_INPUT', field: 'products', message: 'products 必须是非空数组' });
  }
  const products = [];
  for (const [i, p] of (rawProducts || []).entries()) {
    const perr = [];
    if (!p || typeof p !== 'object') {
      perr.push('产品必须是对象');
    } else {
      if (typeof p.id !== 'string' || p.id.trim() === '') perr.push('id 必须是非空字符串');
      if (!Array.isArray(p.systems) || p.systems.length === 0 || p.systems.some((s) => typeof s !== 'string' || !s)) {
        perr.push('systems 必须是非空字符串数组');
      }
      if (!isInteger(p.price) || p.price < 0) perr.push('price 必须是非负整数分');
      if (!isInteger(p.maxRides) || p.maxRides < 1) perr.push('maxRides 必须是 ≥1 的整数');
      if (!isInteger(p.windowMinutes) || p.windowMinutes < 0) perr.push('windowMinutes 必须是非负整数');
      if (typeof p.capEligible !== 'boolean') perr.push('capEligible 必须是布尔值');
    }
    if (perr.length) {
      errors.push({ code: 'INVALID_PRODUCT', field: `products[${i}]`, message: `产品 ${p && p.id ? p.id : i} 非法：${perr.join('；')}` });
    } else {
      products.push({
        id: p.id,
        systems: [...p.systems],
        price: p.price,
        maxRides: p.maxRides,
        windowMinutes: p.windowMinutes,
        capEligible: p.capEligible,
      });
    }
  }

  const rawRides = Array.isArray(input.rides) ? input.rides : null;
  if (!rawRides) errors.push({ code: 'INVALID_INPUT', field: 'rides', message: 'rides 必须是数组' });
  const rides = [];
  const seenIds = new Set();
  for (const [i, r] of (rawRides || []).entries()) {
    const rerr = [];
    if (!r || typeof r !== 'object') {
      rerr.push('乘次必须是对象');
    } else {
      if (typeof r.id !== 'string' || r.id.trim() === '') rerr.push('id 必须是非空字符串');
      else if (seenIds.has(r.id)) rerr.push(`id 重复：${r.id}`);
      if (!isInteger(r.minute)) rerr.push('minute 必须是整数');
      if (typeof r.system !== 'string' || r.system.trim() === '') rerr.push('system 必须是非空字符串');
    }
    if (rerr.length) {
      errors.push({ code: 'INVALID_RIDE', field: `rides[${i}]`, message: `乘次 ${r && r.id ? r.id : i} 非法：${rerr.join('；')}` });
    } else {
      seenIds.add(r.id);
      rides.push({ id: r.id, minute: r.minute, system: r.system });
    }
  }

  return { ok: errors.length === 0, errors, serviceDayStartMinute, dailyCap, products, rides };
}

/**
 * 校验一张候选票覆盖一段已按时间排序的连续乘次。
 * 返回 reasons 数组；为空表示合法。每个 reason 带稳定 code 与中文解释。
 */
export function checkSegment(product, segmentRides, serviceDayStartMinute) {
  const reasons = [];
  const seg = [...segmentRides].sort((a, b) => (a.minute - b.minute) || compareString(String(a.id), String(b.id)));
  if (seg.length === 0) {
    return [{ code: 'EMPTY_SEGMENT', message: '票没有覆盖任何乘次' }];
  }
  const first = seg[0];
  const allowed = new Set(product.systems);

  // 1) 系统匹配（不能覆盖系统不符的乘次）
  for (const r of seg) {
    if (!allowed.has(r.system)) {
      reasons.push({
        code: 'SYSTEM_MISMATCH',
        rideId: r.id,
        message: `系统不符：票种「${product.id}」仅适用系统 ${product.systems.join('、')}，而乘次 ${r.id}（minute=${r.minute}，${clockOf(r.minute)}）属于「${r.system}」。`,
        detail: { productId: product.id, rideId: r.id, system: r.system, allowedSystems: product.systems },
      });
      break;
    }
  }

  // 2) 最多覆盖乘次数
  if (seg.length > product.maxRides) {
    const overflow = seg[product.maxRides];
    reasons.push({
      code: 'MAX_RIDES_EXCEEDED',
      rideId: overflow ? overflow.id : null,
      message: `超出 maxRides：票种「${product.id}」最多覆盖 ${product.maxRides} 乘次，该方案却覆盖 ${seg.length} 乘次（${seg.map((r) => r.id).join('、')}）。`,
      detail: { productId: product.id, maxRides: product.maxRides, count: seg.length },
    });
  }

  // 3) 不能跨服务日（04:00 分界）
  const firstDay = serviceDayIndex(first.minute, serviceDayStartMinute);
  const boundary = serviceDayBounds(firstDay, serviceDayStartMinute).endMinute;
  for (const r of seg.slice(1)) {
    const day = serviceDayIndex(r.minute, serviceDayStartMinute);
    if (day !== firstDay) {
      reasons.push({
        code: 'CROSS_SERVICE_DAY',
        rideId: r.id,
        message: `跨服务日禁用：首乘次 ${first.id}（minute=${first.minute}，${clockOf(first.minute)}）属于服务日 ${firstDay}；乘次 ${r.id}（minute=${r.minute}，${clockOf(r.minute)}）属于服务日 ${day}。服务日在每天 04:00 分界（基准 serviceDayStartMinute=${serviceDayStartMinute}），本段分界点为 minute=${boundary}，一张票不能跨过它。`,
        detail: { productId: product.id, firstDay, rideDay: day, boundaryMinute: boundary, firstMinute: first.minute, rideMinute: r.minute },
      });
      break;
    }
  }

  // 4) 换乘窗口严格小于 firstMinute + windowMinutes（恰在截止点不算）
  const limit = first.minute + product.windowMinutes;
  for (const r of seg.slice(1)) {
    if (r.minute >= limit) {
      reasons.push({
        code: 'WINDOW_EXPIRED',
        rideId: r.id,
        message: `换乘过期：票种「${product.id}」的后续乘次必须严格早于首次乘次 minute+windowMinutes=${first.minute}+${product.windowMinutes}=${limit}（${clockOf(limit)}）；乘次 ${r.id} 的 minute=${r.minute}（${clockOf(r.minute)}）不满足严格小于${r.minute === limit ? '（恰好等于截止点，仍不合法）' : ''}。`,
        detail: { productId: product.id, firstMinute: first.minute, windowMinutes: product.windowMinutes, limit, actualMinute: r.minute, strict: '<' },
      });
      break;
    }
  }

  return reasons;
}

/** 把全部乘次按服务日分组（组内保持 (minute,id) 顺序，服务日升序）。 */
export function groupByServiceDay(rides, serviceDayStartMinute) {
  const sorted = sortRides(rides);
  const map = new Map();
  for (const r of sorted) {
    const day = serviceDayIndex(r.minute, serviceDayStartMinute);
    if (!map.has(day)) map.set(day, []);
    map.get(day).push(r);
  }
  return [...map.entries()].map(([serviceDay, dayRides]) => ({ serviceDay, rides: dayRides }));
}

/**
 * 枚举某服务日内每个起点 i、每个产品能形成的全部合法连续段。
 * byStart[i] 为从 rides[i] 开始的候选票（含不同长度）。
 */
function buildSegments(rides, products, serviceDayStartMinute) {
  const byStart = rides.map(() => []);
  for (const product of products) {
    for (let i = 0; i < rides.length; i += 1) {
      for (let j = i; j < rides.length; j += 1) {
        const segmentRides = rides.slice(i, j + 1);
        const reasons = checkSegment(product, segmentRides, serviceDayStartMinute);
        if (reasons.length > 0) break; // 约束随延长单调失效，首个非法前缀之后无需再试
        byStart[i].push({
          productId: product.id,
          product,
          start: i,
          end: j,
          rideIds: segmentRides.map((r) => r.id),
          price: product.price,
          capEligible: product.capEligible,
          windowMinutes: product.windowMinutes,
          maxRides: product.maxRides,
          systems: [...product.systems],
          firstMinute: rides[i].minute,
          lastMinute: rides[j].minute,
        });
      }
    }
  }
  return { byStart };
}

/**
 * 按票覆盖的首乘次顺序应用每日封顶，返回带实收/减免归属的票数据。
 * 合资格票：charged = min(price, 剩余额度)；不合资格票原价实收且不占额度。
 */
export function applyCap(segments, dailyCap) {
  let remaining = dailyCap;
  return segments.map((s, index) => {
    const capBefore = remaining;
    let charged = s.price;
    let capDiscount = 0;
    if (s.capEligible) {
      charged = Math.min(s.price, Math.max(0, remaining));
      capDiscount = s.price - charged;
      remaining -= charged;
    }
    return {
      index,
      productId: s.productId,
      rideIds: [...s.rideIds],
      price: s.price,
      charged,
      capDiscount,
      capEligible: !!s.capEligible,
      capRemainingBefore: capBefore,
      capRemainingAfter: remaining,
      firstRideId: s.rideIds[0],
      lastRideId: s.rideIds[s.rideIds.length - 1],
      windowMinutes: s.windowMinutes,
      maxRides: s.maxRides,
      systems: s.systems ? [...s.systems] : undefined,
    };
  });
}

function compareProductSeq(a, b) {
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i += 1) {
    const c = compareString(a[i], b[i]);
    if (c !== 0) return c;
  }
  return a.length - b.length;
}

/** 方案排序：总收费 → 票数少 → productId 序列字典序 → 枚举顺序（稳定兜底）。 */
function comparePlans(a, b) {
  if (a.total !== b.total) return a.total - b.total;
  if (a.ticketCount !== b.ticketCount) return a.ticketCount - b.ticketCount;
  const seq = compareProductSeq(a.productSeq, b.productSeq);
  if (seq !== 0) return seq;
  return a.order - b.order;
}

function describeTieRule(equalTotal, sameKey, best) {
  if (equalTotal.length <= 1) return '唯一最小收费组合';
  if (equalTotal.some((p) => p.ticketCount !== best.ticketCount)) return '总收费相同，按票数更少选择';
  if (sameKey.length > 1) return '总收费与票数相同、productId 序列也相同，按稳定枚举顺序选择';
  return '总收费与票数相同，按 productId 序列字典序选择';
}

/**
 * 逐乘次贪心基线：按时间顺序处理未覆盖乘次，在起点选票面价最低的适用产品
 * （同价按 products 声明顺序），并用该产品覆盖尽可能长的合法连续段。
 * 仅用作对照，不参与最优选择。
 */
function greedySolveDay(rides, products, startMinute, dailyCap, byStart) {
  const covered = new Set();
  const segments = [];
  for (let i = 0; i < rides.length; i += 1) {
    if (covered.has(rides[i].id)) continue;
    const candidates = byStart[i];
    if (candidates.length === 0) {
      return { feasible: false, total: null, tickets: [], capApplied: 0, rawTotal: null, ticketCount: 0, productSeq: [] };
    }
    let chosen = candidates[0];
    for (const c of candidates) {
      if (c.price < chosen.price || (c.price === chosen.price && products.findIndex((p) => p.id === c.productId) < products.findIndex((p) => p.id === chosen.productId))) {
        chosen = c;
      }
    }
    // 同一产品取最长合法段
    const longest = candidates.filter((c) => c.productId === chosen.productId).reduce((a, b) => (b.end > a.end ? b : a), chosen);
    segments.push(longest);
    for (let k = longest.start; k <= longest.end; k += 1) covered.add(rides[k].id);
  }
  const tickets = applyCap(segments, dailyCap);
  return {
    feasible: true,
    tickets,
    total: tickets.reduce((s, t) => s + t.charged, 0),
    capApplied: tickets.reduce((s, t) => s + t.capDiscount, 0),
    rawTotal: segments.reduce((s, c) => s + c.price, 0),
    ticketCount: segments.length,
    productSeq: segments.map((s) => s.productId),
  };
}

/** 对单个服务日求全局最优合法组合（穷举所有连续分区，规模为演示量级）。 */
function solveDay(serviceDay, startMinute, dailyCap, dayRides, products) {
  const rides = sortRides(dayRides);
  const bounds = serviceDayBounds(serviceDay, startMinute);
  const { byStart } = buildSegments(rides, products, startMinute);

  const scored = [];
  const chosen = [];
  let order = 0;
  const dfs = (i) => {
    if (i === rides.length) {
      const segments = chosen.slice();
      const tickets = applyCap(segments, dailyCap);
      scored.push({
        order: order += 1,
        segments: segments.map((s) => ({ productId: s.productId, rideIds: [...s.rideIds], price: s.price, capEligible: s.capEligible })),
        tickets,
        total: tickets.reduce((sum, t) => sum + t.charged, 0),
        capApplied: tickets.reduce((sum, t) => sum + t.capDiscount, 0),
        ticketCount: segments.length,
        productSeq: segments.map((s) => s.productId),
        rawTotal: segments.reduce((sum, c) => sum + c.price, 0),
      });
      return;
    }
    for (const candidate of byStart[i]) {
      chosen.push(candidate);
      dfs(candidate.end + 1);
      chosen.pop();
    }
  };
  dfs(0);

  const base = {
    serviceDay,
    startMinute: bounds.startMinute,
    endMinute: bounds.endMinute,
    clockStart: clockOf(bounds.startMinute),
    clockEnd: clockOf(bounds.endMinute),
    rides,
  };

  if (scored.length === 0) {
    const uncoveredIds = rides.filter((_, i) => byStart[i].length === 0).map((r) => r.id);
    const errors = [{
      code: 'NO_LEGAL_COVER',
      serviceDay,
      rideIds: uncoveredIds,
      message: `服务日 ${serviceDay}（${clockOf(bounds.startMinute)}–${clockOf(bounds.endMinute)}）不存在能覆盖全部乘次的合法票组合${uncoveredIds.length ? `；以下乘次没有任何匹配产品：${uncoveredIds.join('、')}` : ''}。`,
    }];
    return { ...base, total: null, tickets: [], capApplied: 0, errors, diagnostics: [], greedy: greedySolveDay(rides, products, startMinute, dailyCap, byStart), tieInfo: null };
  }

  scored.sort(comparePlans);
  const best = scored[0];
  const equalTotal = scored.filter((p) => p.total === best.total);
  const sameKey = equalTotal.filter((p) => p.ticketCount === best.ticketCount && compareProductSeq(p.productSeq, best.productSeq) === 0);
  const tieInfo = {
    planCount: scored.length,
    equalTotalCount: equalTotal.length,
    sameSequenceCount: sameKey.length,
    chosenProductSeq: best.productSeq,
    chosenRideGroups: best.segments.map((s) => s.rideIds),
    tieRule: describeTieRule(equalTotal, sameKey, best),
  };

  const greedy = greedySolveDay(rides, products, startMinute, dailyCap, byStart);
  const diagnostics = [];

  const trigger = best.tickets.find((t) => t.capDiscount > 0);
  if (trigger) {
    diagnostics.push({
      code: 'CAP_REACHED',
      tone: 'warn',
      title: 'dailyCap 封顶触发',
      message: `服务日 ${serviceDay}：按票覆盖首乘次顺序累计合资格票实收，第 ${trigger.index + 1} 张票「${trigger.productId}」（覆盖 ${trigger.rideIds.join('、')}）触达 dailyCap=${dailyCap} 分——该票原价 ${trigger.price} 分，触发前封顶额度仅剩 ${trigger.capRemainingBefore} 分，因此只收 ${trigger.charged} 分，封顶减免 ${trigger.capDiscount} 分；之后合资格票不再增加封顶累计。不合资格票不占此额度。`,
      detail: { dailyCap, triggerProductId: trigger.productId, triggerRideIds: trigger.rideIds, price: trigger.price, charged: trigger.charged, capDiscount: trigger.capDiscount, capRemainingBefore: trigger.capRemainingBefore },
    });
  } else {
    diagnostics.push({
      code: 'CAP_NOT_TRIGGERED',
      tone: 'info',
      title: '封顶未触发',
      message: `服务日 ${serviceDay} 的合资格票原价合计未超过 dailyCap=${dailyCap} 分，全部按原价实收，capApplied=0。`,
      detail: { dailyCap },
    });
  }

  if (greedy.feasible) {
    const worseFinal = greedy.total > best.total;
    const worseRaw = greedy.rawTotal > best.rawTotal;
    if (worseFinal || worseRaw) {
      diagnostics.push({
        code: 'GREEDY_NOT_OPTIMAL',
        tone: 'warn',
        title: '逐乘次贪心并非全局最优',
        message: `按时间顺序每来一乘次就买当前票面价最低的票：${greedy.ticketCount} 张票、原价合计 ${greedy.rawTotal} 分、封顶后实收 ${greedy.total} 分（productId 序列 [${greedy.productSeq.join(', ')}]）。全局比较全部合法组合后的最优解：${best.ticketCount} 张票、原价 ${best.rawTotal} 分、实收 ${best.total} 分（[${best.productSeq.join(', ')}]）。` +
          (worseFinal
            ? `贪心最终多收 ${greedy.total - best.total} 分。`
            : `两者封顶后总额同为 ${best.total} 分，但贪心原价多 ${greedy.rawTotal - best.rawTotal} 分、把可合并的换乘拆成了更贵的单票；一旦封顶额度更高，贪心会明显更贵。`),
        detail: {
          greedy: { total: greedy.total, rawTotal: greedy.rawTotal, ticketCount: greedy.ticketCount, productSeq: greedy.productSeq },
          optimal: { total: best.total, rawTotal: best.rawTotal, ticketCount: best.ticketCount, productSeq: best.productSeq },
          finalDelta: greedy.total - best.total,
          rawDelta: greedy.rawTotal - best.rawTotal,
        },
      });
    }
  }

  if (tieInfo.equalTotalCount > 1) {
    diagnostics.push({
      code: 'TIE_BREAK',
      tone: 'info',
      title: '同价组合的稳定平局规则',
      message: `服务日 ${serviceDay} 有 ${tieInfo.equalTotalCount} 个组合同为最小收费 ${best.total} 分；依次按「票数更少 → productId 序列字典序 → 稳定枚举顺序」选定 [${best.productSeq.join(', ')}]，覆盖分组 ${JSON.stringify(best.segments.map((s) => s.rideIds))}。`,
      detail: tieInfo,
    });
  }

  return {
    ...base,
    total: best.total,
    tickets: best.tickets,
    capApplied: best.capApplied,
    errors: [],
    diagnostics,
    greedy,
    tieInfo,
    optimalMeta: { ticketCount: best.ticketCount, productSeq: best.productSeq, rawTotal: best.rawTotal, planCount: scored.length },
  };
}

/**
 * 找出输入中“看起来便宜、但按规则不合法”的多乘次票候选（换乘显微镜）。
 * 对每个 maxRides≥2 的产品枚举所有长度 2..maxRides 的连续切片并校验。
 */
export function findTrapPlans(input) {
  const norm = normalizeFareInput(input);
  if (!norm.ok) return [];
  const { serviceDayStartMinute, products, rides } = norm;
  const sorted = sortRides(rides);
  const traps = [];
  const seen = new Set();
  for (const product of products) {
    if (product.maxRides < 2) continue;
    for (let i = 0; i < sorted.length; i += 1) {
      for (let len = 2; len <= product.maxRides && i + len <= sorted.length; len += 1) {
        const slice = sorted.slice(i, i + len);
        const reasons = checkSegment(product, slice, serviceDayStartMinute);
        if (reasons.length === 0) continue;
        const key = `${product.id}|${slice.map((r) => r.id).join('>')}`;
        if (seen.has(key)) continue;
        seen.add(key);
        traps.push({
          productId: product.id,
          price: product.price,
          maxRides: product.maxRides,
          windowMinutes: product.windowMinutes,
          rideIds: slice.map((r) => r.id),
          minutes: slice.map((r) => r.minute),
          systems: slice.map((r) => r.system),
          code: reasons[0].code,
          reasonCodes: reasons.map((r) => r.code),
          reasons,
          summary: reasons.map((r) => r.message).join(' '),
        });
      }
    }
  }
  // 系统都匹配、只差窗口/跨日/张数的“近miss”便宜换乘排在前面；同档按票价、时间稳定排序。
  traps.sort((a, b) => {
    const aSystem = a.reasonCodes.includes('SYSTEM_MISMATCH') ? 1 : 0;
    const bSystem = b.reasonCodes.includes('SYSTEM_MISMATCH') ? 1 : 0;
    if (aSystem !== bSystem) return aSystem - bSystem;
    if (a.price !== b.price) return a.price - b.price;
    return a.minutes[0] - b.minutes[0];
  });
  return traps;
}

/**
 * priceDay(input)：比较覆盖全部乘次的所有合法票组合，返回全局最小总收费及解释。
 * input 可包含多个服务日：按日分组、各自应用 dailyCap、分别优化；票不能跨日。
 * 返回 { total, tickets, capApplied, errors, days, diagnostics, traps }。
 * 任何服务日无法合法覆盖时 total=null 且 errors 非空，绝不返回漏乘次的成功总数。
 */
export function priceDay(input) {
  const norm = normalizeFareInput(input);
  if (!norm.ok) {
    return { total: null, tickets: [], capApplied: 0, errors: norm.errors, days: [], diagnostics: [], traps: [] };
  }
  const { serviceDayStartMinute, dailyCap, products, rides } = norm;

  if (rides.length === 0) {
    return {
      total: 0,
      tickets: [],
      capApplied: 0,
      errors: [],
      days: [],
      diagnostics: [{ code: 'EMPTY_DAY', tone: 'info', title: '无乘次', message: '输入没有任何乘次，收费 0 分。' }],
      traps: [],
      serviceDayStartMinute,
      dailyCap,
    };
  }

  const groups = groupByServiceDay(rides, serviceDayStartMinute);
  const days = groups.map((g) => solveDay(g.serviceDay, serviceDayStartMinute, dailyCap, g.rides, products));

  const errors = days.flatMap((d) => d.errors.map((e) => ({ ...e, serviceDay: d.serviceDay })));
  const tickets = days.flatMap((d) => d.tickets.map((t) => ({ ...t, serviceDay: d.serviceDay })));
  const capApplied = days.reduce((sum, d) => sum + d.capApplied, 0);
  const allCovered = days.every((d) => d.total !== null);
  const total = allCovered ? days.reduce((sum, d) => sum + d.total, 0) : null;
  const traps = findTrapPlans({ serviceDayStartMinute, dailyCap, products, rides });

  const trapDiagnostics = traps.slice(0, 8).map((t) => ({
    code: t.code,
    tone: 'danger',
    title: `非法候选：${t.productId} 覆盖 ${t.rideIds.join('、')}`,
    message: t.summary,
    detail: t,
  }));

  return {
    total,
    tickets,
    capApplied,
    errors,
    days,
    diagnostics: [...days.flatMap((d) => d.diagnostics), ...trapDiagnostics],
    traps,
    serviceDayStartMinute,
    dailyCap,
  };
}

/**
 * 校验并计价一个用户提出的完整（或 partial）票方案。
 * plan: [{ productId, rideIds }]；options.partial=true 时不要求覆盖全部乘次。
 */
export function evaluatePlan(input, plan, options = {}) {
  const partial = !!options.partial;
  const norm = normalizeFareInput(input);
  if (!norm.ok) {
    return { ok: false, total: null, tickets: [], capApplied: 0, errors: norm.errors, ticketChecks: [], diagnostics: [] };
  }
  const { serviceDayStartMinute, dailyCap, products, rides } = norm;
  const sorted = sortRides(rides);
  const indexById = new Map(sorted.map((r, i) => [r.id, i]));

  const errors = [];
  const ticketChecks = [];
  const segments = [];
  const used = new Map(); // rideId -> productId

  if (!Array.isArray(plan)) {
    return { ok: false, total: null, tickets: [], capApplied: 0, errors: [{ code: 'INVALID_PLAN', message: 'plan 必须是 [{productId, rideIds}] 数组' }], ticketChecks: [], diagnostics: [] };
  }

  plan.forEach((spec, pi) => {
    const check = { index: pi, productId: spec && spec.productId, rideIds: [], valid: false, reasons: [] };
    const product = products.find((p) => p.id === spec?.productId);
    if (!product) {
      check.reasons.push({ code: 'UNKNOWN_PRODUCT', message: `方案第 ${pi + 1} 张票引用了不存在的产品「${spec?.productId}」` });
      ticketChecks.push(check);
      errors.push({ code: 'UNKNOWN_PRODUCT', productId: spec?.productId });
      return;
    }
    const ids = Array.isArray(spec.rideIds) ? spec.rideIds : [];
    if (ids.length === 0) {
      check.reasons.push({ code: 'EMPTY_RIDE_IDS', message: `产品「${product.id}」的票没有 rideIds` });
      ticketChecks.push(check);
      return;
    }
    const missing = ids.filter((id) => !indexById.has(id));
    if (missing.length) {
      check.reasons.push({ code: 'UNKNOWN_RIDE', rideIds: missing, message: `乘次 id 不存在：${missing.join('、')}` });
      ticketChecks.push(check);
      errors.push({ code: 'UNKNOWN_RIDE', rideIds: missing });
      return;
    }
    if (new Set(ids).size !== ids.length) {
      check.reasons.push({ code: 'DUPLICATE_RIDE', message: `同一张票里重复引用了乘次：${ids.join('、')}` });
    }
    const indices = ids.map((id) => indexById.get(id));
    const sortedIndices = [...indices].sort((a, b) => a - b);
    const contiguous = sortedIndices.every((v, k) => k === 0 || v === sortedIndices[k - 1] + 1);
    if (!contiguous) {
      const skipped = [];
      for (let k = sortedIndices[0]; k <= sortedIndices[sortedIndices.length - 1]; k += 1) {
        if (!indices.includes(k)) skipped.push(sorted[k].id);
      }
      check.reasons.push({ code: 'GAP_NOT_CONTIGUOUS', rideIds: skipped, message: `票覆盖的乘次不连续：区间中跳过了 ${skipped.join('、')}；每张票必须覆盖连续乘次，不能跳过中间乘次。` });
    }
    for (const id of ids) {
      if (used.has(id)) {
        check.reasons.push({ code: 'OVERLAP', rideId: id, message: `乘次 ${id} 已被票「${used.get(id)}」覆盖，票之间不能重叠` });
      } else {
        used.set(id, product.id);
      }
    }
    const segRides = ids.map((id) => sorted[indexById.get(id)]);
    check.rideIds = sortRides(segRides).map((r) => r.id);
    check.reasons.push(...checkSegment(product, segRides, serviceDayStartMinute));
    check.valid = check.reasons.length === 0;
    ticketChecks.push(check);
    if (check.valid) {
      segments.push({ productId: product.id, product, rideIds: check.rideIds, price: product.price, capEligible: product.capEligible, windowMinutes: product.windowMinutes, maxRides: product.maxRides, systems: [...product.systems], firstMinute: sorted[indexById.get(check.rideIds[0])].minute, end: 0, start: 0 });
    }
  });

  if (!partial) {
    const uncovered = rides.filter((r) => !used.has(r.id)).map((r) => r.id);
    const extra = [...used.keys()].filter((id) => !indexById.has(id));
    if (uncovered.length) errors.push({ code: 'MISSING_RIDES', rideIds: uncovered, message: `方案未覆盖全部乘次，遗漏：${uncovered.join('、')}` });
    if (extra.length) errors.push({ code: 'UNKNOWN_RIDE', rideIds: extra });
  }

  const planValid = ticketChecks.every((c) => c.valid) && errors.length === 0 && (partial || used.size === rides.length);
  if (!planValid) {
    return { ok: false, total: null, tickets: [], capApplied: 0, errors, ticketChecks, diagnostics: ticketChecks.flatMap((c) => c.reasons) };
  }

  // 合法方案：按首乘次顺序、按服务日分别应用封顶
  segments.sort((a, b) => {
    const ia = indexById.get(a.rideIds[0]);
    const ib = indexById.get(b.rideIds[0]);
    return ia - ib;
  });
  const tickets = [];
  for (const group of groupByServiceDay(segments.flatMap((s) => s.rideIds.map((id) => sorted[indexById.get(id)])), serviceDayStartMinute)) {
    const daySegs = segments.filter((s) => serviceDayIndex(sorted[indexById.get(s.rideIds[0])].minute, serviceDayStartMinute) === group.serviceDay);
    const priced = applyCap(daySegs, dailyCap).map((t) => ({ ...t, serviceDay: group.serviceDay }));
    tickets.push(...priced);
  }
  const total = tickets.reduce((s, t) => s + t.charged, 0);
  const capApplied = tickets.reduce((s, t) => s + t.capDiscount, 0);
  return { ok: true, total, tickets, capApplied, errors: [], ticketChecks, diagnostics: [] };
}

/** 从 priceDay 分析结果构造 rideId → 收费归属映射。 */
export function attributionByRide(analysis) {
  const map = new Map();
  if (!analysis || !Array.isArray(analysis.tickets)) return map;
  for (const t of analysis.tickets) {
    for (const rideId of t.rideIds) {
      map.set(rideId, {
        productId: t.productId,
        ticketRideIds: [...t.rideIds],
        serviceDay: t.serviceDay ?? null,
        price: t.price,
        charged: t.charged,
        capDiscount: t.capDiscount,
        capEligible: !!t.capEligible,
      });
    }
  }
  return map;
}

function coverageKey(attr) {
  if (!attr) return null;
  return `${attr.serviceDay}|${attr.productId}|${attr.ticketRideIds.join(',')}`;
}

/** 对比两个更正版本，标出乘次增删改以及覆盖/封顶归属变化（含后续乘次级联）。 */
export function diffVersions(oldVersion, newVersion) {
  const oldRides = sortRides(oldVersion?.rides || []);
  const newRides = sortRides(newVersion?.rides || []);
  const oldMap = new Map(oldRides.map((r) => [r.id, r]));
  const newMap = new Map(newRides.map((r) => [r.id, r]));
  const idOrder = [];
  for (const r of oldRides) if (!idOrder.includes(r.id)) idOrder.push(r.id);
  for (const r of newRides) if (!idOrder.includes(r.id)) idOrder.push(r.id);

  const oldAttr = attributionByRide(oldVersion?.analysis);
  const newAttr = attributionByRide(newVersion?.analysis);

  const rideChanges = idOrder.map((rideId) => {
    const a = oldMap.get(rideId) || null;
    const b = newMap.get(rideId) || null;
    let status = 'unchanged';
    const fields = {};
    if (a && !b) status = 'removed';
    else if (!a && b) status = 'added';
    else if (a && b) {
      if (a.minute !== b.minute) fields.minute = { from: a.minute, to: b.minute };
      if (a.system !== b.system) fields.system = { from: a.system, to: b.system };
      if (Object.keys(fields).length > 0) status = 'corrected';
    }
    const before = oldAttr.get(rideId) || null;
    const after = newAttr.get(rideId) || null;
    const coverageChanged = coverageKey(before) !== coverageKey(after);
    const capChanged = !!before && !!after && (before.charged !== after.charged || before.capDiscount !== after.capDiscount);
    return { rideId, status, fields, before, after, coverageChanged, capChanged };
  });

  const oldDays = new Map((oldVersion?.analysis?.days || []).map((d) => [d.serviceDay, d]));
  const newDays = new Map((newVersion?.analysis?.days || []).map((d) => [d.serviceDay, d]));
  const daySet = new Set([...oldDays.keys(), ...newDays.keys()]);
  const dayDiffs = [...daySet].sort((x, y) => (x === null ? -1 : y === null ? 1 : x - y)).map((serviceDay) => {
    const a = oldDays.get(serviceDay) || null;
    const b = newDays.get(serviceDay) || null;
    return {
      serviceDay,
      before: a ? { total: a.total, capApplied: a.capApplied, ticketCount: a.tickets.length } : null,
      after: b ? { total: b.total, capApplied: b.capApplied, ticketCount: b.tickets.length } : null,
      totalDelta: a && b && a.total !== null && b.total !== null ? b.total - a.total : null,
    };
  });

  return {
    oldVersion: oldVersion?.version ?? null,
    newVersion: newVersion?.version ?? null,
    rideChanges,
    dayDiffs,
    summary: {
      added: rideChanges.filter((c) => c.status === 'added').length,
      removed: rideChanges.filter((c) => c.status === 'removed').length,
      corrected: rideChanges.filter((c) => c.status === 'corrected').length,
      coverageChanged: rideChanges.filter((c) => c.coverageChanged).length,
      capChanged: rideChanges.filter((c) => c.capChanged).length,
      affectedRideIds: rideChanges.filter((c) => c.coverageChanged || c.capChanged).map((c) => c.rideId),
    },
  };
}
