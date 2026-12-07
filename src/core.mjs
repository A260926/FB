// src/core.mjs
// 乐谱排练路线的公开有限模型编译器（无第三方依赖）。
// 严格按 INPUTS.md 的明确子集实现：
//   - 最多 16 个顺序小节、4 段反复、嵌套深度 2、每段 2 或 3 遍
//   - 边界为小节间整数 [start,end)；同边界先关旧段、确定不回跳后再开新段
//   - 房子(volta/ending)属于某一段反复，按 passes 过滤；不命中只略过该小节，
//     该段结束边界的关闭/回跳动作仍照常处理
//   - 导航子集：至多一个 D.C./D.S.，以及可选 To Coda / Fine
//   - D.C./D.S. 仅执行一次、清空反复栈；al=coda 后 To Coda 才生效，
//     al=fine 后 Fine 才终止；mode 不相符的指令只是谱面标记
//   - repeatsAfterJump=ignore 时跳转余程不推帧/不回跳，房子按 owner.times 最终遍过滤；
//     replay 时按正常结构重入（Coda 跳转后的余程同样适用该策略）
// 不声称覆盖所有出版习惯或 MusicXML 交换标准。

export const LIMITS = Object.freeze({
  measuresMax: 16,
  repeatsMax: 4,
  depthMax: 2,
  occurrencesMax: 512,
  repeatTimes: [2, 3],
});

const ASCII_TOKEN = /^[\x21-\x7E]+$/; // 非空、不含空白的可打印 ASCII

function isInt(v) {
  return typeof v === 'number' && Number.isInteger(v);
}

function invalid(errors) {
  return { status: 'invalid', occurrences: [], transitions: [], stoppedBy: null, errors };
}

function makeError(field, code, message, extra) {
  return { field, code, message, ...(extra || {}) };
}

/**
 * 校验输入并收集全部字段错误（不遇到第一个错误就停，方便页面逐位置指出）。
 * 返回 { ok, errors, model }；model 仅在 ok 时用于执行。
 */
function validateInput(input) {
  const errors = [];
  const fail = (field, code, message, extra) => {
    errors.push(makeError(field, code, message, extra));
  };

  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    return {
      ok: false,
      errors: [makeError('', 'input.not_object', '输入必须是谱面路线对象。')],
      model: null,
    };
  }

  // ---------- measures ----------
  const measuresRaw = input.measures;
  const measures = Array.isArray(measuresRaw) ? measuresRaw : [];
  if (!Array.isArray(measuresRaw)) {
    fail('measures', 'measures.missing', 'measures 必须是包含 1..16 个小节的数组。');
  } else if (measures.length < 1 || measures.length > LIMITS.measuresMax) {
    fail('measures', 'measures.count', `小节数量必须在 1..${LIMITS.measuresMax} 之间，当前为 ${measures.length}。`);
  }

  const measureIds = new Set();
  const measureIndex = new Map();
  measures.forEach((m, i) => {
    const field = `measures[${i}]`;
    if (!m || typeof m !== 'object' || Array.isArray(m)) {
      fail(field, 'measure.not_object', `第 ${i + 1} 个小节必须是 {id,label} 对象。`);
      return;
    }
    if (typeof m.id !== 'string' || !ASCII_TOKEN.test(m.id)) {
      fail(`${field}.id`, 'measure.id_bad', `第 ${i + 1} 个小节的 id 必须是非空 ASCII 标识。`);
    } else if (measureIds.has(m.id)) {
      fail(`${field}.id`, 'measure.id_duplicate', `小节 id「${m.id}」重复，id 必须唯一。`);
    } else {
      measureIds.add(m.id);
      measureIndex.set(m.id, i);
    }
    if (m.label != null && typeof m.label !== 'string') {
      fail(`${field}.label`, 'measure.label_bad', `小节「${m.id || i + 1}」的 label 必须是显示文字字符串。`);
    }
  });

  const N = measures.length; // 边界总数：边界 0 在第一小节前，边界 N 在最后小节后

  // ---------- repeats ----------
  const repeatsRaw = input.repeats;
  const repeats = Array.isArray(repeatsRaw) ? repeatsRaw : [];
  if (repeatsRaw != null && !Array.isArray(repeatsRaw)) {
    fail('repeats', 'repeats.not_array', 'repeats 必须是数组（可为空数组）。');
  } else if (repeats.length > LIMITS.repeatsMax) {
    fail('repeats', 'repeats.count', `反复段最多 ${LIMITS.repeatsMax} 段，当前为 ${repeats.length}。`);
  }

  const repeatIds = new Set();
  const validRepeats = [];
  repeats.forEach((r, i) => {
    const field = `repeats[${i}]`;
    if (!r || typeof r !== 'object' || Array.isArray(r)) {
      fail(field, 'repeat.not_object', `第 ${i + 1} 段反复必须是对象。`);
      return;
    }
    let rangeOk = true;

    if (typeof r.id !== 'string' || !ASCII_TOKEN.test(r.id)) {
      fail(`${field}.id`, 'repeat.id_bad', `第 ${i + 1} 段反复的 id 必须是非空 ASCII 标识。`);
    } else if (repeatIds.has(r.id)) {
      fail(`${field}.id`, 'repeat.id_duplicate', `反复 id「${r.id}」重复，id 必须唯一。`);
    } else {
      repeatIds.add(r.id);
    }

    if (!isInt(r.start)) {
      fail(`${field}.start`, 'repeat.range_bad', `反复「${r.id || i + 1}」的 start 必须是整数边界。`);
      rangeOk = false;
    } else if (r.start < 0 || r.start >= N) {
      fail(`${field}.start`, 'repeat.start_out_of_range', `反复「${r.id || i + 1}」start=${r.start} 超出边界范围 [0,${Math.max(0, N - 1)}]。`);
      rangeOk = false;
    }
    if (!isInt(r.end)) {
      fail(`${field}.end`, 'repeat.range_bad', `反复「${r.id || i + 1}」的 end 必须是整数边界。`);
      rangeOk = false;
    } else if (r.end <= 0 || r.end > N) {
      fail(`${field}.end`, 'repeat.end_out_of_range', `反复「${r.id || i + 1}」end=${r.end} 超出边界范围 [1,${N}]。`);
      rangeOk = false;
    }
    if (isInt(r.start) && isInt(r.end) && r.start >= r.end) {
      fail(`${field}`, 'repeat.empty_range', `反复「${r.id || i + 1}」要求 start<end，当前 [${r.start},${r.end})。`);
      rangeOk = false;
    }

    if (!isInt(r.times) || !LIMITS.repeatTimes.includes(r.times)) {
      fail(`${field}.times`, 'repeat.times_bad', `反复「${r.id || i + 1}」的 times 只能是 2 或 3，当前为 ${String(r.times)}。`);
    }

    // ---------- endings(volta 房子) ----------
    const endingsRaw = r.endings;
    const endings = Array.isArray(endingsRaw) ? endingsRaw : [];
    if (endingsRaw != null && !Array.isArray(endingsRaw)) {
      fail(`${field}.endings`, 'endings.not_array', `反复「${r.id || i + 1}」的 endings 必须是数组。`);
    }
    const validEndings = [];
    endings.forEach((e, j) => {
      const ef = `${field}.endings[${j}]`;
      if (!e || typeof e !== 'object' || Array.isArray(e)) {
        fail(ef, 'ending.not_object', `反复「${r.id || i + 1}」的第 ${j + 1} 个房子必须是对象。`);
        return;
      }
      let eOk = true;;
      if (!isInt(e.start) || !isInt(e.end)) {
        fail(`${ef}.start/end`, 'ending.range_bad', `房子 [${String(e.start)},${String(e.end)}) 的边界必须是整数。`);
        eOk = false;
      } else {
        if (isInt(r.start) && isInt(r.end) && (e.start < r.start || e.end > r.end)) {
          fail(ef, 'ending.outside_owner', `房子 [${e.start},${e.end}) 必须是所属反复「${r.id || i + 1}」[${r.start},${r.end}) 的子区间。`);
          eOk = false;
        }
        if (e.start >= e.end) {
          fail(ef, 'ending.empty_range', `房子范围要求 start<end，当前 [${e.start},${e.end})。`);
          eOk = false;
        }
      }
      if (!Array.isArray(e.passes) || e.passes.length === 0) {
        fail(`${ef}.passes`, 'ending.passes_bad', `房子 [${String(e.start)},${String(e.end)}) 的 passes 必须是非空整数数组。`);
        eOk = false;
      } else {
        const seen = new Set();
        for (const p of e.passes) {
          if (!isInt(p) || p < 1 || (isInt(r.times) && p > r.times)) {
            fail(`${ef}.passes`, 'ending.pass_out_of_range', `房子 [${String(e.start)},${String(e.end)}) 的遍数 ${String(p)} 必须是 1..${isInt(r.times) ? r.times : 3} 的整数。`);
            eOk = false;
          } else if (seen.has(p)) {
            fail(`${ef}.passes`, 'ending.pass_duplicate', `房子 [${e.start},${e.end}) 的 passes 中遍数 ${p} 重复。`);
            eOk = false;
          }
          seen.add(p);
        }
      }
      if (eOk) validEndings.push({ start: e.start, end: e.end, passes: [...new Set(e.passes)].sort((a, b) => a - b) });
    });

    // 同一反复内房子不得重叠（首尾相接允许）
    for (let a = 0; a < validEndings.length; a++) {
      for (let b = a + 1; b < validEndings.length; b++) {
        const e1 = validEndings[a];
        const e2 = validEndings[b];
        if (!(e1.end <= e2.start || e2.end <= e1.start)) {
          fail(
            `${field}.endings`,
            'ending.overlap',
            `反复「${r.id || i + 1}」的房子 [${e1.start},${e1.end}) 与 [${e2.start},${e2.end}) 重叠；同一反复内房子不得相交。`,
            { related: `repeats[${i}].endings` },
          );
        }
      }
    }

    if (rangeOk) {
      validRepeats.push({
        index: i,
        id: typeof r.id === 'string' ? r.id : `#${i + 1}`,
        start: r.start,
        end: r.end,
        times: isInt(r.times) ? r.times : 2,
        endings: validEndings,
      });
    }
  });

  // ---------- 反复区间结构：相离或真包含；相同/交叉 invalid；深度<=2 ----------
  const contains = (outer, inner) =>
    outer.start <= inner.start && inner.end <= outer.end &&
    !(outer.start === inner.start && outer.end === inner.end);

  for (let i = 0; i < validRepeats.length; i++) {
    for (let j = i + 1; j < validRepeats.length; j++) {
      const a = validRepeats[i];
      const b = validRepeats[j];
      const disjoint = a.end <= b.start || b.end <= a.start;
      if (a.start === b.start && a.end === b.end) {
        fail(`repeats[${j}]`, 'repeat.identical', `反复「${b.id}」[${b.start},${b.end}) 与「${a.id}」[${a.start},${a.end}) 范围完全相同；完全相同的反复段不允许。`, { related: `repeats[${i}]` });
      } else if (disjoint) {
        // 相离（含共享边界）允许
      } else if (contains(a, b) || contains(b, a)) {
        // 真包含（含同起点/同终点）允许
      } else {
        fail(
          `repeats[${j}]`,
          'repeat.crossing',
          `反复「${b.id}」[${b.start},${b.end}) 与「${a.id}」[${a.start},${a.end}) 交叉重叠；反复范围只能相离或真包含，不能交叉。`,
          { related: `repeats[${i}]`, ranges: [[a.start, a.end], [b.start, b.end]] },
        );
      }
    }
  }

  // 计算嵌套深度（父段 = 直接包含它的最小段）
  const depthOf = new Map();
  const parentOf = new Map();
  for (const r of validRepeats) {
    const containers = validRepeats.filter((q) => q !== r && contains(q, r));
    containers.sort((x, y) => (x.end - x.start) - (y.end - y.start)); // 最小包含者为父
    parentOf.set(r.id, containers[0] || null);
  }
  const calcDepth = (r, seen = new Set()) => {
    if (depthOf.has(r.id)) return depthOf.get(r.id);
    if (seen.has(r.id)) return 1; // 结构校验已保证无环
    seen.add(r.id);
    const parent = parentOf.get(r.id);
    const d = parent ? calcDepth(parent, seen) + 1 : 1;
    depthOf.set(r.id, d);
    return d;
  };
  for (const r of validRepeats) {
    const d = calcDepth(r);
    if (d > LIMITS.depthMax) {
      fail(`repeats[${r.index}]`, 'repeat.depth', `反复「${r.id}」的嵌套深度为 ${d}，超过最大深度 ${LIMITS.depthMax}。`);
    }
  }

  // 房子不得与所属段内的任何内嵌反复区间有非空交集
  for (const r of validRepeats) {
    const nested = validRepeats.filter((q) => q !== r && contains(r, q));
    r.endings.forEach((e, ei) => {
      for (const q of nested) {
        const overlapStart = Math.max(e.start, q.start);
        const overlapEnd = Math.min(e.end, q.end);
        if (overlapStart < overlapEnd) {
          fail(
            `repeats[${r.index}].endings[${ei}]`,
            'ending.crosses_nested_repeat',
            `「${r.id}」的房子 [${e.start},${e.end}) 与内嵌反复「${q.id}」[${q.start},${q.end}) 相交；房子不能覆盖内嵌反复的起止边界。`,
            { related: `repeats[${q.index}]` },
          );
        }
      }
    });
  }

  // ---------- Segno / Coda 标记 ----------
  const segnoRaw = input.segno;
  const codaRaw = input.coda;
  const segno = {};
  const coda = {};
  const checkMarks = (raw, kind, target) => {
    if (raw == null) return;
    if (typeof raw !== 'object' || Array.isArray(raw)) {
      fail(kind, `${kind}.not_object`, `${kind} 必须是 名字->边界 的对象。`);
      return;
    }
    for (const [name, boundary] of Object.entries(raw)) {
      const field = `${kind}.${name}`;
      if (!name) fail(field, 'mark.name_empty', `${kind} 中存在空名字。`);
      if (!isInt(boundary)) {
        fail(field, 'mark.boundary_bad', `${kind}「${name}」的目标边界必须是整数，当前为 ${String(boundary)}。`);
        continue;
      }
      if (boundary < 0 || boundary >= N) {
        fail(field, 'mark.boundary_out_of_range', `${kind}「${name}」目标边界 ${boundary} 超出小节起始边界范围 [0,${Math.max(0, N - 1)}]。`);
      }
      for (const r of validRepeats) {
        if (r.start < boundary && boundary < r.end) {
          fail(field, 'mark.inside_repeat', `${kind}「${name}」目标边界 ${boundary} 位于反复「${r.id}」[${r.start},${r.end}) 的严格内部；标记只能放在反复端点或之外。`, { related: `repeats[${r.index}]` });
        }
      }
      target[name] = boundary;
    }
  };
  checkMarks(segnoRaw, 'segno', segno);
  checkMarks(codaRaw, 'coda', coda);
  for (const name of Object.keys(segno)) {
    if (Object.prototype.hasOwnProperty.call(coda, name)) {
      fail(`coda.${name}`, 'mark.name_duplicate', `名字「${name}」同时用于 Segno 和 Coda；标记名字必须全局唯一。`);
    }
  }

  // ---------- navigation ----------
  const navRaw = input.navigation;
  const navigation = new Map();
  if (navRaw != null && (typeof navRaw !== 'object' || Array.isArray(navRaw))) {
    fail('navigation', 'navigation.not_object', 'navigation 必须是 小节id -> 指令 的对象。');
  } else if (navRaw && typeof navRaw === 'object') {
    let dcDsCount = 0;
    let toCodaCount = 0;
    let fineCount = 0;
    let hasFine = false;
    let hasToCoda = false;
    let dcDsWithCodaAl = false;

    for (const [measureId, instr] of Object.entries(navRaw)) {
      const field = `navigation.${measureId}`;
      const mi = measureIndex.get(measureId);
      if (mi == null) {
        fail(field, 'nav.measure_missing', `导航指令挂在不存在的小节 id「${measureId}」上；目标小节必须存在。`);
      }
      if (!instr || typeof instr !== 'object' || Array.isArray(instr)) {
        fail(field, 'nav.instruction_bad', `小节「${measureId}」的导航指令必须是对象。`);
        continue;
      }
      const kind = instr.kind;
      if (kind === 'dc' || kind === 'ds') {
        dcDsCount += 1;
        const al = instr.al === undefined ? 'none' : instr.al;
        if (!['none', 'fine', 'coda'].includes(al)) {
          fail(`${field}.al`, 'nav.al_bad', `D.C./D.S. 的 al 只能是 none/fine/coda，当前为 ${String(instr.al)}。`);
        }
        if (al === 'coda') dcDsWithCodaAl = true;
        if (kind === 'ds') {
          if (typeof instr.target !== 'string' || !Object.prototype.hasOwnProperty.call(segno, instr.target)) {
            fail(`${field}.target`, 'nav.target_missing', `D.S. 的 Segno 目标「${String(instr.target)}」不存在；悬空目标直接指出，不猜解释。`);
          } else if (mi != null && !(segno[instr.target] < mi)) {
            fail(`${field}.target`, 'nav.ds_target_not_before', `D.S.「${measureId}」(小节边界 ${mi}) 的 Segno「${instr.target}」在边界 ${segno[instr.target]}，必须在自身小节之前。`);
          }
        }
        navigation.set(measureId, { ...instr, al });
      } else if (kind === 'toCoda') {
        toCodaCount += 1;
        hasToCoda = true;
        if (typeof instr.target !== 'string' || !Object.prototype.hasOwnProperty.call(coda, instr.target)) {
          fail(`${field}.target`, 'nav.target_missing', `To Coda 的 Coda 目标「${String(instr.target)}」不存在；悬空目标直接指出。`);
        } else if (mi != null && !(coda[instr.target] > mi)) {
          fail(`${field}.target`, 'nav.coda_target_not_after', `To Coda「${measureId}」(小节边界 ${mi}) 的 Coda「${instr.target}」在边界 ${coda[instr.target]}，必须在自身小节之后。`);
        }
        navigation.set(measureId, { ...instr });
      } else if (kind === 'fine') {
        fineCount += 1;
        hasFine = true;
        navigation.set(measureId, { ...instr });
      } else {
        fail(`${field}.kind`, 'nav.kind_bad', `小节「${measureId}」的指令 kind「${String(kind)}」不在公开子集 dc/ds/toCoda/fine 中。`);
      }
    }

    if (dcDsCount > 1) fail('navigation', 'nav.too_many_dc_ds', `整份文档至多一个 D.C. 或 D.S.，当前有 ${dcDsCount} 个。`);
    if (toCodaCount > 1) fail('navigation', 'nav.too_many_tocoda', `整份文档至多一个 To Coda，当前有 ${toCodaCount} 个。`);
    if (fineCount > 1) fail('navigation', 'nav.too_many_fine', `整份文档至多一个 Fine，当前有 ${fineCount} 个。`);

    // al 交叉引用（即便相关指令在当前路线不会执行，也要静态校验）
    for (const [measureId, instr] of navigation) {
      if ((instr.kind === 'dc' || instr.kind === 'ds') && instr.al === 'fine' && !hasFine) {
        fail(`navigation.${measureId}.al`, 'nav.al_fine_without_fine', `该 D.C./D.S. 的 al=fine，但文档中没有 Fine 指令。`);
      }
      if ((instr.kind === 'dc' || instr.kind === 'ds') && instr.al === 'coda' && !hasToCoda) {
        fail(`navigation.${measureId}.al`, 'nav.al_coda_without_tocoda', `该 D.C./D.S. 的 al=coda，但文档中没有 To Coda 指令。`);
      }
    }
    void dcDsWithCodaAl;
  }

  // ---------- 策略与预算 ----------
  if (input.repeatsAfterJump !== undefined && input.repeatsAfterJump !== 'ignore' && input.repeatsAfterJump !== 'replay') {
    fail('repeatsAfterJump', 'strategy_bad', `repeatsAfterJump 只能是 ignore 或 replay，当前为 ${String(input.repeatsAfterJump)}。`);
  }
  if (input.maxOccurrences !== undefined) {
    if (!isInt(input.maxOccurrences) || input.maxOccurrences < 1 || input.maxOccurrences > LIMITS.occurrencesMax) {
      fail('maxOccurrences', 'budget_bad', `maxOccurrences 必须是 1..${LIMITS.occurrencesMax} 的整数，当前为 ${String(input.maxOccurrences)}。`);
    }
  }

  const model = {
    measures: measures.map((m, i) => ({ id: m?.id ?? `m${i + 1}`, label: m?.label != null ? String(m.label) : (m?.id ?? `m${i + 1}`) })),
    N,
    repeats: validRepeats,
    repeatById: new Map(validRepeats.map((r) => [r.id, r])),
    segno,
    coda,
    navigation,
    strategy: input.repeatsAfterJump === 'replay' ? 'replay' : 'ignore',
    maxOccurrences: isInt(input.maxOccurrences) ? input.maxOccurrences : LIMITS.occurrencesMax,
  };
  return { ok: errors.length === 0, errors, model };
}

function houseAt(repeat, p) {
  for (const e of repeat.endings) {
    if (e.start <= p && p < e.end) return e;
  }
  return null;
}

/**
 * 执行编译。调用前输入已通过 validateInput。
 */
function simulate(model) {
  const { measures, N, repeats, repeatById, segno, coda, navigation, strategy, maxOccurrences } = model;

  const startsAt = new Map();
  for (const r of repeats) {
    if (!startsAt.has(r.start)) startsAt.set(r.start, []);
    startsAt.get(r.start).push(r);
  }
  // 同起点真包含时外段（end 更大）先开，保证栈外->内
  for (const list of startsAt.values()) {
    list.sort((a, b) => a.start - b.start || b.end - a.end);
  }

  const occurrences = [];
  const transitions = [];
  const visitCount = new Map();

  let p = 0; // 当前边界（== 当前待处理小节的 0-based 下标）
  /** @type {{repeatId:string,pass:number}[]} 外->内 */
  const stack = [];
  let mode = 'none'; // none | fine | coda：由最近一次实际执行的 dc/ds 的 al 设定
  let afterJump = false; // 发生过 dc/ds/coda 非线性跳转
  let dcDsUsed = false; // 唯一的 D.C./D.S. 只执行一次
  let pendingReason = 'start'; // 非线性边的原因保留到下一次实际发生（跨被略过房子）
  let stoppedBy = null;
  let status = 'ok';
  let budgetError = null;
  let steps = 0;
  const MAX_STEPS = 200000; // 结构有界，仅作防御性兜底

  const addTransition = (kind, fields) => {
    transitions.push({ kind, at: occurrences.length, repeatId: null, pass: null, ...fields });
  };

  while (true) {
    if (++steps > MAX_STEPS) {
      return invalid([makeError('', 'engine.bound', '路线展开超过防御性步数上限，输入结构可能违反有界假设。')]);
    }

    // ===== 阶段 A：边界 p 的反复关闭/回跳，由内到外 =====
    let backed = false;
    for (;;) {
      let idx = -1;
      for (let i = stack.length - 1; i >= 0; i--) {
        const r = repeatById.get(stack[i].repeatId);
        if (r && r.end === p) { idx = i; break; }
      }
      if (idx === -1) break;

      const frame = stack[idx];
      const r = repeatById.get(frame.repeatId);
      if (frame.pass < r.times) {
        // 本遍未完成：pass+1，回该段 start，保留帧；不再处理 p 处其他关闭/开启
        frame.pass += 1;
        addTransition('repeat-back', { from: p, to: r.start, repeatId: r.id, pass: frame.pass });
        p = r.start;
        pendingReason = 'repeat'; // 非线性边：原因保留到下一次实际发生（跨被略过房子）
        backed = true;
        break;
      }
      // 最后一遍：弹出该帧，继续处理同边界外层
      addTransition('repeat-exit', { from: p, to: null, repeatId: r.id, pass: frame.pass });
      stack.splice(idx, 1);
    }
    if (backed) continue; // 回跳到 start，下一轮在新边界处理（帧保留，不会重复开启）

    // ===== 阶段 B：开启 start=p 且不活动的段，外到内 =====
    const ignoreRemainder = afterJump && strategy === 'ignore';
    if (!ignoreRemainder) {
      const opening = startsAt.get(p);
      if (opening) {
        for (const r of opening) {
          if (stack.some((f) => f.repeatId === r.id)) continue;
          stack.push({ repeatId: r.id, pass: 1 });
          addTransition('repeat-enter', { from: p, to: p, repeatId: r.id, pass: 1 });
        }
      }
    }

    // p=N：处理完关闭动作后自然结束
    if (p >= N) {
      stoppedBy = 'end';
      break;
    }

    const measure = measures[p];

    // ===== 房子过滤：当前栈全部所属段的房子共同决定 =====
    let skip = null;
    if (!ignoreRemainder) {
      for (const frame of stack) {
        const r = repeatById.get(frame.repeatId);
        const e = houseAt(r, p);
        if (e && !e.passes.includes(frame.pass)) {
          skip = { ownerId: r.id, pass: frame.pass, ending: e };
          break;
        }
      }
    } else {
      // 跳转后的 ignore 余程：不推帧，所有房子按所属段最终遍(times)过滤
      for (const r of repeats) {
        const e = houseAt(r, p);
        if (e && !e.passes.includes(r.times)) {
          skip = { ownerId: r.id, pass: r.times, ending: e };
          break;
        }
      }
    }

    if (skip) {
      // 只略过其中小节：记 ending-skip，p+1；不产生 occurrence、不执行该小节导航。
      // 逐边界推进保证该段结束边界的关闭/回跳仍会在后续迭代处理。
      addTransition('ending-skip', {
        from: p,
        to: p + 1,
        repeatId: skip.ownerId,
        pass: skip.pass,
        measureId: measure.id,
        endingStart: skip.ending.start,
        endingEnd: skip.ending.end,
        passes: [...skip.ending.passes],
      });
      p += 1;
      continue;
    }

    // ===== 预算：只有下一次发生会超预算时才截断 =====
    if (occurrences.length >= maxOccurrences) {
      status = 'limit';
      budgetError = makeError(
        'maxOccurrences',
        'budget.exceeded',
        `路线的下一次发生将超过预算 ${maxOccurrences} 次；以下为恰好 ${maxOccurrences} 次的前缀，不是完整路线。`,
        { limit: maxOccurrences },
      );
      break;
    }

    // ===== 产生 occurrence（不能把谱面数组复制几遍，每次都是独立发生） =====
    const visit = (visitCount.get(measure.id) || 0) + 1;
    visitCount.set(measure.id, visit);
    const occurrence = {
      id: `${measure.id}#${visit}`,
      measureId: measure.id,
      visit,
      passPath: stack.map((f) => ({ repeatId: f.repeatId, pass: f.pass })),
      reason: pendingReason,
    };
    occurrences.push(occurrence);
    pendingReason = 'linear'; // 原因已被本次实际发生消费

    // ===== 执行该小节导航（指令在所在小节确实发生后才执行） =====
    const instr = navigation.get(measure.id);
    if (instr) {
      if (instr.kind === 'dc' || instr.kind === 'ds') {
        if (!dcDsUsed) {
          dcDsUsed = true;
          const target = instr.kind === 'dc' ? 0 : segno[instr.target];
          addTransition(instr.kind, {
            from: p,
            to: target,
            al: instr.al,
            ...(instr.kind === 'ds' ? { targetName: instr.target } : {}),
          });
          stack.length = 0; // 清空活动反复栈
          afterJump = true;
          mode = instr.al; // none | fine | coda
          pendingReason = instr.kind; // 'dc' | 'ds'
          p = target; // 跳转优先于随后边界的反复关闭
          continue;
        }
        // 已执行过：同指令此后只是谱面标记
      } else if (instr.kind === 'toCoda') {
        if (mode === 'coda') {
          const target = coda[instr.target];
          addTransition('coda', { from: p, to: target, targetName: instr.target });
          stack.length = 0;
          mode = 'none'; // 不能再次跳 Coda；coda 跳转不重置 afterJump
          pendingReason = 'coda';
          p = target;
          continue;
        }
        // mode 不相符（含首次经过 mode=none）：仅谱面标记
      } else if (instr.kind === 'fine') {
        if (mode === 'fine') {
          addTransition('fine', { from: p, to: null });
          stoppedBy = 'fine';
          status = 'ok';
          break;
        }
        // mode 不相符：仅谱面标记
      }
    }

    p += 1;
  }

  if (status === 'limit') {
    return { status: 'limit', occurrences, transitions, stoppedBy: null, errors: [budgetError] };
  }
  return { status: 'ok', occurrences, transitions, stoppedBy, errors: [] };
}

/**
 * 编译入口。返回 {status, occurrences, transitions, stoppedBy, errors}。
 * status: 'ok' | 'invalid' | 'limit'
 */
export function compileRoadmap(input) {
  const { ok, errors, model } = validateInput(input);
  if (!ok) return invalid(errors);
  return simulate(model);
}

export default { compileRoadmap, LIMITS };
