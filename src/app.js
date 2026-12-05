// app.js —— 晶体学特殊位置实验室界面控制器（原生 JS + 原生 WebGL）。
import * as C from './cryst-core.js';
import { CellView } from './webgl-view.js';
import { History } from './history.js';
import { runCoreSelfTests } from './selftest.js';

const $ = (id) => document.getElementById(id);
const AUTOSAVE_KEY = 'cryst-special-position-lab-autosave-v1';

/* ---------------- DOM 辅助 ---------------- */

function h(tag, props = {}, kids = []) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v == null || v === false) continue;
    if (k === 'class') node.className = v;
    else if (k === 'text') node.textContent = v;
    else if (k === 'html') node.innerHTML = v;
    else if (k === 'dataset') Object.assign(node.dataset, v);
    else if (k.startsWith('on') && typeof v === 'function') node.addEventListener(k.slice(2).toLowerCase(), v);
    else if (k === 'value') node.value = v;
    else if (k === 'checked') node.checked = !!v;
    else if (k === 'disabled') node.disabled = !!v;
    else if (k === 'hidden') node.hidden = !!v;
    else node.setAttribute(k, v);
  }
  const list = Array.isArray(kids) ? kids : [kids];
  for (const kid of list) {
    if (kid == null || kid === false) continue;
    node.append(kid instanceof Node ? kid : document.createTextNode(String(kid)));
  }
  return node;
}

function toast(message, kind = 'info', ms = 3200) {
  const t = $('toast');
  t.textContent = message;
  t.className = `toast ${kind === 'info' ? '' : kind}`;
  t.hidden = false;
  clearTimeout(toast._timer);
  toast._timer = setTimeout(() => { t.hidden = true; }, ms);
}

function showErrorBanner(htmlOrText) {
  const b = $('error-banner');
  b.innerHTML = htmlOrText;
  b.hidden = false;
}
function clearErrorBanner() { $('error-banner').hidden = true; $('error-banner').textContent = ''; }

function openModal(body) {
  const root = $('modal-root');
  root.innerHTML = '';
  const modal = h('div', { class: 'modal', role: 'dialog', 'aria-modal': 'true' }, body);
  const backdrop = h('div', {
    class: 'modal-backdrop',
    onclick: (e) => { if (e.target === backdrop) closeModal(); },
  }, [modal]);
  root.append(backdrop);
}
function closeModal() { $('modal-root').innerHTML = ''; }

/* ---------------- 应用状态 ---------------- */

let history = new History(C.defaultDoc());
let doc = history.current;
let view = null;
let model = null;          // 最近一次成功的 C.computeModel 结果
let selectedOrbitKey = null;
let selectedOrbitIndex = -1;
let activePresetId = C.PRESETS[0].id;
let dragPlaneMode = 'xy';
let builderTokens = [];   // 逐步复合词构造：启用生成元下标序列
let compAKey = null;
let compBKey = null;
let transitionBaseline = null;
let lastTransitionSig = null;
let recomputeTimer = null;
let panelFramePending = false;
const guideCache = { sig: null, geo: null };
const rowRefs = new Map(); // generator id -> { row, errBox, inputs: Set }

function resetTransition() {
  transitionBaseline = null;
  lastTransitionSig = null;
}

const enabledGens = () => doc.generators.filter((g) => g.enabled !== false);

function updateHistoryButtons() {
  const s = history.snapshot();
  $('btn-undo').disabled = !s.canUndo;
  $('btn-redo').disabled = !s.canRedo;
}
history.subscribe(updateHistoryButtons);

/** 离散文档变更：入撤销栈并整体刷新。 */
function mutateDoc(fn, { keepPreset = false } = {}) {
  const next = JSON.parse(JSON.stringify(doc));
  fn(next);
  history.commit(next);
  doc = history.current;
  if (!keepPreset) activePresetId = null;
  builderTokens = [];
  selectedOrbitKey = null;
  selectedOrbitIndex = -1;
  resetTransition();
  fullRefresh();
  scheduleAutosave();
}

/* ---------------- 预设条 ---------------- */

function renderPresetBar() {
  const bar = $('preset-bar');
  bar.innerHTML = '';
  for (const p of C.PRESETS) {
    bar.append(h('button', {
      class: `preset-btn${activePresetId === p.id ? ' active' : ''}`,
      type: 'button',
      title: p.tagline,
      onclick: () => loadPreset(p),
    }, p.short));
  }
}

function loadPreset(p) {
  const next = JSON.parse(JSON.stringify(p.doc));
  history.commit(next);
  doc = history.current;
  activePresetId = p.id;
  builderTokens = [];
  compAKey = null; compBKey = null;
  selectedOrbitKey = null; selectedOrbitIndex = -1;
  resetTransition();
  fullRefresh();
  scheduleAutosave();
  toast(`已载入教学材料：${p.name}`, 'ok');
}

/* ---------------- 生成元操作表 ---------------- */

function genShortKind(g, parsedOp) {
  if (!parsedOp) return '（有错误）';
  const M = parsedOp.M;
  const t = parsedOp.t;
  const isI = M.every((row, i) => row.every((r, j) => C.R.eq(r, i === j ? C.R.one() : C.R.zero())));
  const tZero = t.every((r) => C.R.eq(C.R.mod1(r), C.R.zero()));
  if (isI && !tZero) {
    const tv = t.map((r) => C.R.toString(C.R.mod1(r))).join(',');
    return `纯平移 t=(${tv})`;
  }
  // 识别常见点操作
  const key = M.map((r) => r.map((x) => C.R.toString(x)).join(',')).join(';');
  const known = {
    '1,0,0;0,1,0;0,0,1': '恒等 I',
    '-1,0,0;0,-1,0;0,0,1': 'C2 绕 c 轴',
    '0,-1,0;1,0,0;0,0,1': 'C4 绕 c 轴（+90°）',
    '0,1,0;-1,0,0;0,0,1': 'C4⁻¹ 绕 c 轴',
    '1,0,0;0,-1,0;0,0,1': '镜面 ⊥ b（y→−y）',
    '-1,0,0;0,1,0;0,0,1': '镜面 ⊥ a（x→−x）',
    '-1,0,0;0,-1,0;0,0,-1': '反演 −I',
  };
  const name = known[key] || '线性点操作 M';
  const tv = t.map((r) => C.R.toString(r)).join(',');
  return tZero ? name : `${name} + t=(${tv})`;
}

function renderGenerators() {
  const table = $('generator-table');
  table.innerHTML = '';
  rowRefs.clear();
  doc.generators.forEach((g, i) => {
    const ref = { row: null, errBox: null, inputs: [] };
    const matrixInputs = [];
    const tInputs = [];

    const makeCell = (value, data) => {
      const inp = h('input', {
        class: 'frac-input', type: 'text', inputmode: 'text',
        value: String(value ?? ''), spellcheck: 'false', autocomplete: 'off',
        'aria-label': `第 ${i + 1} 行 ${g.label} ${data.cell}`,
        dataset: { row: String(i), ...data },
      });
      ref.inputs.push(inp);
      const commitEdit = () => {
        history.endEdit(doc);
        doc = history.current;
        updateHistoryButtons();
        recompute();
        scheduleAutosave();
      };
      inp.addEventListener('focus', () => history.beginEdit());
      inp.addEventListener('input', () => {
        doc.generators[i].cells[data.kind][data.r][data.c ?? data.j] = inp.value;
        inp.classList.remove('cell-bad');
        scheduleRecompute();
      });
      inp.addEventListener('change', commitEdit);
      inp.addEventListener('keydown', (e) => {
        if (e.key === 'Enter') inp.blur();
        if (e.key === 'Escape') { history.cancelEdit(); inp.blur(); }
      });
      return inp;
    };

    const matrixGrid = h('div', { class: 'matrix-grid' });
    for (let r = 0; r < 3; r++) {
      for (let c = 0; c < 3; c++) {
        const inp = makeCell(g.cells.M[r][c], { kind: 'M', r: String(r), c: String(c), cell: `M[${r}][${c}]` });
        matrixInputs.push(inp);
        matrixGrid.append(inp);
      }
    }
    const tGrid = h('div', { class: 't-grid' });
    for (let j = 0; j < 3; j++) {
      const inp = makeCell(g.cells.t[j], { kind: 't', r: '0', j: String(j), cell: `t[${j}]` });
      tInputs.push(inp);
      tGrid.append(inp);
    }

    const errBox = h('div', { class: 'gen-errors' });
    ref.errBox = errBox;

    const toggle = h('label', { class: 'gen-toggle', title: '启用/停用该生成元（停用不参与闭包，但仍校验）' }, [
      h('input', {
        type: 'checkbox', checked: g.enabled !== false,
        onchange: (e) => mutateDoc((next) => { next.generators[i].enabled = e.target.checked; }, { keepPreset: true }),
      }),
      '启用',
    ]);
    const delBtn = h('button', {
      class: 'gen-del', type: 'button', title: `删除第 ${i + 1} 个生成元`,
      onclick: () => {
        if (doc.generators.length <= 1) { toast('至少保留一个生成元', 'error'); return; }
        mutateDoc((next) => { next.generators.filter((_, idx) => idx !== i); });
      },
    }, '✕');

    const row = h('div', { class: 'gen-row', dataset: { id: g.id } }, [
      h('div', { class: 'gen-row-head' }, [
        h('span', { class: 'gen-label' }, g.label || `g${i + 1}`),
        h('span', { class: 'gen-kind', dataset: { kind: 'text' } }, '…'),
        toggle, delBtn,
      ]),
      h('div', { class: 'gen-grid' }, [
        h('span', { class: 'grid-caption' }, 'M'),
        matrixGrid,
        h('span', { class: 'grid-caption' }, 't'),
        tGrid,
      ]),
      errBox,
    ]);
    ref.row = row;
    rowRefs.set(g.id, ref);
    table.append(row);
  });
  $('btn-add-gen').disabled = doc.generators.length >= C.MAX_GENERATORS;
  updateGenStatus();
}

/** 不重建表格，仅更新每行校验红框/错误与类型描述。 */
function updateGenStatus() {
  const parsed = C.parseGenerators(doc.generators);
  const errorsByRow = new Map();
  for (const e of parsed.errors || []) {
    const key = e.row - 1;
    if (!errorsByRow.has(key)) errorsByRow.set(key, []);
    errorsByRow.get(key).push(e);
  }
  doc.generators.forEach((g, i) => {
    const ref = rowRefs.get(g.id);
    if (!ref) return;
    const errs = errorsByRow.get(i) || [];
    ref.row.classList.toggle('invalid', errs.length > 0);
    ref.errBox.innerHTML = '';
    for (const e of errs) {
      const cellSel = e.cell || '';
      for (const inp of ref.inputs) {
        const d = inp.dataset;
        let match = false;
        if (/^M\[\d\]\[\d\]$/.test(cellSel)) match = `M[${d.r}][${d.c}]` === cellSel;
        else if (/^t\[\d\]$/.test(cellSel)) match = `t[${d.j}]` === cellSel;
        inp.classList.toggle('cell-bad', match || cellSel === 'det(M)');
      }
      ref.errBox.append(h('div', { class: 'gen-err' }, [
        h('code', {}, cellSel || '—'),
        document.createTextNode(e.message),
      ]));
    }
    const kindEl = ref.row.querySelector('.gen-kind');
    if (kindEl) {
      const pg = parsed.generators?.find((x) => x.index === i);
      kindEl.textContent = errs.length ? '无效操作' : genShortKind(g, pg?.op);
    }
  });
  const warnBox = $('gen-warnings');
  warnBox.innerHTML = '';
  for (const w of parsed.warnings || []) {
    warnBox.append(h('div', { class: 'gen-warn' }, `⚠ ${w.message}`));
  }
}

/* ---------------- 闭包列表 ---------------- */

function compactOp(op) {
  const M = op.M.map((r) => `[${r.map((x) => C.R.toString(x)).join(' ')}]`).join('');
  const t = `(${op.t.map((x) => C.R.toString(C.R.mod1(x))).join(' ')})`;
  return `${M} ${t}`;
}

function renderClosure() {
  const stats = $('closure-stats');
  const list = $('closure-list');
  stats.innerHTML = '';
  list.innerHTML = '';
  if (!model || !model.ok) {
    list.append(h('div', { class: 'closure-empty' }, '生成元有误或闭包超限，请先按红色提示修正操作。'));
    stats.append(h('span', { class: 'stat-chip' }, '闭包：—'));
    return;
  }
  const g = model.group;
  const pointKeys = new Set(g.map((e) => e.op.M.map((r) => r.map((x) => `${x.n}/${x.d}`).join(',')).join(';')));
  stats.append(h('span', { class: 'stat-chip', html: `生成元 <b>${model.generators.length}</b>` }));
  stats.append(h('span', { class: 'stat-chip', html: `闭包 |G| = <b>${g.length}</b>` }));
  stats.append(h('span', { class: 'stat-chip', html: `线性部分 <b>${pointKeys.size}</b>` }));
  stats.append(h('span', { class: 'stat-chip' }, `上限 ${C.CLOSURE_LIMIT}`));

  const frag = document.createDocumentFragment();
  g.forEach((el, i) => {
    const wordNode = h('span', { class: 'closure-word' });
    wordNode.textContent = el.word;
    const row = h('div', {
      class: `closure-row${compAKey === el.key ? ' picked' : ''}`,
      title: `复合路径：${el.word}\n操作：${compactOp(el.op)}`,
      onclick: () => {
        compAKey = el.key;
        renderClosure();
        renderCompose();
        $('compose-lab').scrollIntoView?.({ behavior: 'smooth', block: 'nearest' });
      },
    }, [
      h('span', { class: 'closure-idx' }, String(i)),
      wordNode,
      h('span', { class: 'closure-op' }, compactOp(el.op)),
    ]);
    frag.append(row);
  });
  list.append(frag);
}

/* ---------------- 逐步复合实验室 ---------------- */

function parsedEnabledOps() {
  if (model?.ok) return model.generators.map((x) => x.op);
  const r = C.parseGenerators(enabledGens());
  return r.ok ? r.generators.map((x) => x.op) : [];
}

function deriveText(a, b) {
  const c = C.composeOps(a, b);
  const lines = ['复合 C = A ∘ B（先施加 B，再施加 A）'];
  lines.push('');
  lines.push('线性部分 C.M = A.M · B.M：');
  for (let i = 0; i < 3; i++) {
    for (let j = 0; j < 3; j++) {
      const terms = [];
      for (let k = 0; k < 3; k++) {
        const prod = C.R.mul(a.M[i][k], b.M[k][j]);
        if (!C.R.eq(prod, C.R.zero())) terms.push(`${C.R.toString(a.M[i][k])}×${C.R.toString(b.M[k][j])}=${C.R.toString(prod)}`);
      }
      lines.push(`  C.M[${i}][${j}] = ${terms.length ? terms.join(' + ') : '0'} = ${C.R.toString(c.M[i][j])}`);
    }
  }
  lines.push('');
  lines.push('平移 C.t = A.M·B.t + A.t：');
  for (let i = 0; i < 3; i++) {
    const terms = [];
    for (let k = 0; k < 3; k++) {
      const prod = C.R.mul(a.M[i][k], b.t[k]);
      if (!C.R.eq(prod, C.R.zero())) terms.push(`${C.R.toString(a.M[i][k])}·${C.R.toString(b.t[k])}=${C.R.toString(prod)}`);
    }
    terms.push(`A.t[${i}]=${C.R.toString(a.t[i])}`);
    lines.push(`  C.t[${i}] = ${terms.join(' + ')} = ${C.R.toString(c.t[i])} → 模晶格 ${C.R.toString(C.R.mod1(c.t[i]))}`);
  }
  return lines.join('\n');
}

function renderCompose() {
  const lab = $('compose-lab');
  lab.innerHTML = '';
  const ops = parsedEnabledOps();
  const gens = enabledGens();

  // —— 词构造器 ——
  const builder = h('div', { class: 'comp-block' }, [
    h('h3', {}, '① 逐次左乘生成元（点击追加，观察每一步复合）'),
  ]);
  const chipRow = h('div', { class: 'word-builder' });
  if (builderTokens.length === 0) {
    chipRow.append(h('span', { class: 'word-chip ident' }, 'W = I（单位操作）'));
  } else {
    builderTokens.forEach((gi, k) => {
      if (k > 0) chipRow.append(h('span', { class: 'word-arrow' }, '∘'));
      chipRow.append(h('span', { class: 'word-chip' }, gens[gi]?.label || `g${gi + 1}`));
    });
    chipRow.append(h('span', { class: 'word-arrow' }, '＝'));
    chipRow.append(h('span', { class: 'word-chip ident' },
      builderTokens.map((gi) => gens[gi]?.label || `g${gi + 1}`).reverse().join(' ∘ ') || 'I'));
  }
  builder.append(chipRow);

  const tokenBtns = h('div', { class: 'word-builder' });
  gens.forEach((g, gi) => {
    tokenBtns.append(h('button', {
      class: 'btn btn-sm token-btn', type: 'button',
      title: `左乘 ${g.label || `g${gi + 1}`}`,
      onclick: () => {
        if (!ops[gi]) { toast('生成元尚未通过校验', 'error'); return; }
        builderTokens.push(gi);
        renderCompose();
      },
    }, `＋ ${g.label || `g${gi + 1}`}`));
  });
  tokenBtns.append(h('button', {
    class: 'btn btn-sm', type: 'button', onclick: () => { builderTokens.pop(); renderCompose(); },
  }, '退一步'));
  tokenBtns.append(h('button', {
    class: 'btn btn-sm btn-danger', type: 'button', onclick: () => { builderTokens = []; renderCompose(); },
  }, '清空'));
  builder.append(tokenBtns);

  // 当前构造结果
  let acc = C.opIdentity();
  let lastDerive = '';
  for (let k = 0; k < builderTokens.length; k++) {
    const gi = builderTokens[k];
    const before = acc;
    acc = C.composeOps(ops[gi], before);
    if (k === builderTokens.length - 1) lastDerive = deriveText(ops[gi], before);
  }
  const accCanon = { M: acc.M, t: acc.t.map((r) => C.R.mod1(r)) };
  builder.append(h('div', { class: 'comp-result' },
    `当前 W = ${builderTokens.length ? builderTokens.map((gi) => gens[gi]?.label).reverse().join(' ∘ ') : 'I'}\n` +
    `W.M = ${accCanon.M.map((r) => '[' + r.map((x) => C.R.toString(x)).join(' , ') + ']').join('\n      ')}\n` +
    `W.t(模 Z³) = (${accCanon.t.map((x) => C.R.toString(x)).join(' , ')})`));
  if (lastDerive) {
    builder.append(h('details', { class: 'steps' }, [
      h('summary', {}, '查看最后一步的逐项复合计算'),
      h('div', { class: 'step-derive' }, lastDerive),
    ]));
  }
  lab.append(builder);

  // —— 任意 A∘B ——
  const block = h('div', { class: 'comp-block' }, [h('h3', {}, '② 任意两个闭包操作复合 A ∘ B')]);
  const group = model?.ok ? model.group : [];
  const keyById = new Map(group.map((el) => [el.key, el]));
  if (group.length) {
    if (!compAKey || !keyById.has(compAKey)) compAKey = group.find((e) => e.word === 'g1')?.key || group[1]?.key || group[0].key;
    if (!compBKey || !keyById.has(compBKey)) compBKey = group[0].key;
  }
  const selA = h('select', { 'aria-label': '左操作 A' });
  const selB = h('select', { 'aria-label': '右操作 B' });
  for (const el of group) {
    selA.append(h('option', { value: el.key, selected: el.key === compAKey }, `${el.word}　${compactOp(el.op)}`));
    selB.append(h('option', { value: el.key, selected: el.key === compBKey }, `${el.word}　${compactOp(el.op)}`));
  }
  selA.addEventListener('change', () => { compAKey = selA.value; renderComposeResult(); renderClosure(); });
  selB.addEventListener('change', () => { compBKey = selB.value; renderComposeResult(); });
  block.append(h('div', { class: 'comp-selects' }, [
    selA, h('span', { class: 'comp-op-symbol' }, '∘'),
    selB,
    h('button', { class: 'btn btn-primary btn-sm', type: 'button', onclick: () => renderComposeResult(true) }, '复合'),
  ]));
  const resultBox = h('div', { id: 'comp-result-box' });
  block.append(resultBox);
  lab.append(block);

  renderComposeResult();
}

function renderComposeResult(scrollToDetail = false) {
  const box = $('comp-result-box');
  if (!box) return;
  const group = model?.ok ? model.group : [];
  const a = group.find((e) => e.key === compAKey);
  const b = group.find((e) => e.key === compBKey);
  if (!a || !b) { box.innerHTML = ''; return; }
  const text = deriveText(a.op, b.op);
  box.innerHTML = '';
  box.append(h('details', { class: 'steps', open: scrollToDetail }, [
    h('summary', {}, `结果：${a.word} ∘ ${b.word} 的逐项推导`),
    h('div', { class: 'step-derive' }, text),
  ]));
  if (scrollToDetail) box.querySelector('details')?.scrollIntoView?.({ behavior: 'smooth', block: 'nearest' });
}

/* ---------------- 原子编辑 + 轨道表 + 过渡 ---------------- */

function parseAtomPosition() {
  const r = C.parsePoint(doc.atom.position);
  return r.ok ? r.value : null;
}

function renderAtomEditor() {
  const root = $('atom-editor');
  root.innerHTML = '';
  const fields = h('div', { class: 'atom-fields' });
  const axes = [['x', 'a'], ['y', 'b'], ['z', 'c']];
  const posInputs = [];
  axes.forEach(([name, axisName], i) => {
    const inp = h('input', {
      class: 'frac-input', type: 'text', value: doc.atom.position[i],
      'aria-label': `源原子 ${name} 分数坐标`, spellcheck: 'false',
    });
    posInputs.push(inp);
    inp.addEventListener('focus', () => history.beginEdit());
    inp.addEventListener('input', () => {
      doc.atom.position[i] = inp.value;
      scheduleRecompute();
    });
    inp.addEventListener('change', () => {
      history.endEdit(doc);
      doc = history.current;
      updateHistoryButtons();
      recompute();
      scheduleAutosave();
    });
    inp.addEventListener('keydown', (e) => { if (e.key === 'Enter') inp.blur(); if (e.key === 'Escape') { history.cancelEdit(); inp.blur(); } });
    fields.append(h('div', { class: 'atom-field' }, [h('label', {}, `${name}（沿 ${axisName}）`), inp]));
  });
  root.append(fields);

  const occInput = h('input', { class: 'frac-input', type: 'text', value: doc.atom.occupancy, 'aria-label': '源原子占位率' });
  const massInput = h('input', { class: 'frac-input', type: 'text', inputmode: 'decimal', value: String(doc.atom.mass ?? '1'), 'aria-label': '相对原子质量' });
  occInput.addEventListener('focus', () => history.beginEdit());
  occInput.addEventListener('input', () => { doc.atom.occupancy = occInput.value; renderAccounting(); });
  occInput.addEventListener('change', () => { history.endEdit(doc); doc = history.current; updateHistoryButtons(); recompute(); scheduleAutosave(); });
  massInput.addEventListener('focus', () => history.beginEdit());
  massInput.addEventListener('input', () => { doc.atom.mass = massInput.value; renderAccounting(); });
  massInput.addEventListener('change', () => {
    history.endEdit(doc); doc = history.current; updateHistoryButtons();
    doc.atom.mass = Number.isFinite(Number(doc.atom.mass)) ? Number(doc.atom.mass) : 1;
    recompute(); scheduleAutosave();
  });

  root.append(h('div', { class: 'atom-meta' }, [
    h('div', { class: 'meta-item' }, [h('label', {}, '占位率 occ（0–1 分数）'), occInput]),
    h('div', { class: 'meta-item' }, [h('label', {}, '相对原子质量 M'), massInput]),
  ]));

  const nudge = h('div', { class: 'nudge-row' });
  axes.forEach(([name], i) => {
    nudge.append(h('button', {
      class: 'btn btn-sm nudge-btn', type: 'button',
      onclick: () => nudgeAtom(i, -1),
    }, `${name} −1/12`));
    nudge.append(h('button', {
      class: 'btn btn-sm nudge-btn', type: 'button',
      onclick: () => nudgeAtom(i, 1),
    }, `${name} +1/12`));
  });
  root.append(nudge);
  root.append(h('div', { class: 'snap-note' }, '画布拖动按 1/12 网格精确吸附；也可直接输入分数（分母 ≤ 12）后回车。'));
}

function nudgeAtom(axis, dir) {
  const p = parseAtomPosition();
  if (!p) { toast('当前坐标不是合法分数，无法微调', 'error'); return; }
  mutateDoc((next) => {
    const np = p.map((r, i) => (i === axis ? C.R.add(r, C.rat(BigInt(dir), 12n)) : r));
    // 夹在 [0,1]
    next.atom.position = np.map((r) => {
      if (C.R.cmp(r, C.R.zero()) < 0) r = C.R.zero();
      if (C.R.cmp(r, C.R.one()) > 0) r = C.R.one();
      return C.R.toString(r);
    });
  });
}

function renderTransition(orbit) {
  const box = $('transition-banner');
  if (!orbit || !orbit.ok) {
    lastTransitionSig = null;
    box.className = 'transition-banner same';
    box.innerHTML = '';
    box.append(h('span', { class: 'tb-icon' }, 'ℹ'), h('span', {}, '生成元或坐标有误，轨道过渡暂不可用。'));
    return;
  }
  const summary = C.orbitSummary(orbit);
  const sig = `${summary.multiplicity}:${summary.stabilizerSize}`;
  // 同一轨道状态的重复重算（如输入防抖与 change 提交各触发一次）不覆盖已显示的分合结论
  if (sig === lastTransitionSig) return;
  const text = C.describeTransition(transitionBaseline, summary);
  transitionBaseline = summary;
  lastTransitionSig = sig;
  box.className = `transition-banner ${text.kind === 'merge' ? 'merge' : text.kind === 'split' ? 'split' : 'same'}`;
  const icon = text.kind === 'merge' ? '🌀' : text.kind === 'split' ? '✦' : 'ℹ';
  box.innerHTML = '';
  box.append(h('span', { class: 'tb-icon' }, icon), h('span', {}, text.text));
}

function renderOrbitTable(orbit) {
  const root = $('orbit-table');
  root.innerHTML = '';
  if (!orbit || !orbit.ok) {
    root.append(h('div', { class: 'closure-empty' }, orbit ? orbit.error : '轨道不可用'));
    return;
  }
  const summary = C.orbitSummary(orbit);
  const head = h('div', { class: 'orbit-summary' }, [
    chip(`重数 m = ${summary.multiplicity}`, 'primary'),
    chip(`稳定子 |S| = ${summary.stabilizerSize}`, 'violet'),
    chip(`群阶 |G| = ${summary.groupOrder}`, 'gray'),
    chip(summary.theoremOk ? 'm×|S|=|G| ✓ 精确成立' : '计数异常', summary.theoremOk ? 'green' : 'red'),
  ]);
  root.append(head);

  orbit.points.forEach((site, i) => {
    const isSource = site.key === orbit.homeKey;
    const isSelected = site.key === selectedOrbitKey;
    const coord = `(${site.p.map((r) => C.R.toString(r)).join(', ')})`;
    const dec = `≈ (${site.p.map((r) => C.R.toNumber(r).toFixed(3)).join(', ')})`;
    const card = h('div', {
      class: `orbit-site${isSource ? ' is-source' : ''}${isSelected ? ' selected' : ''}`,
      onclick: () => selectOrbit(i, site.key),
    }, [
      h('div', { class: 'os-head' }, [
        h('span', { class: `os-dot ${isSource ? 'source' : 'orbit'}` }),
        h('span', { class: 'os-coord' }, coord),
        h('span', { class: 'os-dec' }, dec),
        isSource
          ? h('span', { class: 'os-badge source' }, '源原子')
          : (site.producers.length > 1 ? h('span', { class: 'os-badge special' }, `特殊 · ${site.producers.length} 操作`) : null),
      ]),
      h('div', { class: 'os-producers' },
        site.producers.map((pr) => h('span', {
          class: `producer-chip${isSource ? ' stab' : ''}`,
          title: `由操作 ${pr.word} 产生`,
        }, pr.word))),
      h('div', { class: 'os-count' },
        `该位置由 ${site.producers.length} 个闭包操作映出${isSource && summary.stabilizerSize > 1 ? '（这些操作构成源点稳定子）' : ''}`),
    ]);
    root.append(card);
  });
}

function chip(text, tone) {
  const colors = {
    primary: 'background:#e8edff;color:#1e36a0;border-color:#c9d4f7',
    violet: 'background:#efe9ff;color:#4b2aa8;border-color:#d3c4f7',
    green: 'background:#ebfbee;color:#1c6b32;border-color:#b2e6c0',
    red: 'background:#fff0f0;color:#a02020;border-color:#f3b4b4',
    gray: 'background:#f1f4fa;color:#4b5563;border-color:#d8deea',
  };
  return h('span', { class: 'stat-chip', style: colors[tone] || colors.gray }, text);
}

function selectOrbit(index, key) {
  selectedOrbitIndex = index;
  selectedOrbitKey = key;
  if (view && model?.ok) syncView(/** keep orbit recompute */ currentOrbit());
  renderOrbitTable(currentOrbit());
}

let liveOrbit = null;
function currentOrbit() {
  if (liveOrbit && liveOrbit.ok) return liveOrbit;
  if (model?.ok) return C.computeOrbit(model.group, doc.atom.position);
  return null;
}

/* ---------------- 占位核算面板 + 确认模态 ---------------- */

function renderAccounting() {
  const root = $('accounting-panel');
  root.innerHTML = '';
  const orbit = currentOrbit();
  const acc = C.computeAccounting(doc, orbit);
  if (!acc.ok) {
    root.append(h('div', { class: 'acc-status wait' }, `占位输入有误：${acc.error}`));
    return;
  }
  const g = acc.groupOrder, m = acc.multiplicity, s = acc.stabilizerSize;
  root.append(h('div', { class: 'acc-formula' },
    `计数恒等式：|G| = m × |S|  →  ${g} = ${m} × ${s}\n` +
    `源占位 occ = ${acc.occupancyText}　相对质量 M = ${acc.mass}\n` +
    `轨道等价位置数 m = ${m}`));

  const confirmed = acc.confirmationCurrent;
  const modeText = acc.confirmed?.mode === 'images' ? '对称映像口径（质量只计源原子一次）' : '独立位点口径（每位点占位 occ）';
  root.append(h('div', { class: `acc-status ${confirmed ? 'ok' : 'wait'}` },
    confirmed
      ? `✓ 占位解释已由你确认：${modeText}${acc.confirmed?.confirmedAt ? `（${new Date(acc.confirmed.confirmedAt).toLocaleString('zh-CN')}）` : ''}`
      : '⚠ 占位解释尚未确认：以下总占位/总质量只是按公式推算，应用不会自动把质量复制到等价位置。'));

  const line1 = h('div', { class: `acc-line ${confirmed && acc.confirmed?.mode === 'sites' ? 'confirmed' : 'pending'}` }, [
    h('span', {}, '独立位点口径：总占位 = m × occ'),
    h('b', {}, acc.totalOccupancyText),
  ]);
  const line2 = h('div', { class: `acc-line ${confirmed && acc.confirmed?.mode === 'sites' ? 'confirmed' : ''}` }, [
    h('span', {}, '　对应总相对质量（m × occ × M）'),
    h('b', {}, formatNum(acc.sitesModeTotalMass)),
  ]);
  const line3 = h('div', { class: `acc-line ${confirmed && acc.confirmed?.mode === 'images' ? 'confirmed' : ''}` }, [
    h('span', {}, '映像口径：总占位 = occ（不复制）'),
    h('b', {}, acc.occupancyText),
  ]);
  const line4 = h('div', { class: `acc-line ${confirmed && acc.confirmed?.mode === 'images' ? 'confirmed' : ''}` }, [
    h('span', {}, '　对应总相对质量（occ × M）'),
    h('b', {}, formatNum(acc.imagesModeTotalMass)),
  ]);
  root.append(h('div', { class: 'acc-lines' }, [line1, line2, line3, line4]));

  const actions = h('div', { class: 'acc-actions' });
  actions.append(h('button', { class: 'btn btn-primary btn-sm', type: 'button', onclick: openConfirmModal },
    acc.confirmed ? '重新确认占位解释' : '确认占位解释…'));
  if (acc.confirmed) {
    actions.append(h('button', {
      class: 'btn btn-sm btn-danger', type: 'button',
      onclick: () => mutateDoc((next) => { next.occupancyConfirm = null; }),
    }, '清除确认'));
  }
  root.append(actions);
}

function formatNum(x) {
  if (!Number.isFinite(x)) return '—';
  return Number.isInteger(x) ? String(x) : x.toFixed(4).replace(/\.?0+$/, '');
}

function openConfirmModal() {
  const orbit = currentOrbit();
  if (!orbit?.ok) { toast('轨道尚未计算，无法确认', 'error'); return; }
  const acc = C.computeAccounting(doc, orbit);
  let choice = doc.occupancyConfirm?.mode || 'sites';
  let acknowledged = false;

  const choiceCard = (mode, title, desc, formula) => {
    const radio = h('input', { type: 'radio', name: 'occ-mode', value: mode, checked: choice === mode });
    const card = h('label', { class: `choice-card${choice === mode ? ' chosen' : ''}` }, [
      radio,
      h('div', {}, [h('h4', {}, title), h('p', {}, desc), h('div', { class: 'choice-formula' }, formula)]),
    ]);
    radio.addEventListener('change', () => {
      choice = mode;
      document.querySelectorAll('.choice-card').forEach((c) => c.classList.remove('chosen'));
      card.classList.add('chosen');
      confirmBtn.disabled = !(acknowledged);
    });
    return card;
  };

  const check = h('input', { type: 'checkbox' });
  const checkLabel = h('label', { class: 'modal-check' }, [
    check,
    h('span', {}, '我已核对计数恒等式 |G| = m × |S|：稳定子中的操作把原子映到同一个位置，不产生新位点，因此不会把质量按群阶或稳定子阶重复复制。'),
  ]);
  check.addEventListener('change', () => { acknowledged = check.checked; confirmBtn.disabled = !(acknowledged && choice); });

  const confirmBtn = h('button', { class: 'btn btn-primary', type: 'button', disabled: true }, '确认此解释');
  confirmBtn.addEventListener('click', () => {
    const r = C.buildConfirmation(doc, choice, orbit, acknowledged);
    if (!r.ok) { toast(r.error, 'error'); return; }
    mutateDoc((next) => { next.occupancyConfirm = r.confirmation; }, { keepPreset: true });
    closeModal();
    toast('占位解释已确认并记入工程', 'ok');
  });
  const cancelBtn = h('button', { class: 'btn', type: 'button', onclick: closeModal }, '取消');

  const body = [
    h('h2', {}, '确认原子总占位的解释'),
    h('p', { class: 'modal-sub' },
      `当前轨道重数 m = ${orbit.multiplicity}，稳定子 |S| = ${orbit.stabilizerSize}，群阶 |G| = ${orbit.groupOrder}（${orbit.multiplicity}×${orbit.stabilizerSize}=${orbit.groupOrder}）。请选择本课程采用的占位口径：`),
    choiceCard('sites', '口径 A：每个等价位置是独立位点（晶体学惯例）',
      '轨道中的每个分数位置对应晶胞内一个原子位点，每位点占位等于源原子 occ；特殊位置上稳定子的多个操作只描述同一位点的对称性，不重复计数。',
      `总占位 = m × occ = ${orbit.multiplicity} × ${acc.occupancyText} = ${acc.totalOccupancyText}；总相对质量 ≈ ${formatNum(acc.sitesModeTotalMass)}`),
    choiceCard('images', '口径 B：等价位置仅为对称映像（可视化/教学）',
      '轨道位置只是源原子在群作用下的映像，不代表额外原子；质量与占位始终只计源原子一次。',
      `总占位 = occ = ${acc.occupancyText}；总相对质量 ≈ ${formatNum(acc.imagesModeTotalMass)}`),
    checkLabel,
    h('div', { class: 'modal-actions' }, [cancelBtn, confirmBtn]),
  ];
  openModal(body);
}

/* ---------------- 核心自测模态 ---------------- */

async function openSelfTestModal() {
  const body = [
    h('h2', {}, '领域核心自测（与 npm test 同一批断言）'),
    h('p', { class: 'modal-sub' }, '覆盖精确有理数、闭包、模晶格相等、轨道分合、固定集、占位确认与工程往返。'),
    h('div', { class: 'st-summary' }, '运行中…'),
    h('div', { class: 'self-test-report', id: 'st-report' }),
    h('div', { class: 'modal-actions', style: 'margin-top:14px' }, [
      h('button', { class: 'btn btn-primary', type: 'button', onclick: closeModal }, '关闭'),
    ]),
  ];
  openModal(body);
  const report = await runCoreSelfTests();
  const summary = document.querySelector('.st-summary');
  const reportBox = $('st-report');
  if (summary) {
    summary.textContent = `结果：${report.passed}/${report.total} 通过`;
    summary.className = `st-summary ${report.failed ? 'hasfail' : 'allpass'}`;
  }
  if (reportBox) {
    for (const r of report.results) {
      reportBox.append(r.ok
        ? h('div', { class: 'st-row pass' }, [h('span', { class: 'st-mark' }, '✓'), h('span', {}, r.name)])
        : h('div', { class: 'st-row fail' }, [
            h('span', { class: 'st-mark' }, '✗ ' + r.name),
            h('span', { class: 'st-err' }, r.error),
          ]));
    }
  }
}

/* ---------------- WebGL 视图同步与拖动 ---------------- */

function sourceRats() {
  const r = C.parsePoint(doc.atom.position);
  return r.ok ? r.value : [C.R.zero(), C.R.zero(), C.R.zero()];
}

function syncView(orbit) {
  updateHud(orbit); // HUD 是 DOM，即使 WebGL 不可用也要更新
  if (!view || view.unavailable || !model?.ok || !orbit?.ok) return;
  const group = model.group;
  const sig = group.map((e) => e.key).join('|');
  if (guideCache.sig !== sig) {
    guideCache.geo = C.buildGuideGeometry(group);
    guideCache.sig = sig;
  }
  const active = C.buildActiveGeometry(group, orbit);
  const geom = { ...guideCache.geo, ...active };
  const src = sourceRats();
  const idx = orbit.points.findIndex((p) => p.key === selectedOrbitKey);
  selectedOrbitIndex = idx;
  const viewModel = {
    source: { p: src.map(C.R.toNumber) },
    orbit: orbit.points.map((p, i) => ({ p: p.p.map(C.R.toNumber), key: p.key, index: i })),
    selectedKey: selectedOrbitKey,
    selectedIndex: idx,
    geometry: geom,
  };
  view.setModel(viewModel);
  updateHud(orbit);
}

function updateHud(orbit) {
  const hud = $('canvas-hud');
  const pos = doc.atom.position.map((s, i) => {
    const r = C.parseRat(s);
    return r.ok ? C.R.toString(r.value) : s;
  });
  const dec = sourceRats().map((r) => C.R.toNumber(r).toFixed(3));
  hud.innerHTML = '';
  hud.append(
    h('div', { class: 'hud-title' }, '● 源原子（可拖动）'),
    document.createTextNode(`分数坐标 (${pos.join(', ')})`),
    h('br'),
    document.createTextNode(`十进制 (${dec.join(', ')})`),
    h('br'),
    document.createTextNode(orbit?.ok
      ? `轨道重数 ${orbit.multiplicity} ｜ 稳定子 ${orbit.stabilizerSize} ｜ 群阶 ${orbit.groupOrder}`
      : '计算中…'),
  );
}

function handleSourceDrag(info) {
  if (info.phase === 'start') {
    history.beginEdit();
    const mode = dragPlaneMode;
    if (mode === 'camera') view.dragPlane = { type: 'camera' };
    else {
      const axis = mode === 'xy' ? 2 : mode === 'xz' ? 1 : 0;
      const cur = sourceRats()[axis];
      view.dragPlane = { type: 'axis', axis, fixed: C.R.toNumber(cur) };
    }
    return;
  }
  if (info.phase === 'move' && info.frac) {
    if (!model?.ok) return;
    const f = info.frac;
    const next = doc.atom.position.slice();
    if (dragPlaneMode === 'camera') {
      next[0] = C.R.toString(C.snapToGrid(clamp01(f[0])));
      next[1] = C.R.toString(C.snapToGrid(clamp01(f[1])));
      next[2] = C.R.toString(C.snapToGrid(clamp01(f[2])));
    } else {
      const axis = dragPlaneMode === 'xy' ? 2 : dragPlaneMode === 'xz' ? 1 : 0;
      for (let a = 0; a < 3; a++) {
        if (a === axis) continue; // 固定轴保持当前精确分数
        next[a] = C.R.toString(C.snapToGrid(clamp01(f[a])));
      }
    }
    doc.atom.position = next;
    liveOrbit = C.computeOrbit(model.group, next);
    syncView(liveOrbit);
    if (!panelFramePending) {
      panelFramePending = true;
      requestAnimationFrame(() => {
        panelFramePending = false;
        renderOrbitTable(liveOrbit);
        renderTransition(liveOrbit);
        renderAccounting();
      });
    }
    return;
  }
  if (info.phase === 'end') {
    history.endEdit(doc);
    doc = history.current;
    updateHistoryButtons();
    liveOrbit = null;
    fullRefresh();
    scheduleAutosave();
  }
}

function clamp01(x) { return Math.max(0, Math.min(1, x)); }

function setupView() {
  const canvas = $('gl-canvas');
  const overlay = $('view-overlay');
  view = new CellView(canvas, overlay);
  if (view.unavailable) {
    $('webgl-fallback').hidden = false;
  }
  view.handlers = {
    onSourceDrag: handleSourceDrag,
    onSelectOrbit: (i) => {
      const orbit = currentOrbit();
      if (orbit?.ok && orbit.points[i]) selectOrbit(i, orbit.points[i].key);
    },
    onCameraChange: () => { /* 相机状态随工程保存 */ },
  };
  if (doc.camera) view.setCamera(doc.camera);

  document.querySelectorAll('#drag-plane-seg .seg-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      dragPlaneMode = btn.dataset.plane;
      document.querySelectorAll('#drag-plane-seg .seg-btn').forEach((b) => b.classList.toggle('active', b === btn));
    });
  });
  $('chk-grid').addEventListener('change', (e) => view.setShowGrid(e.target.checked));
  $('btn-view-persp').addEventListener('click', () => view.setCamera({ yaw: -0.72, pitch: 0.38, distance: 2.9 }));
  $('btn-view-top').addEventListener('click', () => view.setCamera({ yaw: 0, pitch: 0.02, distance: 2.9 }));
  $('btn-view-front').addEventListener('click', () => view.setCamera({ yaw: 0, pitch: 1.5, distance: 2.9 }));
  $('btn-view-side').addEventListener('click', () => view.setCamera({ yaw: Math.PI / 2, pitch: 0.02, distance: 2.9 }));
}

/* ---------------- 总刷新 / 防抖重算 ---------------- */

function fullRefresh() {
  renderPresetBar();
  renderGenerators();
  renderAtomEditor();
  recompute();
  updateHistoryButtons();
}

function recompute() {
  updateGenStatus();
  const result = C.computeModel(doc);
  if (!result.ok) {
    model = null;
    liveOrbit = null;
    if (result.groupError) {
      const ge = result.groupError;
      if (ge.stage === 'closure') {
        showErrorBanner(`<b>群闭包超限（第 ${ge.overflow.generatorIndex + 1} 行 ${ge.overflow.generatorLabel}）</b>\n${escapeHtml(ge.overflow.message)}`);
      } else {
        const msgs = (ge.errors || []).map((e) => `• 第 ${e.row} 行 ${e.cell ? `[${e.cell}] ` : ''}：${e.message}`).join('\n');
        showErrorBanner(`<b>生成元校验未通过，闭包未计算：</b>\n${escapeHtml(msgs)}`);
      }
    } else if (result.orbitError) {
      showErrorBanner(`<b>轨道计算失败：</b>${escapeHtml(result.orbitError)}`);
    }
    renderClosure();
    renderOrbitTable(null);
    renderTransition(null);
    renderAccounting();
    renderCompose();
    return;
  }
  clearErrorBanner();
  model = result;
  liveOrbit = result.orbit;
  // 群签名变化时重置复合选择
  const sig = result.group.map((e) => e.key).join('|');
  if (guideCache.sig && guideCache.sig !== sig) { compAKey = null; compBKey = null; builderTokens = []; }
  renderClosure();
  renderCompose();
  renderOrbitTable(result.orbit);
  renderTransition(result.orbit);
  renderAccounting();
  syncView(result.orbit);
  updateHistoryButtons();
}

function scheduleRecompute() {
  clearTimeout(recomputeTimer);
  recomputeTimer = setTimeout(() => { recompute(); scheduleAutosave(); }, 160);
}

function escapeHtml(s) {
  return String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

/* ---------------- 保存 / 打开 / 暂存 ---------------- */

function saveProject() {
  const text = C.serializeProject(doc, { camera: view?.getCamera() });
  const blob = new Blob([text], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  const slug = (doc.title || 'cryst-project').replace(/[^\w一-龥-]+/g, '-').slice(0, 40);
  a.href = url;
  a.download = `cryst-${slug}-${new Date().toISOString().slice(0, 10)}.json`;
  document.body.append(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 4000);
  toast('工程已保存：来源生成元（原始分数文本）、原子位置与占位确认均已写入', 'ok', 4200);
}

function loadProjectFile(file) {
  const reader = new FileReader();
  reader.onload = () => {
    const r = C.parseProject(String(reader.result));
    if (!r.ok) {
      showErrorBanner(`<b>工程打开失败：</b>\n${escapeHtml(r.errors.join('\n'))}`);
      toast('工程文件校验失败，请查看顶部错误', 'error', 5000);
      return;
    }
    history.commit(r.doc);
    doc = history.current;
    activePresetId = r.migratedFromSample ? 'axis-c2-sample' : null;
    builderTokens = []; compAKey = null; compBKey = null;
    selectedOrbitKey = null; selectedOrbitIndex = -1; resetTransition();
    fullRefresh();
    if (r.doc.camera && view) view.setCamera(r.doc.camera);
    scheduleAutosave();
    toast(r.migratedFromSample ? '已从公开样例输入恢复（fixtures/sample.json 风格）' : '工程已恢复：来源操作已重新闭包计算', 'ok', 4200);
  };
  reader.readAsText(file);
}

let autosaveTimer = null;
function scheduleAutosave() {
  clearTimeout(autosaveTimer);
  autosaveTimer = setTimeout(() => {
    try {
      localStorage.setItem(AUTOSAVE_KEY, C.serializeProject(doc, { camera: view?.getCamera() }));
      $('btn-restore-autosave').hidden = false;
    } catch { /* 存储不可用时静默 */ }
  }, 500);
}

function restoreAutosave() {
  try {
    const text = localStorage.getItem(AUTOSAVE_KEY);
    if (!text) return;
    const r = C.parseProject(text);
    if (!r.ok) { toast('本机暂存无法解析：' + r.errors[0], 'error'); return; }
    history.commit(r.doc);
    doc = history.current;
    activePresetId = null;
    builderTokens = []; compAKey = null; compBKey = null;
    selectedOrbitKey = null; resetTransition();
    fullRefresh();
    if (r.doc.camera && view) view.setCamera(r.doc.camera);
    toast('已恢复本机暂存工程', 'ok');
  } catch (e) { toast('恢复暂存失败：' + e.message, 'error'); }
}

/* ---------------- 顶栏事件与快捷键 ---------------- */

function bindChrome() {
  $('btn-undo').addEventListener('click', doUndo);
  $('btn-redo').addEventListener('click', doRedo);
  $('btn-save').addEventListener('click', saveProject);
  $('btn-load').addEventListener('click', () => $('file-input').click());
  $('file-input').addEventListener('change', (e) => {
    const f = e.target.files?.[0];
    if (f) loadProjectFile(f);
    e.target.value = '';
  });
  $('btn-restore-autosave').addEventListener('click', restoreAutosave);
  $('btn-selftest').addEventListener('click', openSelfTestModal);
  $('btn-add-gen').addEventListener('click', () => {
    if (doc.generators.length >= C.MAX_GENERATORS) { toast('最多 12 个生成元', 'error'); return; }
    const n = doc.generators.length + 1;
    mutateDoc((next) => {
      next.generators.push({
        id: `g${Date.now().toString(36)}-${n}`,
        label: `g${n}`, enabled: true,
        cells: {
          M: [['1', '0', '0'], ['0', '1', '0'], ['0', '0', '1']],
          t: ['0', '0', '0'],
        },
      });
    });
    // 聚焦新行第一个输入
    const rows = $('generator-table').querySelectorAll('.gen-row');
    const lastInputs = rows[rows.length - 1]?.querySelectorAll('input.frac-input');
    lastInputs?.[0]?.focus();
  });

  window.addEventListener('keydown', (e) => {
    const mod = e.ctrlKey || e.metaKey;
    if (e.key === 'Escape') closeModal();
    if (mod && e.key.toLowerCase() === 'z') {
      e.preventDefault();
      if (e.shiftKey) doRedo(); else doUndo();
    } else if (mod && e.key.toLowerCase() === 'y') {
      e.preventDefault(); doRedo();
    }
  });

  // 启动时若有暂存，显示恢复按钮
  try { if (localStorage.getItem(AUTOSAVE_KEY)) $('btn-restore-autosave').hidden = false; } catch { /* ignore */ }

  // 浏览器自测可读取公开样例（失败则 selftest 内置同值回退）
  fetch('sample.json').then((r) => (r.ok ? r.json() : null)).then((j) => { if (j) globalThis.__SAMPLE_FIXTURE__ = j; }).catch(() => {});
}

function doUndo() {
  if (history.undo()) {
    doc = history.current;
    activePresetId = null;
    builderTokens = []; compAKey = null; compBKey = null;
    selectedOrbitKey = null; resetTransition();
    fullRefresh();
    scheduleAutosave();
    toast('已撤销', 'info', 1200);
  }
}
function doRedo() {
  if (history.redo()) {
    doc = history.current;
    activePresetId = null;
    builderTokens = []; compAKey = null; compBKey = null;
    selectedOrbitKey = null; resetTransition();
    fullRefresh();
    scheduleAutosave();
    toast('已重做', 'info', 1200);
  }
}

/* ---------------- 启动 ---------------- */

function boot() {
  bindChrome();
  renderPresetBar();
  renderGenerators();
  renderAtomEditor();
  setupView();
  recompute();
  updateHistoryButtons();
}

if (typeof document !== 'undefined') {
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', boot);
  else boot();
}
