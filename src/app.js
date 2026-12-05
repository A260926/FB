// 教学页交互层：收益编辑、结果渲染、锁定实验、旧解对照、课堂过程日志。
// 数学全部在 rat.mjs / linsolve.mjs / game.mjs 中以精确有理数完成。
import { Rat, R, parseMatrix } from './rat.mjs';
import {
  EXAMPLES,
  analyzeGame,
  analyzeLock,
  solutionDigest,
  diffDigest,
  brGraph2x2,
} from './game.mjs';
import { formatExpr, formatDateTime } from './format.mjs';
import { h, clear, renderMatrixSVG, renderBRGraph, renderFactorPlot } from './svg.js';

const LS_LOG = 'bimatrix-classroom-log-v1';
const LS_STATE = 'bimatrix-classroom-state-v1';

const $ = (sel) => document.querySelector(sel);

const state = {
  m: 2,
  n: 2,
  cellsA: EXAMPLES[0].A.map((r) => r.map(String)),
  cellsB: EXAMPLES[0].B.map((r) => r.map(String)),
  exampleId: 'pennies',
  game: null,
  parseErrors: [],
  openIds: new Set(),
  autoOpenAll: true,
  compare: null,
  log: [],
  lock: { candId: null, side: 'p', index: 0, valueText: '1/2' },
  lastLock: null,
};

/* ---------------- 持久化 ---------------- */

function loadPersisted() {
  try {
    const rawLog = localStorage.getItem(LS_LOG);
    if (rawLog) {
      const parsed = JSON.parse(rawLog);
      if (Array.isArray(parsed)) state.log = parsed;
    }
  } catch {
    state.log = [];
  }
  try {
    const raw = localStorage.getItem(LS_STATE);
    if (raw) {
      const s = JSON.parse(raw);
      if (s && Array.isArray(s.cellsA) && Array.isArray(s.cellsB)) {
        state.m = s.m ?? s.cellsA.length;
        state.n = s.n ?? s.cellsA[0]?.length ?? 2;
        state.cellsA = s.cellsA;
        state.cellsB = s.cellsB;
        state.exampleId = s.exampleId ?? null;
        if (s.lock) state.lock = { ...state.lock, ...s.lock };
      }
    }
  } catch {
    /* 忽略损坏的本地状态 */
  }
}

function persistLog() {
  try {
    localStorage.setItem(LS_LOG, JSON.stringify(state.log.slice(0, 300)));
  } catch {
    /* 存储不可用时仅保留内存记录 */
  }
}

function persistState() {
  try {
    localStorage.setItem(
      LS_STATE,
      JSON.stringify({
        m: state.m,
        n: state.n,
        cellsA: state.cellsA,
        cellsB: state.cellsB,
        exampleId: state.exampleId,
        lock: state.lock,
      }),
    );
  } catch {
    /* ignore */
  }
}

function snapshotA() {
  return state.cellsA.map((r) => r.slice());
}
function snapshotB() {
  return state.cellsB.map((r) => r.slice());
}

function addLog(entry) {
  const e = {
    id: `e${Date.now().toString(36)}${Math.random().toString(36).slice(2, 7)}`,
    ts: Date.now(),
    ...entry,
  };
  state.log.unshift(e);
  if (state.log.length > 300) state.log.length = 300;
  persistLog();
  renderLog();
  return e;
}

/* ---------------- 编辑器 ---------------- */

function buildEditor() {
  const wrap = $('#editor-wrap');
  clear(wrap);
  const table = h('table', { class: 'pay-editor', 'aria-label': '双矩阵收益编辑表' });
  const thead = h('thead');
  const hr = h('tr');
  hr.appendChild(h('th', { class: 'corner' }, ['格子内：A 行收益 / B 列收益']));
  for (let j = 0; j < state.n; j++) {
    hr.appendChild(h('th', { class: 'col-head', scope: 'col' }, [`列策略 ${j + 1}`]));
  }
  thead.appendChild(hr);
  table.appendChild(thead);

  const tbody = h('tbody');
  for (let i = 0; i < state.m; i++) {
    const tr = h('tr');
    tr.appendChild(h('th', { class: 'row-head', scope: 'row' }, [`行策略 ${i + 1}`]));
    for (let j = 0; j < state.n; j++) {
      const cell = h('div', { class: 'pay-cell' });
      cell.appendChild(h('div', { class: 'cell-tag t-a' }, ['A · 行收益']));
      const inA = h('input', {
        type: 'text',
        value: state.cellsA[i][j],
        'data-side': 'A',
        'data-i': String(i),
        'data-j': String(j),
        inputmode: 'decimal',
        'aria-label': `行策略${i + 1}对列策略${j + 1}的行玩家收益`,
        autocomplete: 'off',
        spellcheck: 'false',
      });
      inA.classList.add('a');
      cell.appendChild(inA);
      cell.appendChild(h('div', { class: 'cell-tag t-b' }, ['B · 列收益']));
      const inB = h('input', {
        type: 'text',
        value: state.cellsB[i][j],
        'data-side': 'B',
        'data-i': String(i),
        'data-j': String(j),
        inputmode: 'decimal',
        'aria-label': `行策略${i + 1}对列策略${j + 1}的列玩家收益`,
        autocomplete: 'off',
        spellcheck: 'false',
      });
      inB.classList.add('b');
      cell.appendChild(inB);
      const td = h('td', {});
      td.appendChild(cell);
      tr.appendChild(td);
    }
    tbody.appendChild(tr);
  }
  table.appendChild(tbody);
  wrap.appendChild(table);
}

function markInvalidInputs(errors) {
  const bad = new Set(errors.map((e) => `${e.side || 'A'}:${e.i}:${e.j}`));
  document.querySelectorAll('#editor-wrap input').forEach((inp) => {
    const key = `${inp.dataset.side}:${inp.dataset.i}:${inp.dataset.j}`;
    inp.classList.toggle('invalid', bad.has(key));
  });
}

/* ---------------- 求解与总渲染 ---------------- */

let analysisTimer = null;
let editLogTimer = null;

function scheduleRefresh() {
  clearTimeout(analysisTimer);
  analysisTimer = setTimeout(refresh, 110);
}

function scheduleEditLog() {
  clearTimeout(editLogTimer);
  editLogTimer = setTimeout(() => {
    const pa = parseMatrix(state.cellsA);
    const pb = parseMatrix(state.cellsB);
    if (pa.errors.length || pb.errors.length) return; // 非法输入不记入过程快照
    const last = state.log.find((e) => e.A && e.B);
    let changed = 0;
    if (last) {
      for (let i = 0; i < state.m; i++) {
        for (let j = 0; j < state.n; j++) {
          if (String(last.A[i]?.[j] ?? '') !== String(state.cellsA[i][j])) changed++;
          if (String(last.B[i]?.[j] ?? '') !== String(state.cellsB[i][j])) changed++;
        }
      }
    }
    addLog({
      kind: 'edit',
      title: `修改收益（${changed} 个收益格相对上一版本变动）`,
      detail: '课堂编辑过程已按时间保存，可随时恢复该版本或与当前解对照',
      A: snapshotA(),
      B: snapshotB(),
      m: state.m,
      n: state.n,
    });
  }, 750);
}

function refresh() {
  const pa = parseMatrix(state.cellsA);
  const pb = parseMatrix(state.cellsB);
  const errors = [...pa.errors, ...pb.errors.map((e) => ({ ...e, side: 'B' }))];
  state.parseErrors = errors;
  markInvalidInputs(errors);
  const errBox = $('#parse-error');
  if (errors.length) {
    errBox.hidden = false;
    const preview = errors
      .slice(0, 4)
      .map((e) => `${e.side === 'B' ? 'B' : 'A'} 第${e.i + 1}行第${e.j + 1}格「${e.value}」`)
      .join('；');
    errBox.textContent = `有 ${errors.length} 个收益无法解析（${preview}）。请输入整数、小数或分数（如 1/2）；下方结果暂沿用最近一组有效收益。`;
    return;
  }
  errBox.hidden = true;
  const game = analyzeGame(pa.matrix, pb.matrix);
  state.game = game;
  renderAll(game);
  persistState();
}

function renderAll(game) {
  renderExampleActive();
  renderMatrix(game);
  renderPureSummary(game);
  renderOverview(game);
  renderBR(game);
  renderCandidates(game);
  renderLockPanel(game);
  renderCompare();
}

function renderExampleActive() {
  document.querySelectorAll('.example-btn').forEach((b) => {
    b.classList.toggle('active', b.dataset.id === state.exampleId);
  });
}

function renderMatrix(game) {
  renderMatrixSVG($('#matrix-svg'), game);
}

function renderPureSummary(game) {
  const box = $('#pure-summary');
  clear(box);
  if (game.pureNE.length === 0) {
    box.appendChild(h('span', { class: 'pure-empty' }, ['当前收益下没有纯策略纳什均衡 → 请查看混合策略候选与最佳回应图']));
  } else {
    for (const e of game.pureNE) {
      box.appendChild(
        h('span', { class: 'pure-chip' }, [
          `★ 纯均衡（行${e.i + 1}, 列${e.j + 1}）`,
          h('span', { class: 'muted' }, [`收益 (${e.rowPay.toString()}, ${e.colPay.toString()})`]),
        ]),
      );
    }
  }
  const br = h('div', { class: 'br-text' });
  const line1 = h('div');
  line1.appendChild(document.createTextNode('行玩家对各列纯策略的最佳回应：'));
  game.brRowToCol.forEach((rows, j) => {
    line1.appendChild(h('b', { class: 'r' }, [`列${j + 1} → 行${rows.map((i) => i + 1).join('、')}；`]));
  });
  const line2 = h('div');
  line2.appendChild(document.createTextNode('列玩家对各行纯策略的最佳回应：'));
  game.brColToRow.forEach((cols, i) => {
    line2.appendChild(h('b', { class: 'c' }, [`行${i + 1} → 列${cols.map((j) => j + 1).join('、')}；`]));
  });
  br.append(line1, line2);
  box.appendChild(br);
}

function renderOverview(game) {
  const box = $('#overview');
  clear(box);
  const retained = game.candidates.filter((c) => c.verdict === 'retain');
  const continuum = retained.filter((c) => c.kind === 'continuum');
  const pointMixed = retained.filter((c) => c.kind === 'point');
  const stats = [
    { num: String(game.pureNE.length), lbl: '纯策略均衡格子', cls: 's-ne' },
    { num: String(pointMixed.length), lbl: '点状混合候选', cls: 's-row' },
    { num: String(continuum.length), lbl: '连续集合候选（区间/多边形）', cls: 's-col' },
    { num: String(game.candidates.length - retained.length), lbl: '被剔除支持集候选', cls: 's-bad' },
  ];
  const grid = h('div', { class: 'overview-grid' });
  for (const s of stats) {
    grid.appendChild(
      h('div', { class: `stat ${s.cls}` }, [h('div', { class: 'num' }, [s.num]), h('div', { class: 'lbl' }, [s.lbl])]),
    );
  }
  box.appendChild(grid);
  const note = h('div', { class: 'overview-note' });
  note.innerHTML =
    `共枚举 <strong>${game.candidates.length}</strong> 个非空支持集对，保留 <strong>${retained.length}</strong> 个、剔除 <strong>${game.candidates.length - retained.length}</strong> 个。` +
    (continuum.length
      ? ' 检测到退化欠定：均衡以线段/区间（可能是多条拼接）给出，卡片中列出全部精确端点。'
      : ' 所有保留候选均为孤立点（纯策略或唯一混合）。') +
    ' 每张候选卡都给出方程、精确概率与逐项检验证据。';
  box.appendChild(note);
}

function renderBR(game) {
  const wrap = $('#br-graph-wrap');
  clear(wrap);
  if (game.m !== 2 || game.n !== 2) {
    wrap.appendChild(h('h3', {}, ['最佳回应对应图']));
    wrap.appendChild(
      h('p', { class: 'br-caption' }, [
        '最佳回应对应图在双方均为 2 个策略时以 (p₁, q₁) 平面绘制；当前存在 3 策略方，请查看③矩阵高亮与⑤中各候选的概率轴/单纯形图。',
      ]),
    );
    return;
  }
  const graph = brGraph2x2(game);
  wrap.appendChild(h('h3', {}, ['最佳回应对应图（蓝＝行玩家，橙＝列玩家；绿色＝枚举得到的均衡集合）']));
  wrap.appendChild(
    h('p', { class: 'br-caption' }, [
      '横轴 p₁ 为行玩家选策略 1 的概率，纵轴 q₁ 为列玩家选策略 1 的概率。实线为纯策略最佳回应边，虚线为无差异时的整段；' +
        '两组对应关系的交点（含重叠线段）就是纳什均衡。图中绿色形状与⑤的保留候选一一对应。',
    ]),
  );
  const mount = h('div', {});
  wrap.appendChild(mount);
  renderBRGraph(mount, graph, game);
  const legend = h('div', { class: 'br-legend' });
  legend.innerHTML =
    '<span><i style="border-color:#2563eb"></i>行玩家最佳回应</span>' +
    '<span><i style="border-color:#ea580c"></i>列玩家最佳回应</span>' +
    '<span><i style="border-color:#16a34a;border-top-width:6px"></i>均衡点 / 线段 / 区域</span>' +
    '<span><i style="border-color:#dc2626;border-top-style:dashed"></i>锁定概率</span>';
  wrap.appendChild(legend);
}

/* ---------------- 候选卡片 ---------------- */

function checkItem(kind, html) {
  const li = h('li');
  const mark = h('span', { class: `check-mark ${kind}` }, [kind === 'ok' ? '✓' : kind === 'bad' ? '✗' : 'i']);
  const detail = h('span', { class: 'check-detail' });
  detail.innerHTML = html;
  li.append(mark, detail);
  return li;
}

function dotLocal(coeff, x) {
  let acc = R(0);
  for (let i = 0; i < coeff.length; i++) acc = acc.add(coeff[i].mul(x[i]));
  return acc;
}

function buildChecksList(f) {
  const ul = h('ul', { class: 'check-list' });
  if (!f.consistent) {
    ul.appendChild(checkItem('bad', `无差异/归一方程联立失败：${f.problems[0]?.message ?? '方程组矛盾，该支持集不可能让集内收益相等。'}`));
    return ul;
  }
  ul.appendChild(
    checkItem(
      'ok',
      `方程求解：${f.equations.length} 个方程（含归一化），消元秩 ${f.solve.rank}，自由参数维 ${f.solve.basis.length}；通解由精确有理数基向量给出。`,
    ),
  );

  const rep = f.region.type !== 'empty' ? f.region.verticesLocal[0] : f.solve.x0;
  const forms = f.spec.equalPayForms || [];
  if (forms.length && rep) {
    const vals = forms.map((fm) => dotLocal(fm.coeff, rep));
    const common = vals[0];
    const allEq = vals.every((v) => v.eq(common));
    let evidence = forms.map((fm, k) => `${fm.label} 期望 = <span class="mono">${vals[k].toString()}</span>`).join('，');
    if (f.region.type !== 'point' && f.region.type !== 'empty') {
      const commons = f.region.verticesLocal.map((vx) => dotLocal(forms[0].coeff, vx));
      let lo = commons[0];
      let hi = commons[0];
      for (const v of commons.slice(1)) {
        if (v.lt(lo)) lo = v;
        if (v.gt(hi)) hi = v;
      }
      if (!lo.eq(hi)) evidence += `；沿均衡集合公共收益范围 <span class="mono">[${lo.toString()}, ${hi.toString()}]</span>`;
    }
    ul.appendChild(checkItem(allEq ? 'ok' : 'bad', `集内无差异检验：${evidence} ${allEq ? '→ 集内策略收益相等 ✓' : '→ 仍不相等 ✗'}`));
  }

  for (const it of f.checks.nonnegItems) {
    let valText;
    if (it.value instanceof Rat) {
      valText = `${it.label} = <span class="mono">${it.value.toString()}</span>`;
    } else if (it.min instanceof Rat && it.max instanceof Rat) {
      valText = `${it.label} ∈ <span class="mono">[${it.min.toString()}, ${it.max.toString()}]</span>`;
    } else {
      valText = `${it.label}：在方程解族上不存在非负可行取值（精确负值见下方失效说明，不裁零）`;
    }
    ul.appendChild(
      checkItem(
        it.ok ? 'ok' : 'bad',
        `非负与归一检验：归一化 Σ 概率 = 1 由方程精确保证；${valText} ${
          it.ok ? '≥ 0 ✓' : '<span class="bad-text">非负检验未通过，解非法；不得把负值裁零，候选剔除 ✗</span>'
        }`,
      ),
    );
  }

  if (!f.checks.outsideItems.length) {
    ul.appendChild(checkItem('info', '集外最优性检验：该玩家的全部纯策略都在本支持集内，没有集外策略需要比较。'));
  } else {
    for (const it of f.checks.outsideItems) {
      const rangeTxt =
        it.minMargin && it.maxMargin
          ? `可行集合上差额范围 <span class="mono">[${it.minMargin.toString()}, ${it.maxMargin.toString()}]</span>`
          : `<span class="mono">${it.marginExpr}</span>`;
      ul.appendChild(
        checkItem(
          it.ok ? 'ok' : 'bad',
          `集外检验 ${it.label}：支持集内收益 − 集外收益 = <span class="mono">${it.marginExpr}</span>；${rangeTxt}，${
            it.ok ? '差额始终 ≥ 0，集外策略不能得到更高收益 ✓' : '<span class="bad-text">差额 &lt; 0：集外策略收益更高，约束失效 ✗</span>'
          }`,
        ),
      );
    }
  }

  for (const p of f.problems) {
    ul.appendChild(checkItem('bad', p.message));
  }
  return ul;
}

function buildEquationList(f) {
  const ul = h('ul', { class: 'eq-list' });
  for (const eq of f.equations) {
    const li = h('li', { class: eq.kind === 'lock' ? 'lock-eq' : '' });
    li.appendChild(h('span', { class: 'eq-kind' }, [eq.label]));
    li.appendChild(document.createTextNode(formatExpr(eq.coeff, f.varLabels, { rhs: eq.rhs })));
    ul.appendChild(li);
  }
  return ul;
}

function buildSolutionLine(f) {
  const wrap = h('div', { class: 'solution-line' });
  if (!f.consistent) {
    wrap.innerHTML = '<span class="bad-text">线性方程组无解（矛盾），不存在满足无差异条件的概率。</span>';
    return wrap;
  }
  if (f.solve.basis.length === 0) {
    wrap.appendChild(
      document.createTextNode('唯一线性解（支持集局部变量，顺序 ' + f.varLabels.join(', ') + '）：'),
    );
    wrap.appendChild(h('span', { class: 'mono' }, [` x = ${formatVecLocal(f.solve.x0)}`]));
  } else {
    wrap.appendChild(document.createTextNode(`仿射解族（自由参数维 ${f.solve.basis.length}）：x₀ = `));
    wrap.appendChild(h('span', { class: 'mono' }, [formatVecLocal(f.solve.x0)]));
    f.solve.basis.forEach((v, k) => {
      wrap.appendChild(document.createTextNode(`；t${k + 1} 方向 v${k + 1} = `));
      wrap.appendChild(h('span', { class: 'mono' }, [formatVecLocal(v)]));
    });
  }
  return wrap;
}

function formatVecLocal(v) {
  return '(' + v.map((x) => x.toString()).join(', ') + ')';
}

function buildEndpointTable(f) {
  const r = f.region;
  if (r.type !== 'segment' && r.type !== 'polygon') return null;
  const table = h('table', { class: 'endpoint-table' });
  const thead = h('thead');
  const hr = h('tr');
  hr.appendChild(h('th', {}, [r.type === 'segment' ? '端点' : '区域顶点']));
  f.varLabels.forEach((lb) => hr.appendChild(h('th', {}, [lb])));
  hr.appendChild(h('th', {}, ['完整概率向量（含集外 0）']));
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = h('tbody');
  r.verticesLocal.forEach((local, idx) => {
    const tr = h('tr');
    tr.appendChild(h('td', { class: 'mono' }, [r.type === 'segment' ? (idx === 0 ? '端点 A' : '端点 B') : `V${idx + 1}`]));
    local.forEach((x) => tr.appendChild(h('td', { class: 'mono' }, [x.toString()])));
    tr.appendChild(h('td', { class: 'mono' }, [formatVecLocal(r.verticesFull[idx])]));
    tbody.appendChild(tr);
  });
  table.appendChild(tbody);
  return table;
}

function buildFactorBlock(f, roleTitle) {
  const block = h('div', { class: `factor-block ${f.side === 'row' ? 'row-factor' : 'col-factor'}` });
  block.appendChild(h('h4', {}, [roleTitle]));
  block.appendChild(buildEquationList(f));
  block.appendChild(buildSolutionLine(f));
  block.appendChild(buildChecksList(f));
  const plotMount = h('div', { class: 'factor-plot plot-mount' });
  plotMount.dataset.side = f.side;
  block.appendChild(plotMount);
  const table = buildEndpointTable(f);
  if (table) block.appendChild(table);
  return block;
}

function kindLabel(c) {
  if (c.kind === 'pure') return '纯策略均衡';
  if (c.kind === 'point') return '唯一混合候选（点）';
  if (c.kind === 'continuum') return '退化连续集合（区间/线段/多边形）';
  return '不可行支持集';
}

function buildCandidateCard(c) {
  const card = h('article', { class: `cand ${c.verdict}${state.openIds.has(c.id) || (state.autoOpenAll && c.verdict === 'retain') ? ' open' : ''}`, 'data-id': c.id });
  const head = h('div', { class: 'cand-head', role: 'button', tabindex: '0', 'aria-expanded': 'false' });

  const badges = h('div', { class: 'head-badges', style: 'display:flex;gap:6px;align-items:center' });
  badges.appendChild(h('span', { class: `badge ${c.verdict}` }, [c.verdict === 'retain' ? '保留' : '剔除']));
  if (c.boundary) badges.appendChild(h('span', { class: 'badge boundary' }, ['含边界零概率']));

  const main = h('div', { class: 'head-main', style: 'min-width:0' });
  main.appendChild(h('div', { class: 'cand-title' }, [`支持集 行{${c.SR.map((i) => i + 1).join(',')}} × 列{${c.SC.map((j) => j + 1).join(',')}}`]));
  main.appendChild(h('div', { class: 'cand-kind' }, [kindLabel(c) + `　·　${c.id}`]));

  const lockBtn = h('button', { class: 'btn btn-small btn-lock', type: 'button', 'data-lock': c.id }, ['🔒 锁定实验']);
  const chev = h('span', { class: 'chev', 'aria-hidden': 'true' }, ['▾']);

  head.append(badges, main, lockBtn, chev);
  if (c.verdict === 'retain') {
    head.appendChild(h('div', { class: 'cand-summary-line' }, [c.summary]));
  } else {
    head.appendChild(h('div', { class: 'cand-reason-line' }, [c.reasons[0] ?? '约束检验未通过']));
  }

  const body = h('div', { class: 'cand-body' });
  body.hidden = !(state.openIds.has(c.id) || (state.autoOpenAll && c.verdict === 'retain'));

  const banner = h('div', { class: `verdict-banner ${c.verdict === 'retain' ? 'ok' : 'no'}` });
  if (c.verdict === 'retain') {
    let txt = `✓ 保留：该支持集对构成合法纳什均衡。${kindLabel(c)}。`;
    if (c.boundary) txt += ' 注意：集合中存在支持集内概率为 0 的边界点，其实际支撑是更小的支持集（已由对应候选给出）。';
    banner.textContent = txt;
  } else {
    const list = h('div');
    c.reasons.forEach((r) => list.appendChild(h('div', { style: 'margin:2px 0' }, ['· ' + r])));
    banner.appendChild(document.createTextNode('✗ 剔除：'));
    banner.appendChild(list);
  }
  body.appendChild(banner);

  body.appendChild(buildFactorBlock(c.p, '行玩家混合 p —— 用列玩家收益 B 建立“列策略无差异”方程'));
  body.appendChild(buildFactorBlock(c.q, '列玩家混合 q —— 用行玩家收益 A 建立“行策略无差异”方程'));

  card.append(head, body);
  return card;
}

function renderCandidates(game) {
  const box = $('#candidates');
  clear(box);
  const sorted = game.candidates.slice().sort((a, b) => {
    const rank = (c) => (c.verdict === 'retain' ? (c.kind === 'continuum' ? 0 : c.kind === 'pure' ? 1 : 2) : 3);
    return rank(a) - rank(b) || a.id.localeCompare(b.id);
  });
  for (const c of sorted) box.appendChild(buildCandidateCard(c));

  // 挂载 SVG 图（需要在卡片进入文档后）
  box.querySelectorAll('.plot-mount').forEach((mount) => {
    const card = mount.closest('.cand');
    const c = game.candidates.find((x) => x.id === card.dataset.id);
    const factor = mount.dataset.side === 'p' ? c.p : c.q;
    renderFactorPlot(mount, factor);
  });
}

function syncOpenFromDOM() {
  state.openIds = new Set();
  document.querySelectorAll('#candidates .cand.open').forEach((card) => state.openIds.add(card.dataset.id));
  state.autoOpenAll = false;
}

/* ---------------- 锁定面板 ---------------- */

function representativeValue(factor, globalIndex) {
  const r = factor.coordRanges.find((c) => c.global === globalIndex);
  if (!r) return R(0);
  if (r.min.eq(r.max)) return r.min;
  return r.min.add(r.max).div(R(2));
}

function ensureLockDefault(game) {
  const exists = state.lock.candId && game.candidates.some((c) => c.id === state.lock.candId);
  if (exists) {
    const cand = game.candidates.find((c) => c.id === state.lock.candId);
    if (state.lock.side === 'p' && state.lock.index >= game.m) state.lock.index = 0;
    if (state.lock.side === 'q' && state.lock.index >= game.n) state.lock.index = 0;
    return;
  }
  const retained = game.candidates.filter((c) => c.verdict === 'retain');
  const pool = retained.length ? retained : game.candidates;
  pool.sort((a, b) => {
    const score = (c) => (c.kind === 'continuum' ? 100 : 0) + c.SR.length + c.SC.length;
    return score(b) - score(a);
  });
  const cand = pool[0] || game.candidates[0];
  state.lock.candId = cand.id;
  const contSide = cand.kind === 'continuum' ? (cand.q.region.type !== 'point' ? 'q' : cand.p.region.type !== 'point' ? 'p' : 'q') : 'p';
  state.lock.side = contSide;
  const factor = contSide === 'p' ? cand.p : cand.q;
  state.lock.index = factor.spec.ownSupport[0] ?? 0;
  state.lock.valueText = representativeValue(factor, state.lock.index).toString();
}

function renderLockPanel(game) {
  ensureLockDefault(game);
  const panel = $('#lock-panel');
  clear(panel);

  const controls = h('div', { class: 'lock-controls' });

  // 候选选择
  const labCand = h('label', {}, ['支持集候选（含被剔除者，可做反例实验）']);
  const selCand = h('select', { id: 'lock-cand' });
  for (const c of game.candidates) {
    const opt = h('option', { value: c.id }, [`${c.id}　${c.verdict === 'retain' ? '保留' : '剔除'} · ${kindLabel(c)}`]);
    selCand.appendChild(opt);
  }
  selCand.value = state.lock.candId;
  labCand.appendChild(selCand);
  controls.appendChild(labCand);

  // 锁定对象
  const labSide = h('label', {}, ['锁定哪位玩家的概率']);
  const selSide = h('select', { id: 'lock-side' });
  selSide.appendChild(h('option', { value: 'p' }, ['行玩家混合 p']));
  selSide.appendChild(h('option', { value: 'q' }, ['列玩家混合 q']));
  selSide.value = state.lock.side;
  labSide.appendChild(selSide);
  controls.appendChild(labSide);

  // 坐标
  const dim = state.lock.side === 'p' ? game.m : game.n;
  const labIdx = h('label', {}, ['锁定的概率坐标（哪个纯策略）']);
  const selIdx = h('select', { id: 'lock-index' });
  for (let i = 0; i < dim; i++) {
    selIdx.appendChild(h('option', { value: String(i) }, [`${state.lock.side === 'p' ? '行' : '列'}策略 ${i + 1} 的概率`]));
  }
  if (state.lock.index >= dim) state.lock.index = 0;
  selIdx.value = String(state.lock.index);
  labIdx.appendChild(selIdx);
  controls.appendChild(labIdx);

  // 精确值
  const labVal = h('label', {}, ['锁定值（精确有理数：1/2、0.25、-1/4…）']);
  const inVal = h('input', { id: 'lock-value-text', type: 'text', value: state.lock.valueText, autocomplete: 'off', spellcheck: 'false' });
  labVal.appendChild(inVal);
  controls.appendChild(labVal);

  // 滑块
  const labSlider = h('label', {}, ['拖动取百分位（精确化为分母 100 的分数）']);
  const slider = h('input', { id: 'lock-slider', type: 'range', min: '0', max: '1', step: '0.01' });
  let sliderNum = 0.5;
  try {
    sliderNum = Math.max(0, Math.min(1, Rat.parse(state.lock.valueText).toNumber()));
  } catch {
    sliderNum = 0.5;
  }
  slider.value = String(sliderNum);
  labSlider.appendChild(slider);
  controls.appendChild(labSlider);

  panel.appendChild(controls);

  const actions = h('div', { class: 'lock-row-actions' });
  actions.appendChild(h('button', { id: 'lock-record', class: 'btn btn-ne btn-small', type: 'button' }, ['📌 把本次锁定与结论记入课堂日志']));
  actions.appendChild(h('span', { class: 'muted' }, ['修改收益后锁定保持有效并自动重算；恢复收益时可用⑦的“对照当前”查看旧解。']));
  panel.appendChild(actions);

  const result = h('div', { id: 'lock-result', class: 'lock-result' });
  panel.appendChild(result);

  runLock();
}

function lockBanner(kind, html) {
  const b = h('div', { class: `lock-banner ${kind}` });
  b.innerHTML = html;
  return b;
}

function runLock() {
  const game = state.game;
  const box = $('#lock-result');
  if (!game || !box) return;
  clear(box);
  const { candId, side, index } = state.lock;

  let value;
  try {
    value = Rat.parse(state.lock.valueText);
  } catch (e) {
    box.appendChild(lockBanner('bad', `锁定值无法解析：${e.message}。请输入整数、小数或分数，例如 <code>1/2</code>。`));
    state.lastLock = null;
    return;
  }

  const res = analyzeLock(game, candId, side, index, value);
  state.lastLock = res;
  const sideName = side === 'p' ? '行玩家' : '列玩家';
  const coordName = `${side === 'p' ? '行' : '列'}策略 ${index + 1}`;

  if (res.lockInfo.kind === 'outside-support') {
    box.appendChild(
      lockBanner(
        res.lockInfo.conflict ? 'bad' : 'info',
        res.lockInfo.message + (res.lockInfo.conflict ? ' 该坐标在候选中恒为 0，因此剩余可行集合为空，支持集约束失效。' : ''),
      ),
    );
    const plots = h('div', { class: 'lock-plots' });
    const baseFactor = side === 'p' ? res.cand.p : res.cand.q;
    const mount = h('div');
    plots.appendChild(h('div', { class: 'lock-plot-box' }, [h('h5', {}, [`${sideName}在该候选下的可行集合（锁定坐标属于集外）`]), mount]));
    renderFactorPlot(mount, baseFactor, { axisIndex: index, lock: { index, value } });
    box.appendChild(plots);
    box.appendChild(buildChecksList(baseFactor));
    return;
  }

  const lf = res.lockedFactor;
  if (res.lockInfo.mismatch) {
    box.appendChild(
      lockBanner(
        'bad',
        `🔒 锁定冲突（失效约束）：${res.lockInfo.message} 锁定等式与无差异/归一方程矛盾，剩余可行集合为空。<br>` +
          `精确对照：方程组要求 <span class="mono">${res.lockInfo.varLabel} = ${res.lockInfo.expected.toString()}</span>，` +
          `锁定为 <span class="mono">${value.toString()}</span>，差值 <span class="mono">${res.lockInfo.diff.toString()}</span>。` +
          `本页不会把任何概率裁零来迁就锁定值。`,
      ),
    );
  } else if (lf.status === 'ok') {
    const typeTxt = lf.region.type === 'point' ? `一个点：${formatVecLocal(lf.region.verticesLocal[0])}` : lf.region.type === 'segment' ? `一条线段，端点 ${lf.region.verticesLocal.map(formatVecLocal).join(' ↔ ')}` : `一个凸多边形（${lf.region.verticesLocal.length} 个顶点）`;
    box.appendChild(lockBanner('ok', `🔒 锁定成功：${res.lockInfo.message} 重算后${sideName}的剩余可行集合为 <strong>${typeTxt}</strong>；全部约束精确满足。`));
  } else {
    box.appendChild(lockBanner('bad', `🔒 锁定后剩余可行集合为空：锁定值使某些约束失效，详见下方逐项检验（负值不裁零）。`));
  }

  box.appendChild(buildEquationList(lf));
  box.appendChild(buildChecksList(lf));

  const plots = h('div', { class: 'lock-plots two' });
  const mountLocked = h('div');
  const lockedBox = h('div', { class: 'lock-plot-box' }, [
    h('h5', {}, [`锁定方剩余集合（${sideName}，坐标轴为 ${coordName} 概率；可点击/拖动取点）`]),
    mountLocked,
  ]);
  plots.appendChild(lockedBox);
  renderFactorPlot(mountLocked, lf, {
    axisIndex: index,
    lock: { index, value },
    onPick: (r) => {
      state.lock.valueText = r.toString();
      const tv = $('#lock-value-text');
      if (tv) tv.value = r.toString();
      const sl = $('#lock-slider');
      if (sl) sl.value = String(r.toNumber());
      runLock();
    },
  });

  const other = res.otherFactor;
  const mountOther = h('div');
  const otherBox = h('div', { class: 'lock-plot-box' }, [
    h('h5', {}, [`另一方可行集合（候选支持集内，不受该锁定直接改变）`]),
    mountOther,
  ]);
  plots.appendChild(otherBox);
  renderFactorPlot(mountOther, other);
  box.appendChild(plots);
}

function recordLock() {
  const res = state.lastLock;
  if (!res) return;
  const valueText = state.lock.valueText;
  let outcome;
  if (res.lockInfo.kind === 'outside-support') outcome = res.lockInfo.conflict ? '锁定与支持集冲突，剩余集为空' : '锁定集外零坐标（恒成立）';
  else if (res.lockInfo.mismatch) outcome = '锁定与方程冲突，约束失效';
  else if (res.lockedFactor?.status === 'ok') outcome = `剩余集合 ${res.lockedFactor.region.type}`;
  else outcome = '锁定后可行域为空，存在失效约束';
  addLog({
    kind: 'lock',
    title: `锁定 ${state.lock.side === 'p' ? '行' : '列'}策略 ${state.lock.index + 1} 概率 = ${valueText}（候选 ${state.lock.candId}）`,
    detail: `锁定实验结论：${outcome}`,
    A: snapshotA(),
    B: snapshotB(),
    m: state.m,
    n: state.n,
  });
}

/* ---------------- 旧解对照 ---------------- */

function setCompare(title, oldDigest, newDigest) {
  state.compare = { title, old: oldDigest, new: newDigest };
  renderCompare();
  $('#compare-card').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
}

function renderCompare() {
  const card = $('#compare-card');
  if (!state.compare) {
    card.hidden = true;
    card.innerHTML = '';
    return;
  }
  const d = diffDigest(state.compare.old, state.compare.new);
  card.hidden = false;
  card.innerHTML = '';
  const head = h('h3', {}, [
    document.createTextNode('📊 ' + state.compare.title),
    h('button', { class: 'compare-close', type: 'button', 'aria-label': '关闭对照' }, ['×']),
  ]);
  card.appendChild(head);

  const pure = h('div', { class: 'diff-section' });
  pure.appendChild(h('h4', {}, [`纯策略均衡格子变化（旧解 → 新解）`]));
  const chips = h('div', { class: 'diff-chips' });
  if (!d.pureAdded.length && !d.pureRemoved.length) chips.appendChild(h('span', { class: 'muted' }, ['纯均衡格子无变化']));
  d.pureAdded.forEach((x) => chips.appendChild(h('span', { class: 'diff-chip add' }, ['+' + x])));
  d.pureRemoved.forEach((x) => chips.appendChild(h('span', { class: 'diff-chip remove' }, ['−' + x])));
  pure.appendChild(chips);
  card.appendChild(pure);

  const sec = h('div', { class: 'diff-section' });
  sec.appendChild(h('h4', {}, [`支持集候选逐项对照（${d.candidates.length} 个支持集对）`]));
  const changed = d.candidates.filter((c) => c.change !== 'same');
  if (!changed.length) {
    sec.appendChild(h('div', { class: 'muted' }, ['所有支持集对的保留/剔除结论与概率集合完全一致。']));
  }
  for (const c of changed) {
    const item = h('div', { class: 'diff-item' });
    const tagText = { 'verdict-flip': '结论翻转', changed: '概率集合变化', added: '新出现', gone: '已消失', same: '不变' }[c.change] || c.change;
    const diHead = h('div', { class: 'di-head' }, [
      h('span', { class: `diff-tag ${c.change}` }, [tagText]),
      document.createTextNode(c.id),
      h('span', { class: 'muted', style: 'font-weight:400' }, [`旧：${c.old ?? '—'}　新：${c.new ?? '—'}`]),
    ]);
    item.appendChild(diHead);
    const ul = h('ul');
    c.lines.forEach((ln) => ul.appendChild(h('li', {}, [ln])));
    item.appendChild(ul);
    sec.appendChild(item);
  }
  card.appendChild(sec);
}

/* ---------------- 课堂日志 ---------------- */

const KIND_LABEL = {
  example: ['lk-example', '示例'],
  edit: ['lk-edit', '修改'],
  resize: ['lk-resize', '维度'],
  restore: ['lk-restore', '恢复'],
  lock: ['lk-lock', '锁定'],
  export: ['lk-export', '导出'],
  clear: ['lk-clear', '清空'],
};

function renderLog() {
  const box = $('#log-list');
  clear(box);
  $('#log-count').textContent = `共 ${state.log.length} 条过程记录（保存在本浏览器 localStorage）`;
  if (!state.log.length) {
    box.appendChild(h('div', { class: 'log-empty' }, ['还没有课堂修改记录。载入示例、修改收益或锁定概率后会自动记录在这里。']));
    return;
  }
  for (const e of state.log) {
    const [cls, label] = KIND_LABEL[e.kind] || ['lk-edit', e.kind];
    const entry = h('div', { class: 'log-entry' });
    const head = h('div', { class: 'le-head' });
    head.appendChild(h('span', { class: `log-kind ${cls}` }, [label]));
    head.appendChild(h('span', { class: 'log-time' }, [formatDateTime(e.ts)]));
    head.appendChild(h('span', { class: 'log-title' }, [e.title]));
    const btns = h('span', { class: 'log-buttons' });
    const bRestore = h('button', { type: 'button', 'data-restore': e.id }, ['恢复此收益']);
    const bCompare = h('button', { type: 'button', 'data-compare': e.id }, ['对照当前']);
    btns.append(bRestore, bCompare);
    head.appendChild(btns);
    entry.appendChild(head);
    if (e.detail) entry.appendChild(h('div', { class: 'log-detail' }, [e.detail]));
    box.appendChild(entry);
  }
}

function restoreEntry(id) {
  const e = state.log.find((x) => x.id === id);
  if (!e || !e.A || !e.B) return;
  const oldDigest = state.game ? solutionDigest(state.game) : null;
  state.m = e.m ?? e.A.length;
  state.n = e.n ?? e.A[0]?.length ?? 2;
  state.cellsA = e.A.map((r) => r.map(String));
  state.cellsB = e.B.map((r) => r.map(String));
  state.exampleId = state.exampleId; // 保留当前示例高亮；快照可能来自自由编辑
  $('#dim-m').value = String(state.m);
  $('#dim-n').value = String(state.n);
  buildEditor();
  addLog({
    kind: 'restore',
    title: `恢复课堂版本 ${formatDateTime(e.ts)}：${e.title}`,
    detail: '收益矩阵已还原；下方对照卡显示恢复前（旧解）与恢复后解的逐项差异',
    A: snapshotA(),
    B: snapshotB(),
    m: state.m,
    n: state.n,
  });
  refresh();
  if (oldDigest && state.game) {
    setCompare(`恢复收益对照：恢复前的修改解 → 恢复版本（${formatDateTime(e.ts)}）的解`, oldDigest, solutionDigest(state.game));
  }
  persistState();
}

function compareEntry(id) {
  const e = state.log.find((x) => x.id === id);
  if (!e || !e.A || !e.B || !state.game) return;
  const pa = parseMatrix(e.A);
  const pb = parseMatrix(e.B);
  if (pa.errors.length || pb.errors.length) {
    alert('该历史版本包含无法解析的收益，不能对照。');
    return;
  }
  const oldGame = analyzeGame(pa.matrix, pb.matrix);
  setCompare(`旧解对照：课堂记录 ${formatDateTime(e.ts)}（${e.title}）↔ 当前收益解`, solutionDigest(oldGame), solutionDigest(state.game));
}

function exportLog() {
  const payload = {
    app: 'bimatrix-support-lab',
    title: '双矩阵博弈支持集解释台 · 课堂修改过程',
    exportedAt: new Date().toISOString(),
    scope: '仅为给定数学模型的均衡求解教学，非对弈游戏，不构成投资建议',
    current: { m: state.m, n: state.n, exampleId: state.exampleId, rowPayoff: state.cellsA, columnPayoff: state.cellsB },
    log: state.log,
  };
  const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  const d = new Date();
  const p2 = (x) => String(x).padStart(2, '0');
  a.href = url;
  a.download = `双矩阵博弈课堂记录-${d.getFullYear()}${p2(d.getMonth() + 1)}${p2(d.getDate())}-${p2(d.getHours())}${p2(d.getMinutes())}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 3000);
  addLog({ kind: 'export', title: '导出课堂记录 JSON', detail: `包含当前收益与 ${state.log.length} 条过程记录` });
}

/* ---------------- 示例与控件事件 ---------------- */

function loadExample(id, { initial = false } = {}) {
  const ex = EXAMPLES.find((e) => e.id === id) || EXAMPLES[0];
  const oldDigest = state.game ? solutionDigest(state.game) : null;
  state.exampleId = ex.id;
  state.m = ex.m;
  state.n = ex.n;
  state.cellsA = ex.A.map((r) => r.map(String));
  state.cellsB = ex.B.map((r) => r.map(String));
  state.openIds = new Set();
  state.autoOpenAll = true;
  state.lock.candId = null; // 让默认锁定按新示例重选
  $('#dim-m').value = String(ex.m);
  $('#dim-n').value = String(ex.n);
  buildEditor();
  if (!initial) {
    addLog({ kind: 'example', title: `载入示例「${ex.name}」`, detail: `${ex.tag}；${ex.short}`, A: snapshotA(), B: snapshotB(), m: ex.m, n: ex.n });
  }
  refresh();
  if (!initial && oldDigest && state.game) {
    setCompare(`载入「${ex.name}」对照：载入前的旧解 → 示例解`, oldDigest, solutionDigest(state.game));
  }
  persistState();
}

function restoreCurrentExample() {
  const ex = EXAMPLES.find((e) => e.id === state.exampleId) || EXAMPLES[0];
  const oldDigest = state.game ? solutionDigest(state.game) : null;
  state.m = ex.m;
  state.n = ex.n;
  state.cellsA = ex.A.map((r) => r.map(String));
  state.cellsB = ex.B.map((r) => r.map(String));
  state.openIds = new Set();
  state.autoOpenAll = true;
  state.lock.candId = null;
  $('#dim-m').value = String(ex.m);
  $('#dim-n').value = String(ex.n);
  buildEditor();
  addLog({ kind: 'restore', title: `恢复示例「${ex.name}」的初始收益`, detail: '学生修改后的收益已被还原；对照卡显示旧解与示例解', A: snapshotA(), B: snapshotB(), m: ex.m, n: ex.n });
  refresh();
  if (oldDigest && state.game) {
    setCompare(`恢复示例收益对照：修改后的旧解 → 「${ex.name}」初始解`, oldDigest, solutionDigest(state.game));
  }
  persistState();
}

function bindEvents() {
  // 示例按钮
  const exBox = $('#example-buttons');
  EXAMPLES.forEach((ex) => {
    const b = h('button', { class: 'example-btn', type: 'button', 'data-id': ex.id });
    b.appendChild(h('span', { class: 'ex-name' }, [ex.name]));
    b.appendChild(h('span', { class: 'ex-tag' }, [ex.tag]));
    b.appendChild(h('span', { class: 'ex-desc' }, [ex.short]));
    b.addEventListener('click', () => loadExample(ex.id));
    exBox.appendChild(b);
  });

  // 编辑表（事件委托，避免重建丢失监听）
  $('#editor-wrap').addEventListener('input', (e) => {
    const inp = e.target.closest('input[data-side]');
    if (!inp) return;
    const i = Number(inp.dataset.i);
    const j = Number(inp.dataset.j);
    if (inp.dataset.side === 'A') state.cellsA[i][j] = inp.value;
    else state.cellsB[i][j] = inp.value;
    inp.classList.remove('invalid');
    scheduleRefresh();
    scheduleEditLog();
    persistState();
  });

  // 维度
  const onDim = () => {
    const m = Number($('#dim-m').value);
    const n = Number($('#dim-n').value);
    if (m === state.m && n === state.n) return;
    const oldA = state.cellsA;
    const oldB = state.cellsB;
    state.cellsA = Array.from({ length: m }, (_, i) =>
      Array.from({ length: n }, (_, j) => (oldA[i] && oldA[i][j] !== undefined ? oldA[i][j] : '0')),
    );
    state.cellsB = Array.from({ length: m }, (_, i) =>
      Array.from({ length: n }, (_, j) => (oldB[i] && oldB[i][j] !== undefined ? oldB[i][j] : '0')),
    );
    state.m = m;
    state.n = n;
    state.openIds = new Set();
    state.autoOpenAll = true;
    state.lock.candId = null;
    buildEditor();
    addLog({ kind: 'resize', title: `策略数调整为 行 ${m} × 列 ${n}`, detail: '重叠位置保留原收益，新增格子默认为 0', A: snapshotA(), B: snapshotB(), m, n });
    refresh();
    persistState();
  };
  $('#dim-m').addEventListener('change', onDim);
  $('#dim-n').addEventListener('change', onDim);

  $('#btn-restore-example').addEventListener('click', restoreCurrentExample);
  $('#btn-export').addEventListener('click', exportLog);
  $('#btn-log-export').addEventListener('click', exportLog);
  $('#btn-print').addEventListener('click', () => window.print());
  $('#btn-clear-log').addEventListener('click', () => {
    if (!state.log.length || window.confirm('确定清空本浏览器中的课堂修改记录吗？当前收益矩阵不受影响。')) {
      state.log = [];
      persistLog();
      addLog({ kind: 'clear', title: '清空课堂记录', detail: '此后的修改将重新记录' });
    }
  });

  // 候选卡展开 / 锁定按钮
  $('#candidates').addEventListener('click', (e) => {
    const lockBtn = e.target.closest('[data-lock]');
    if (lockBtn) {
      e.stopPropagation();
      const cid = lockBtn.dataset.lock;
      const cand = state.game.candidates.find((c) => c.id === cid);
      state.lock.candId = cid;
      const contSide = cand.kind === 'continuum' ? (cand.q.region.type !== 'point' ? 'q' : cand.p.region.type !== 'point' ? 'p' : 'q') : 'p';
      state.lock.side = contSide;
      const factor = contSide === 'p' ? cand.p : cand.q;
      state.lock.index = factor.spec.ownSupport[0] ?? 0;
      state.lock.valueText = representativeValue(factor, state.lock.index).toString();
      renderLockPanel(state.game);
      $('#lock-card').scrollIntoView({ behavior: 'smooth', block: 'start' });
      addLog({ kind: 'lock', title: `从候选 ${cid} 进入锁定实验`, detail: `默认锁定 ${contSide === 'p' ? '行' : '列'}策略 ${state.lock.index + 1}，值 ${state.lock.valueText}`, A: snapshotA(), B: snapshotB(), m: state.m, n: state.n });
      return;
    }
    const head = e.target.closest('.cand-head');
    if (head) {
      const card = head.closest('.cand');
      const body = card.querySelector('.cand-body');
      const willOpen = card.classList.toggle('open');
      body.hidden = !willOpen;
      head.setAttribute('aria-expanded', String(willOpen));
      syncOpenFromDOM();
    }
  });
  $('#candidates').addEventListener('keydown', (e) => {
    if (e.key === 'Enter' || e.key === ' ') {
      const head = e.target.closest('.cand-head');
      if (head && e.target === head) {
        e.preventDefault();
        head.click();
      }
    }
  });

  // 锁定面板控件（事件委托；面板内部会整体重绘）
  $('#lock-panel').addEventListener('input', (e) => {
    if (e.target.id === 'lock-value-text') {
      state.lock.valueText = e.target.value;
      const sl = $('#lock-slider');
      try {
        if (sl) sl.value = String(Math.max(0, Math.min(1, Rat.parse(e.target.value).toNumber())));
      } catch {
        /* 输入中途允许非法 */
      }
      runLock();
    } else if (e.target.id === 'lock-slider') {
      state.lock.valueText = e.target.value;
      const tv = $('#lock-value-text');
      if (tv) tv.value = e.target.value;
      runLock();
    }
  });
  $('#lock-panel').addEventListener('change', (e) => {
    if (e.target.id === 'lock-cand') state.lock.candId = e.target.value;
    else if (e.target.id === 'lock-side') {
      state.lock.side = e.target.value;
      state.lock.index = 0;
    } else if (e.target.id === 'lock-index') {
      state.lock.index = Number(e.target.value);
    }
    renderLockPanel(state.game);
  });
  $('#lock-panel').addEventListener('click', (e) => {
    if (e.target.closest('#lock-record')) recordLock();
  });

  // 对照卡关闭
  $('#compare-card').addEventListener('click', (e) => {
    if (e.target.closest('.compare-close')) {
      state.compare = null;
      renderCompare();
    }
  });

  // 日志按钮
  $('#log-list').addEventListener('click', (e) => {
    const r = e.target.closest('[data-restore]');
    const c = e.target.closest('[data-compare]');
    if (r) restoreEntry(r.dataset.restore);
    else if (c) compareEntry(c.dataset.compare);
  });
}

/* ---------------- 启动 ---------------- */

function init() {
  loadPersisted();
  $('#dim-m').value = String(state.m);
  $('#dim-n').value = String(state.n);
  buildEditor();
  bindEvents();
  renderLog();
  refresh();
  // 首次打开（没有任何过程记录）时写入基线版本，使后续“修改了几格”有对照。
  if (state.log.length === 0) {
    addLog({
      kind: 'example',
      title: state.exampleId ? `初始课堂矩阵（${EXAMPLES.find((e) => e.id === state.exampleId)?.name ?? '已保存收益'}）` : '初始课堂收益矩阵',
      detail: '页面打开时的基线收益；之后的修改、锁定与恢复都会追加到本过程记录',
      A: snapshotA(),
      B: snapshotB(),
      m: state.m,
      n: state.n,
    });
  }
}

init();
