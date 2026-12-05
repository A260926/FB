// SVG 版面几何（纯函数，不触碰 DOM）：
// 把状态 + 扫描结果 + 正在检视的候选排列成词片层、边界控件、
// 重音层、模板层、音步括号与来源映射带的坐标描述，供 svg.mjs 渲染，
// 也供 Node 测试校验列位置与双来源汇合。

export const BOARD = {
  padX: 26,
  gridX0: 52, // 第一个音节列的左边界基准
  colPitch: 72, // 音节列间距
  chipY: 60, // 词片顶 y
  chipH: 48,
  chipGap: 22, // 词片之间的间距（容纳 +停顿 按钮）
  pauseW: 46,
  pillY: 26, // 省音控件中心 y
  slotTextY: 140, // 音节文字基线
  stressY: 186, // 实际重音标记中心
  meterY: 240, // 模板标记中心
  footY: 272, // 音步括号 y
  footLabelY: 292,
  sourceY0: 322, // 来源映射首行基线
  sourceRowH: 15,
  bottomPad: 16
};

const PALETTE = ['#2f54eb', '#0e8a6d', '#d46b08', '#c41d7f', '#722ed1', '#08979c', '#cf1322', '#ad8b00'];

export function chipWidthForWord(text, locked = false) {
  const base = Math.max(80, Math.min(172, String(text).length * 11 + 38));
  return locked ? base + 18 : base;
}

// 候选对比小条的几何。
export function stripGeometry(candidate, opts = {}) {
  const pitch = opts.pitch ?? 26;
  const pad = opts.pad ?? 10;
  const n = candidate.slots.length;
  const width = pad * 2 + n * pitch;
  const height = opts.height ?? 46;
  const cols = candidate.slots.map((slot, i) => ({
    index: i,
    cx: pad + i * pitch + pitch / 2,
    actual: slot.stress,
    expected: candidate.target[i],
    mismatch: slot.stress !== candidate.target[i],
    merged: slot.kind === 'merged'
  }));
  return { width, height, cols };
}

export function computeBoardLayout(state, scan, candidate) {
  const B = BOARD;
  const chipByUid = new Map();
  const chips = [];
  let x = B.padX;

  for (const item of state.items ?? []) {
    if (item.kind === 'pause') {
      const w = B.pauseW;
      const chip = {
        uid: item.uid,
        kind: 'pause',
        pauseType: item.pauseType ?? 'caesura',
        x,
        y: B.chipY,
        w,
        h: B.chipH,
        cx: x + w / 2
      };
      chips.push(chip);
      chipByUid.set(item.uid, chip);
      x += w + B.chipGap;
    } else {
      const wv = scan.wordByUid?.get(item.uid);
      const locked = !!wv?.lockActive;
      const w = chipWidthForWord(wv?.text ?? item.wordId, locked);
      const assignment = candidate?.assignment?.find((a) => a.uid === item.uid);
      const chip = {
        uid: item.uid,
        kind: 'word',
        wordId: item.wordId,
        text: wv?.text ?? item.wordId,
        gloss: wv?.gloss ?? '',
        locked,
        lockReadingId: wv?.lock?.readingId ?? null,
        viewingReadingId: assignment?.readingId ?? null,
        stresses: assignment?.stresses ?? wv?.readings?.[0]?.stresses ?? [],
        x,
        y: B.chipY,
        w,
        h: B.chipH,
        cx: x + w / 2
      };
      chips.push(chip);
      chipByUid.set(item.uid, chip);
      x += w + B.chipGap;
    }
  }
  const chipsEnd = x - B.chipGap;

  // 词片颜色（按词片顺序循环取色），用于连接线与来源标签。
  const colorByUid = new Map();
  let colorI = 0;
  for (const c of chips) {
    if (c.kind === 'word') {
      colorByUid.set(c.uid, PALETTE[colorI % PALETTE.length]);
      colorI += 1;
    }
  }

  const n = candidate?.slots?.length ?? 0;
  const colCx = (i) => B.gridX0 + i * B.colPitch + B.colPitch / 2;
  const gridWidth = B.gridX0 + n * B.colPitch + 44;
  const width = Math.max(chipsEnd + B.padX, gridWidth, 320);

  // 词片之间的“插入停顿”按钮位置（每个相邻片间隙一个）。
  const gaps = [];
  for (let i = 0; i < chips.length - 1; i += 1) {
    const a = chips[i];
    const b = chips[i + 1];
    gaps.push({ index: i, x: (a.x + a.w + b.x) / 2, y: B.chipY + B.chipH / 2 });
  }

  // 省音边界控件（仅相邻词片）。
  const boundaryPills = (scan.boundaries ?? []).map((b) => {
    const ca = chipByUid.get(b.aUid);
    const cb = chipByUid.get(b.bUid);
    if (!ca || !cb) return null;
    const gx = (ca.x + ca.w + cb.x) / 2;
    return {
      key: b.key,
      gx,
      y: B.pillY,
      w: b.elided ? 104 : 76,
      h: 22,
      elided: b.elided,
      eligible: b.eligible,
      ruleName: b.ruleName,
      matchRuleIds: b.matchRuleIds
    };
  }).filter(Boolean);

  // 音节列 + 重音/模板对照。
  const columns = (candidate?.slots ?? []).map((slot, i) => ({
    index: i,
    cx: colCx(i),
    slot,
    actual: slot.stress,
    expected: candidate.target[i],
    matched: slot.stress === candidate.target[i]
  }));

  // 来源连接线：每个源音节一条从词片底部到列顶的曲线；省并列两条汇合。
  const connectors = [];
  for (const col of columns) {
    for (const src of col.slot.sources) {
      const chip = chipByUid.get(src.uid);
      if (!chip) continue;
      connectors.push({
        slotIndex: col.index,
        uid: src.uid,
        color: colorByUid.get(src.uid) ?? '#86909c',
        d: `M ${chip.cx} ${B.chipY + B.chipH + 2} C ${chip.cx} ${B.chipY + 26}, ${col.cx} ${B.slotTextY - 26}, ${col.cx} ${B.slotTextY - 12}`
      });
    }
  }

  // 音步括号（模板音步长度，本练习为 2）。
  const footLen = scan.meter?.foot?.length ?? 2;
  const feet = [];
  let footNo = 1;
  for (let start = 0; start < n; start += footLen) {
    const idxs = [];
    for (let k = 0; k < footLen && start + k < n; k += 1) idxs.push(start + k);
    const first = columns[idxs[0]];
    const last = columns[idxs[idxs.length - 1]];
    const x1 = first.cx - 26;
    const x2 = last.cx + 26;
    const pattern = idxs.map((i) => (scan.meter.foot[i % footLen] === 1 ? '强' : '弱')).join('→');
    feet.push({ no: footNo++, x1, x2, y: B.footY, label: `第 ${footNo - 1} 音步 · ${pattern}`, center: (x1 + x2) / 2 });
  }

  const maxSourceLines = Math.max(1, ...columns.map((c) => c.slot.sources.length));
  const height = B.sourceY0 + maxSourceLines * B.sourceRowH + B.bottomPad + 18;

  return {
    width,
    height,
    chips,
    gaps,
    boundaryPills,
    columns,
    connectors,
    feet,
    colorByUid,
    chipByUid,
    meter: scan.meter,
    empty: n === 0
  };
}
