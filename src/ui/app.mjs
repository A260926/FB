// 单纯形教学台前端控制器：结构化表单 → 精确引擎 → 表格/分析/历史树渲染。
// 只负责 DOM 与交互；所有领域逻辑在 src/*.mjs，可被 Node 测试复用。

import { F, fmt } from '../fraction.mjs';
import { CASES, TOPIC_GUIDE, getCase } from '../cases.mjs';
import { xName } from '../model.mjs';
import {
  createSession, currentNode, gotoNode, undo,
  applyManualPivot, applyBlandPivot, applyRemoveRow,
  autoAdvance, describeState,
} from '../solver.mjs';
import { evaluatePivot, blandChoice } from '../tableau.mjs';
import { checkTableauCanonical, verifyHistoryTree } from '../verify.mjs';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const escapeHtml = (s) => String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const delay = (ms) => new Promise((r) => setTimeout(r, ms));

const KIND_LABEL = { decision: '决策', slack: '松弛', surplus: '剩余', artificial: '人工' };
const KIND_GROUP = { decision: '决策变量', slack: '松弛变量 s', surplus: '剩余变量 t', artificial: '人工变量 a' };

// ---------------------------------------------------------------- 前端状态

const defaultCase = getCase('phase1_ge');
const form = {
  sense: defaultCase.input.sense,
  n: defaultCase.input.c.length,
  m: defaultCase.input.constraints.length,
  c: defaultCase.input.c.slice(),
  cons: defaultCase.input.constraints.map((c) => ({ a: c.a.slice(), op: c.op, b: c.b })),
};

const ui = {
  session: null,
  selected: null,       // {r,k}
  autoRunning: false,
  autoStop: false,
};

// ---------------------------------------------------------------- 表单渲染

function initSelectors() {
  const nSel = $('#nVarsSel');
  const mSel = $('#mConsSel');
  for (let i = 1; i <= 8; i++) nSel.add(new Option(`${i} 个变量`, i));
  for (let i = 1; i <= 12; i++) mSel.add(new Option(`${i} 条约束`, i));
  nSel.value = String(form.n);
  mSel.value = String(form.m);
  $('#senseSel').value = form.sense;

  nSel.addEventListener('change', () => {
    syncFormFromDom();
    form.n = Number(nSel.value);
    while (form.c.length < form.n) form.c.push('0');
    form.c.length = form.n;
    for (const con of form.cons) {
      while (con.a.length < form.n) con.a.push('0');
      con.a.length = form.n;
    }
    renderForm();
  });
  mSel.addEventListener('change', () => {
    syncFormFromDom();
    form.m = Number(mSel.value);
    while (form.cons.length < form.m) form.cons.push({ a: new Array(form.n).fill('0'), op: '<=', b: '1' });
    form.cons.length = form.m;
    renderForm();
  });
  $('#senseSel').addEventListener('change', (e) => { form.sense = e.target.value; renderObjectiveSense(); });
}

function renderObjectiveSense() {
  const tag = $('#objSenseLabel');
  tag.textContent = form.sense === 'max' ? 'max' : 'min';
  tag.className = 'sense-tag ' + form.sense;
}

function renderForm() {
  renderObjectiveSense();
  const og = $('#objectiveGrid');
  og.style.gridTemplateColumns = `repeat(${Math.min(form.n, 4)}, minmax(0,1fr))`;
  og.innerHTML = form.c.map((v, j) => `
    <div class="obj-coef">
      <label for="obj-c-${j}">${xName(j)}</label>
      <input id="obj-c-${j}" class="coef-input obj-c" data-j="${j}" value="${escapeHtml(v)}" inputmode="decimal" aria-label="目标系数 ${xName(j)}">
    </div>`).join('');

  const cg = $('#constraintGrid');
  cg.innerHTML = form.cons.map((con, i) => {
    const preview = previewFlip(con);
    return `
    <div class="constraint-row ${preview.flipped ? 'flip-preview' : ''}" data-i="${i}" style="--n:${form.n}">
      <div class="cr-head">
        <span class="cr-id">约束 ${i + 1}</span>
        ${preview.flipped ? `<span class="cr-flip" title="右端为负，标准化时整行乘 -1 并反转方向">b&lt;0 → 反转 ${preview.normOp}</span>` : ''}
      </div>
      <div class="cr-body">
        ${con.a.map((v, j) => `<input class="coef-input cr-a" data-i="${i}" data-j="${j}" value="${escapeHtml(v)}" inputmode="decimal" aria-label="约束${i + 1} 系数 ${xName(j)}">`).join('')}
        <select class="op-select cr-op" data-i="${i}" aria-label="约束 ${i + 1} 方向">
          ${['<=', '>=', '='].map((op) => `<option value="${op}" ${con.op === op ? 'selected' : ''}>${op}</option>`).join('')}
        </select>
        <input class="rhs-input cr-b" data-i="${i}" value="${escapeHtml(con.b)}" inputmode="decimal" aria-label="约束 ${i + 1} 右端">
      </div>
    </div>`;
  }).join('');
}

/** 仅用于表单上的“即将反转”预览（解析失败时不提示）。 */
function previewFlip(con) {
  try {
    const b = F.parse(con.b || '0');
    if (b.isNeg()) {
      return { flipped: true, normOp: con.op === '<=' ? '>=' : con.op === '>=' ? '<=' : '=' };
    }
  } catch { /* 输入未完成时忽略 */ }
  return { flipped: false };
}

/** 从 DOM 读回表单到 form 模型（在重渲染/建表前调用）。 */
function syncFormFromDom() {
  $$('.obj-c').forEach((inp) => { form.c[Number(inp.dataset.j)] = inp.value; });
  $$('.constraint-row').forEach((row) => {
    const i = Number(row.dataset.i);
    form.cons[i] = form.cons[i] || { a: [], op: '<=', b: '0' };
    $$('.cr-a', row).forEach((inp) => { form.cons[i].a[Number(inp.dataset.j)] = inp.value; });
    form.cons[i].op = $('.cr-op', row).value;
    form.cons[i].b = $('.cr-b', row).value;
  });
  form.sense = $('#senseSel').value;
}

function readRawProblem() {
  syncFormFromDom();
  return {
    sense: form.sense,
    c: form.c.slice(0, form.n),
    constraints: form.cons.slice(0, form.m).map((con) => ({ a: con.a.slice(0, form.n), op: con.op, b: con.b })),
  };
}

function renderCaseChips() {
  $('#caseButtons').innerHTML = CASES.map((c) =>
    `<button class="case-chip" data-case="${c.id}" title="${escapeHtml(c.description)}">${c.title}</button>`).join('');
  $('#caseButtons').addEventListener('click', (e) => {
    const btn = e.target.closest('[data-case]');
    if (!btn) return;
    loadCase(btn.dataset.case);
  });
}

function loadCase(id) {
  const c = getCase(id);
  if (!c) return;
  form.sense = c.input.sense ?? 'max';
  form.c = c.input.c.slice();
  form.n = form.c.length;
  form.cons = c.input.constraints.map((con) => ({ a: con.a.slice(), op: con.op, b: con.b }));
  form.m = form.cons.length;
  $('#nVarsSel').value = String(form.n);
  $('#mConsSel').value = String(form.m);
  $('#senseSel').value = form.sense;
  renderForm();
  $$('.case-chip').forEach((b) => b.classList.toggle('active', b.dataset.case === id));
  buildSession();
  switchTab('bench');
}

function showFormError(msg) {
  const box = $('#formError');
  box.hidden = false;
  box.textContent = '题目无法建立：' + msg;
}
function clearFormError() { const box = $('#formError'); box.hidden = true; box.textContent = ''; }

function buildSession() {
  clearFormError();
  let session;
  try {
    session = createSession(readRawProblem());
  } catch (e) {
    showFormError(e.message);
    return;
  }
  ui.session = session;
  ui.selected = null;
  $$('.case-chip').forEach((b) => b.classList.remove('active'));
  renderAll();
  $('#standardReport').hidden = false;
}

// ---------------------------------------------------------------- 总渲染

function renderAll() {
  renderStepper();
  renderNodeHeader();
  renderTable();
  renderAnalysis();
  renderGuidance();
  renderResult();
  renderHistory();
  renderStandardReport();
  renderSelfCheckBadge();
  updateToolbarState();
}

function sessionReady() { return !!ui.session; }

function renderStepper() {
  const node = sessionReady() ? currentNode(ui.session) : null;
  const hasPhase2 = ui.session ? [...ui.session.nodes.values()].some((n) => n.stage === 'phase2') : false;
  const p1 = $('#stepPhase1');
  const p2 = $('#stepPhase2');
  p1.className = 'step' + (node?.stage === 'phase1' ? ' active' : hasPhase2 ? ' done' : '');
  p2.className = 'step' + (node?.stage === 'phase2' ? ' active' : hasPhase2 ? ' done' : '');
  $('#line1')?.classList.toggle('done', !!node);
  $('#line2')?.classList.toggle('done', hasPhase2);
}

function renderNodeHeader() {
  const branch = $('#nodeBranch');
  const title = $('#nodeTitle');
  if (!sessionReady()) { branch.textContent = ''; title.textContent = '请先输入题目并建立第一阶段表'; return; }
  const node = currentNode(ui.session);
  branch.textContent = node.branch + (node.outcome ? ' · ' + outcomeLabel(node.outcome.kind) : '');
  branch.className = 'branch-tag' + (node.branch.includes('分叉') ? ' fork' : '');
  title.innerHTML = `${escapeHtml(node.title)}<span class="node-sub">节点 ${node.id} ｜ 历史深度 ${node.depth} ｜ ${node.stage === 'phase1' ? '第一阶段表（目标 w）' : '第二阶段表（目标 z）'}</span>`;
}

function outcomeLabel(kind) {
  return ({ optimal: '✓ 最优', infeasible: '✗ 不可行', unbounded: '↗ 无界', error: '错误', 'phase1-unbounded': '异常无界' })[kind] || kind;
}

function updateToolbarState() {
  const has = sessionReady();
  $('#blandStepBtn').disabled = !has || ui.autoRunning;
  $('#autoBtn').disabled = !has || ui.autoRunning;
  $('#stopAutoBtn').hidden = !ui.autoRunning;
  $('#undoBtn').disabled = !has || !currentNode(ui.session)?.parentId || ui.autoRunning;
  $('#latestBtn').disabled = !has || ui.autoRunning;
  $('#buildBtn').disabled = ui.autoRunning;
}

// ---------------------------------------------------------------- 表格

function groupRuns(t) {
  const runs = [];
  for (let k = 0; k < t.V; k++) {
    const kind = t.vars[k].kind;
    const last = runs[runs.length - 1];
    if (last && last.kind === kind) last.span++;
    else runs.push({ kind, span: 1 });
  }
  return runs;
}

function renderTable() {
  const wrap = $('#tableauTable');
  if (!sessionReady()) { wrap.innerHTML = '<tbody><tr><td class="muted" style="padding:2rem;text-align:center">尚未建立表。请在左侧输入题目，或点击一个教学案例。</td></tr></tbody>'; return; }
  const node = currentNode(ui.session);
  const t = node.tableau;
  const sel = ui.selected;
  const ev = sel ? evaluatePivot(t, sel.r, sel.k) : null;
  const legalSet = new Set(ev?.ratios?.legalRows ?? []);
  const lastAction = node.action?.type === 'pivot' ? node.action : null;

  const groupHead = groupRuns(t).map((g) =>
    `<th class="group-${g.kind}" colspan="${g.span}">${KIND_GROUP[g.kind] ?? g.kind}</th>`).join('');
  const colHead = t.vars.map((v, k) =>
    `<th class="col-header col-${v.kind}" title="${KIND_LABEL[v.kind]}变量 ${v.name}">${escapeHtml(v.name)}<span class="var-kind">${KIND_LABEL[v.kind]}</span></th>`).join('');

  const bodyRows = [];
  for (let r = 0; r < t.m; r++) {
    const meta = t.rowMeta?.[r];
    const basisName = t.vars[t.basis[r]]?.name ?? '?';
    const cells = [];
    for (let k = 0; k < t.V; k++) {
      const val = t.rows[r][k];
      const classes = ['cell'];
      if (val.isZero()) classes.push('zero');
      if (val.isNeg()) classes.push('neg');
      if (t.basis[r] === k) classes.push('basis-cell');
      if (sel && sel.r === r && sel.k === k) classes.push('selected');
      if (lastAction && lastAction.row === r && lastAction.col === k) classes.push('last-pivot');
      if (sel && sel.k === k && legalSet.has(r)) classes.push('legal-ratio');
      cells.push(`<td class="cell-td"><button type="button" class="${classes.join(' ')}" data-r="${r}" data-k="${k}" aria-label="枢轴单元格 第${r + 1}行 ${t.vars[k].name} 列 值 ${fmt(val)}">${fmt(val)}</button></td>`);
    }
    bodyRows.push(`<tr>
      <th class="row-head">
        <span class="basis-name">${escapeHtml(basisName)}</span>
        <span class="source-tag">原约束 C${(meta?.origIndex ?? r) + 1}${meta?.flipped ? ' <span class="flip-flag">×(−1)反转</span>' : ''} · 标准化方向 ${meta?.normOp ?? ''}</span>
      </th>
      ${cells.join('')}
      <td class="rhs-col">${fmt(t.rows[r][t.V])}</td>
    </tr>`);
  }

  const qCells = t.obj.map((q, k) =>
    `<td class="${q.isZero() ? 'zero' : q.isNeg() ? 'neg' : ''}">${fmt(q)}</td>`).join('');
  const sigmaCells = t.obj.map((q) => `<td>${fmt(q.neg())}</td>`).join('');

  wrap.innerHTML = `
    <thead>
      <tr class="group-row">
        <th class="corner" rowspan="2">基变量 ＼ 行来源</th>
        ${groupHead}
        <th class="rhs-col" rowspan="2">右端<br>b</th>
      </tr>
      <tr class="col-row">${colHead}</tr>
    </thead>
    <tbody>${bodyRows.join('')}</tbody>
    <tfoot>
      <tr class="obj-row">
        <th class="row-head obj-label">目标方程 ${t.objName} + Σq·x = q₀
          <span class="source-tag">${t.sense === 'max' ? '最大化：改善列 q&lt;0' : '最小化：改善列 q&gt;0'}</span>
        </th>
        ${qCells}
        <td class="rhs-col obj-rhs" title="当前目标值（基可行解处）">${fmt(t.obj[t.V])}</td>
      </tr>
      <tr class="sigma-row">
        <th class="row-head sigma-label">检验数 σ = −q（教材同口径，仅供对照）</th>
        ${sigmaCells}
        <td class="rhs-col">—</td>
      </tr>
    </tfoot>`;

  // 图例
  $('#tableLegend').innerHTML = `
    <span class="legend-chip"><span class="legend-swatch" style="background:var(--primary)"></span>决策变量</span>
    <span class="legend-chip"><span class="legend-swatch" style="background:var(--green)"></span>松弛 s（系数 +1）</span>
    <span class="legend-chip"><span class="legend-swatch" style="background:var(--amber)"></span>剩余 t（系数 −1）</span>
    <span class="legend-chip"><span class="legend-swatch" style="background:var(--purple)"></span>人工 a</span>
    <span class="legend-chip"><span class="legend-swatch" style="background:#fff3bf;border:1.5px solid var(--gold)"></span>本次枢轴</span>
    <span class="legend-chip"><span class="legend-swatch" style="background:transparent;border:1.5px solid var(--green)"></span>最小比值行</span>
    <span class="muted">点击任意系数格选择枢轴；绿圈为比值检验选中行。</span>`;
}

// ---------------------------------------------------------------- 分析面板

function renderAnalysis() {
  const panel = $('#analysisPanel');
  if (!sessionReady()) { panel.innerHTML = '<h3>枢轴分析</h3><p class="muted">建表后在此显示比值检验与合法性判定。</p>'; return; }
  const node = currentNode(ui.session);
  const t = node.tableau;

  if (!ui.selected) {
    const ch = blandChoice(t);
    let body = '';
    if (ch.kind === 'pivot') {
      const enter = t.vars[ch.col].name;
      const leave = t.vars[t.basis[ch.row]].name;
      body = `
        <h3>Bland 推荐枢轴</h3>
        <div class="verdict info">
          最小下标改善列 <b>${escapeHtml(enter)}</b> 入基；第 ${ch.row + 1} 行基变量 <b>${escapeHtml(leave)}</b> 出基。<br>
          最小比值 θ* = ${fmt(ch.minTheta)}${ch.tie ? `（${ch.legalRows.length} 行并列，按基变量最小下标选定第 ${ch.row + 1} 行）` : ''}${ch.degenerate ? '；θ*=0，<b>退化枢轴</b>' : ''}。
        </div>
        <div class="analysis-actions">
          <button class="btn primary" id="selectBlandBtn">选中该 Bland 枢轴</button>
          <button class="btn" id="blandStepBtn2">直接执行 Bland 单步</button>
        </div>
        <p class="small muted" style="margin-top:.6rem">也可以直接点击表中任意单元格，系统会给出该枢轴的比值检验与旋转后右端预测；只有保持所有右端非负的枢轴才允许执行。</p>`;
    } else if (ch.kind === 'optimal') {
      body = `<h3>当前表已达最优符号条件</h3><div class="verdict ok">所有列均不满足当前目标方向的改善条件。最终结果见下方结果面板。</div>`;
    } else {
      body = `<h3>发现无界方向</h3><div class="verdict" style="background:var(--amber-soft);border-color:#ffe58f;color:var(--amber)">改善列 <b>${escapeHtml(t.vars[ch.col].name)}</b> 在所有约束行中系数 ≤ 0，比值检验无正分母 → 无界射线，详见结果面板。</div>`;
    }
    panel.innerHTML = body;
    $('#selectBlandBtn')?.addEventListener('click', () => {
      if (ch.kind === 'pivot') { ui.selected = { r: ch.row, k: ch.col }; renderAll(); }
    });
    $('#blandStepBtn2')?.addEventListener('click', () => doBlandStep());
    return;
  }

  const { r, k } = ui.selected;
  const ev = evaluatePivot(t, r, k);
  const enterName = t.vars[k]?.name ?? '?';
  const leaveName = t.vars[t.basis[r]]?.name ?? '?';
  let ratioRows = '';
  if (ev.ratios) {
    ratioRows = `<table class="ratio-table">
      <thead><tr><th>约束行</th><th>基变量</th><th>aᵣₖ</th><th>θ=b/a</th></tr></thead><tbody>
      ${t.rows.map((row, rr) => {
        const a = row[k];
        const isMin = ev.ratios.legalRows.includes(rr);
        if (a.isPos()) {
          const theta = row[t.V].div(a);
          return `<tr class="${isMin ? 'min' : ''}"><td>第 ${rr + 1} 行</td><td>${escapeHtml(t.vars[t.basis[rr]].name)}</td><td>${fmt(a)}</td><td>${fmt(theta)}${isMin ? ' ✓' : ''}</td></tr>`;
        }
        return `<tr class="excluded"><td>第 ${rr + 1} 行</td><td>${escapeHtml(t.vars[t.basis[rr]].name)}</td><td>${fmt(a)}</td><td>系数≤0，不参与</td></tr>`;
      }).join('')}
      </tbody></table>`;
  }

  const rhsPred = ev.newRhs ? `<details style="margin-top:.4rem"><summary class="small muted" style="cursor:pointer">旋转后各行右端预测（${ev.newRhs.map((b, rr) => `R${rr + 1}=${fmt(b)}`).join('，')}）</summary>
    <table class="ratio-table"><tbody>${ev.newRhs.map((b, rr) => `<tr class="${b.isNeg() ? 'excluded' : ''}"><td>第 ${rr + 1} 行新右端</td><td>${fmt(b)}</td></tr>`).join('')}</tbody></table></details>` : '';

  const verdict = ev.ok
    ? `<div class="verdict ok"><b>合法枢轴 ✓</b><br>${ev.reasons.join('<br>') || `枢轴元素 ${fmt(ev.pivot)} ≠ 0，且旋转后所有右端仍非负。`}${ev.warnings.length ? '<br>' + ev.warnings.join('<br>') : ''}</div>`
    : `<div class="verdict bad"><b>非法枢轴 ✗</b><br>${ev.reasons.join('<br>')}</div>`;

  const ch = blandChoice(t);
  const blandHint = ch.kind === 'pivot' && !(ch.row === r && ch.col === k)
    ? `<button class="btn ghost" id="useBlandSel">改用 Bland 选择（第 ${ch.row + 1} 行 / ${t.vars[ch.col].name}）</button>` : '';

  panel.innerHTML = `
    <h3>枢轴分析</h3>
    <dl class="kv">
      <dt>位置</dt><dd>第 ${r + 1} 约束行 × ${escapeHtml(enterName)} 列</dd>
      <dt>枢轴元素</dt><dd>${ev.pivot ? fmt(ev.pivot) : '—'}</dd>
      <dt>换基</dt><dd>${escapeHtml(leaveName)} 出基 → ${escapeHtml(enterName)} 入基</dd>
    </dl>
    ${verdict}
    ${ratioRows}
    ${rhsPred}
    <div class="analysis-actions">
      <button class="btn primary" id="execPivotBtn" ${ev.ok ? '' : 'disabled'}>执行枢轴</button>
      <button class="btn ghost" id="clearSelBtn">取消选择</button>
      ${blandHint}
    </div>`;
  $('#execPivotBtn')?.addEventListener('click', doExecuteSelected);
  $('#clearSelBtn')?.addEventListener('click', () => { ui.selected = null; renderAll(); });
  $('#useBlandSel')?.addEventListener('click', () => { if (ch.kind === 'pivot') { ui.selected = { r: ch.row, k: ch.col }; renderAll(); } });
}

function doExecuteSelected() {
  if (!ui.selected) return;
  const { r, k } = ui.selected;
  const res = applyManualPivot(ui.session, ui.session.currentId, r, k);
  if (!res.ok) {
    // 理论上按钮已禁用；兜底刷新分析
    renderAnalysis();
    return;
  }
  ui.selected = null;
  renderAll();
}

function doBlandStep() {
  const res = applyBlandPivot(ui.session, ui.session.currentId);
  if (!res.ok) { renderAll(); return; }
  ui.selected = null;
  renderAll();
}

// 表格单元格点击（事件委托）
$('#tableauTable').addEventListener('click', (e) => {
  const btn = e.target.closest('button.cell');
  if (!btn || !ui.session || ui.autoRunning) return;
  ui.selected = { r: Number(btn.dataset.r), k: Number(btn.dataset.k) };
  renderTable();
  renderAnalysis();
});

// ---------------------------------------------------------------- 引导面板（第一阶段收尾 / 阶段切换）

function renderGuidance() {
  const box = $('#guidancePanel');
  if (!sessionReady()) { box.innerHTML = ''; return; }
  const node = currentNode(ui.session);
  const parts = [];

  if (node.action?.type === 'phase2-restore') {
    const steps = node.action.canonSteps ?? [];
    parts.push(`<div class="guidance-card ready">
      <h3>第三阶段：原目标恢复</h3>
      <p class="small">已丢弃全部人工列，携行当前规范约束行与基身份，用学生输入的原目标重建目标方程 <code>z − Σ cⱼxⱼ = 0</code>，再对当前基消元：</p>
      ${steps.length ? `<ul class="small">${steps.map((s) => `<li>基变量 <b>${escapeHtml(s.basicName)}</b> 在目标行中的系数为 ${fmt(F.from(s.factor))}，执行目标行 − (${fmt(F.from(s.factor))})×第 ${s.row + 1} 约束行 将其消为 0。</li>`).join('')}</ul>` : '<p class="small">原目标在当前基列上的系数已为 0，无需消元（当前基恰好是原目标的规范基）。</p>'}
      <p class="small muted">现在可继续 Bland 单步 / 自动演示，或点击表格单元格手动选枢轴。</p>
    </div>`);
  }

  if (node.stage === 'phase1') {
    const st = describeState(ui.session, node);
    if (st.zeroArt.length > 0) {
      const cards = st.zeroArt.map((z) => `
        <div class="cert-box" style="margin:.4rem 0">
          <div><span class="pill purple">零值人工基行</span> 第 ${z.row + 1} 行 ｜ 基变量 <b>${escapeHtml(z.basicName)}</b> ｜ 基值 ${z.rhsText ?? fmt(F.from(z.rhs))}</div>
          ${z.allStructZero
            ? `<p class="small" style="margin:.4rem 0">该行在全部非人工列（决策/松弛/剩余）上系数 <b>全为 0</b>：它是标准化约束行的线性组合（组合系数 ${z.combo.map((c, i) => `C${i + 1}:${fmt(F.from(c))}`).join('，')}），属于<b>冗余/派生行</b>。凭证书删除该行，不改变原问题可行域。</p>
               <div class="action-row"><button class="btn primary" data-guidance="remove-row" data-row="${z.row}">删除第 ${z.row + 1} 行（冗余）</button></div>`
            : `<p class="small" style="margin:.4rem 0">该行非人工列存在非零系数：<b>${z.nonzero.map((n) => `${escapeHtml(n.name)}=${fmt(F.from(n.value))}`).join('，')}</b>。不能直接删行，应选一个非零元换基，把人工变量逐出基（该行右端为 0，负枢轴也合法）。</p>
               <div class="action-row">
                 ${z.nonzero.slice(0, 6).map((n) => `<button class="btn" data-guidance="select-cell" data-row="${z.row}" data-col="${n.col}">选 ${escapeHtml(n.name)}（${fmt(F.from(n.value))}）</button>`).join('')}
                 <button class="btn primary" data-guidance="expel-auto" data-row="${z.row}">最小下标非零元自动换基</button>
               </div>`}
        </div>`).join('');
      parts.push(`<div class="guidance-card phase1-resolve">
        <h3>第二阶段前置判定：零值人工变量仍在基内（${st.zeroArt.length} 行）</h3>
        <p class="small">第一阶段最优 w*=${st.wText}。请逐行区分<b>冗余约束</b>与<b>需要换基</b>——系统不会未经判定直接删除任何行。</p>
        ${cards}
      </div>`);
    } else if (st.readyForPhase2) {
      parts.push(`<div class="guidance-card ready">
        <h3>第一阶段完成 ✓</h3>
        <p class="small">w* = 0，所有人工变量均已退出基（或冗余行已按证书删除）。可以恢复学生输入的原目标，进入第二阶段。</p>
        <div class="action-row"><button class="btn primary" data-guidance="restore-phase2">恢复原目标 z，进入第二阶段 →</button></div>
      </div>`);
    } else if (!st.infeasibleNow && st.bland.kind === 'pivot') {
      parts.push(`<div class="guidance-card">
        <h3>第一阶段进行中</h3>
        <p class="small">当前 w = ${st.wText}，仍有改善列。可用「Bland 单步」逐步计算，或「自动演示」由 Bland 规则完成第一阶段与收尾判定。</p>
      </div>`);
    }
  }
  box.innerHTML = parts.join('');
}

$('#guidancePanel').addEventListener('click', (e) => {
  const btn = e.target.closest('[data-guidance]');
  if (!btn || !ui.session || ui.autoRunning) return;
  const node = currentNode(ui.session);
  const act = btn.dataset.guidance;
  if (act === 'select-cell') {
    ui.selected = { r: Number(btn.dataset.row), k: Number(btn.dataset.col) };
    renderAll();
  } else if (act === 'remove-row') {
    const res = applyRemoveRow(ui.session, node.id, Number(btn.dataset.row));
    if (!res.ok) { alert(res.error); return; }
    ui.selected = null; renderAll();
  } else if (act === 'expel-auto' || act === 'restore-phase2') {
    stepAutoOnce();
  }
});

async function stepAutoOnce() {
  if (!ui.session) return;
  const res = autoAdvance(ui.session, ui.session.currentId);
  ui.selected = null;
  renderAll();
  return res;
}

// ---------------------------------------------------------------- 结果面板

function renderResult() {
  const box = $('#resultPanel');
  if (!sessionReady()) { box.innerHTML = ''; return; }
  const node = currentNode(ui.session);
  const st = describeState(ui.session, node);
  const cards = [];

  if (node.stage === 'phase2' && st.solution) {
    const sol = st.solution;
    const rows = sol.constraintChecks.map((c) => `
      <tr>
        <td>C${c.index + 1}${c.flipped ? ' <span class="pill amber">已反转</span>' : ''}</td>
        <td class="num">${escapeHtml(c.op)} ${escapeHtml(c.bText)}</td>
        <td class="num">${escapeHtml(c.lhsText)}</td>
        <td>${c.satisfied ? '<span class="check-ok">✓ 满足</span>' : '<span class="check-bad">✗ 矛盾</span>'}</td>
      </tr>`).join('');
    cards.push(`<div class="result-card optimal">
      <div class="result-head">
        <span class="pill green">最优解 OPTIMAL</span>
        <h3>第二阶段到达最优 · ${sol.sense === 'max' ? '最大化' : '最小化'} z*</h3>
        <span class="big-value">z* = ${escapeHtml(sol.zText)}</span>
        ${sol.objectiveMatches ? '<span class="pill blue">c·x = z 精确一致</span>' : '<span class="pill red">目标核对不一致</span>'}
      </div>
      <div class="solution-vector">${sol.xText.map((v, j) => `<span class="solution-var">${xName(j)} = <b>${escapeHtml(v)}</b></span>`).join('')}</div>
      ${sol.degenerate ? `<p class="small"><span class="pill amber">退化</span> 存在取值为 0 的基变量：${sol.zeroBasics.map((b) => `${escapeHtml(b.name)}=0`).join('、')}。Bland 路径已保证不循环。</p>` : ''}
      ${sol.alternativeCols.length ? `<p class="small"><span class="pill blue">多重最优</span> 非基列 ${sol.alternativeCols.map(escapeHtml).join('、')} 的检验数为 0，存在其他同优顶点；可回到历史表手动选择零检验数枢轴分叉探索。</p>` : ''}
      <h4 class="small" style="margin:.6rem 0 .3rem">代回学生输入的原始约束（精确分数逐项核对）</h4>
      <table class="sub-checks"><thead><tr><th>原约束</th><th>原方向/右端</th><th>最优解左端</th><th>核对</th></tr></thead><tbody>${rows}</tbody></table>
    </div>`);
  }

  if (node.stage === 'phase2' && st.unbounded) {
    const c = st.unbounded;
    cards.push(`<div class="result-card unbounded">
      <div class="result-head">
        <span class="pill amber">无界 UNBOUNDED</span>
        <h3>存在可行射线，目标沿方向无限${c.sense === 'max' ? '增大' : '减小'}</h3>
      </div>
      <div class="cert-box">
        <div class="cert-eq">起点：${c.xExpression.map((e) => `<div>${escapeHtml(e)}</div>`).join('')}</div>
        <div class="cert-eq" style="margin-top:.4rem">${escapeHtml(c.objectiveExpression)}　（变化率 ${escapeHtml(c.rateText)}）</div>
        <p class="small">${escapeHtml(c.conclusion)}</p>
      </div>
      <h4 class="small">方向代回原始约束（对所有 t≥0）</h4>
      <table class="sub-checks"><thead><tr><th>原约束</th><th>x(t) 左端表达式</th><th>起点</th><th>斜率相容性</th></tr></thead><tbody>
        ${c.constraintChecks.map((k) => `<tr>
          <td>C${k.index + 1} ${escapeHtml(k.op)} ${escapeHtml(k.b)}</td>
          <td class="num">${escapeHtml(k.expression)}</td>
          <td>${k.at0 ? '<span class="check-ok">✓</span>' : '<span class="check-bad">✗</span>'}</td>
          <td>${k.rayCompatible ? '<span class="check-ok">相容</span>' : '<span class="check-bad">需复核</span>'} <span class="muted">${escapeHtml(k.slopeNote)}</span></td>
        </tr>`).join('')}
      </tbody></table>
      <p class="small muted" style="margin-top:.5rem">射线在增强表中的方向向量（含基变量/松弛变化率）：${c.rayVars.map((v) => `${escapeHtml(v.name)}: d=${escapeHtml(v.dText)}`).join('；')}。</p>
    </div>`);
  }

  if (node.stage === 'phase1' && st.certificate) {
    const c = st.certificate;
    cards.push(`<div class="result-card infeasible">
      <div class="result-head">
        <span class="pill red">不可行 INFEASIBLE</span>
        <h3>第一阶段最优 w* = ${escapeHtml(c.wstarText)} &gt; 0：原问题无可行解</h3>
      </div>
      <div class="cert-box">
        <p class="small" style="margin-top:0">${escapeHtml(c.contradiction)}</p>
        <div class="cert-eq">λ 组合（目标行来源）：${c.lambdaLines.map((l) => `λ<sub>C${l.index + 1}</sub>=${escapeHtml(l.lambdaText)}`).join('，') || '（无）'}</div>
        <div class="cert-eq">组合方程：${escapeHtml(c.equation)}</div>
        <h4 class="small" style="margin:.5rem 0 .2rem">每个非人工量都能代回原约束（均 ≥ 0）</h4>
        <ul class="small" style="margin:0;padding-left:1.1rem">${c.mapping.map((m) => `<li><b>${escapeHtml(m.name)}</b>：${escapeHtml(m.meaning)}</li>`).join('')}</ul>
      </div>
      <p class="small"><b>不可行 ≠ 无界：</b>这里可行域为空（约束互相矛盾）；无界是可行但目标可沿射线无限改善。两类终止在本台分别给出证书。</p>
    </div>`);
  }

  box.innerHTML = cards.join('');
}

// ---------------------------------------------------------------- 历史树

function renderHistory() {
  const box = $('#historyTree');
  if (!sessionReady()) { box.innerHTML = '<p class="hint">建表后显示历史树。</p>'; return; }
  const session = ui.session;
  const root = session.nodes.get(session.rootId);
  const renderNode = (node) => {
    const dotCls = ['hist-dot'];
    if (node.branch.includes('分叉')) dotCls.push('fork');
    if (node.outcome?.kind === 'optimal') dotCls.push('outcome-optimal');
    if (node.outcome?.kind === 'infeasible') dotCls.push('outcome-infeasible');
    if (node.outcome?.kind === 'unbounded') dotCls.push('outcome-unbounded');
    const badge = node.stage === 'phase1' ? '一阶段' : '二阶段';
    return `<li>
      <button class="hist-node ${node.id === session.currentId ? 'current' : ''}" data-id="${node.id}">
        <span class="${dotCls.join(' ')}"></span>
        <span class="hist-label">
          <span class="t">${escapeHtml(node.label)}</span>
          <span class="m">${escapeHtml(node.branch)} · ${badge}${node.action?.via === 'bland' ? ' · Bland' : node.action?.via === 'manual' ? ' · 手动' : node.action?.via === 'expel-auto' ? ' · 自动换基' : node.action?.via === 'expel-manual' ? ' · 手动换基' : ''}</span>
        </span>
        <span class="hist-badge">${node.outcome ? outcomeLabel(node.outcome.kind) : ''}</span>
      </button>
      ${node.children.length ? `<ul class="hist-list">${node.children.map((id) => renderNode(session.nodes.get(id))).join('')}</ul>` : ''}
    </li>`;
  };
  box.innerHTML = `<ul class="hist-list">${renderNode(root)}</ul>`;
}

$('#historyTree').addEventListener('click', (e) => {
  const btn = e.target.closest('button.hist-node');
  if (!btn || !ui.session) return;
  if (ui.autoRunning) { ui.autoStop = true; }
  gotoNode(ui.session, btn.dataset.id);
  ui.selected = null;
  renderAll();
});

// ---------------------------------------------------------------- 标准化报告

function renderStandardReport() {
  const report = $('#standardReport');
  if (!sessionReady()) { report.hidden = true; return; }
  report.hidden = false;
  const std = ui.session.std;
  $('#standardEvents').innerHTML = std.events.map((ev) =>
    `<li class="kind-${ev.kind}">${escapeHtml(ev.text)}</li>`).join('');

  $('#mappingTable').innerHTML = `
    <thead><tr><th>原约束（学生输入）</th><th>标准化后（含新增变量）</th><th>处理</th></tr></thead>
    <tbody>${std.rows.map((r) => `
      <tr>
        <td class="eq">${escapeHtml(fmtLinearOriginal(r.origA, r.origOp, r.origB))}</td>
        <td class="eq">${escapeHtml(formatStdRowText(r))}</td>
        <td>${r.flipped ? '<span class="pill amber">b&lt;0 乘−1 并反转方向</span>' : r.origB.isZero() ? '<span class="pill blue">b=0 不反转</span>' : '<span class="pill green">b≥0 保持方向</span>'}</td>
      </tr>`).join('')}</tbody>`;

  $('#varIdentity').innerHTML = std.vars.map((v) =>
    `<span class="var-chip" style="border-top:3px solid var(--${v.kind === 'decision' ? 'primary' : v.kind === 'slack' ? 'green' : v.kind === 'surplus' ? 'amber' : 'purple'})">
      <b>${escapeHtml(v.name)}</b> <span class="muted">${KIND_LABEL[v.kind]}${v.constraintIndex != null ? `·C${v.constraintIndex + 1}` : ''}</span>
    </span>`).join('');
}

function fmtLinearOriginal(a, op, b) {
  const parts = [];
  a.forEach((coef, j) => {
    if (coef.isZero()) return;
    const name = xName(j);
    const abs = coef.abs();
    const body = abs.eq(F.ONE) ? name : `${fmt(abs)}·${name}`;
    if (!parts.length) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  });
  return `${parts.length ? parts.join(' ') : '0'} ${op} ${fmt(b)}`;
}

function formatStdRowText(r) {
  // 复用 model 的行向量直接渲染等式（含全部列）
  const parts = [];
  const names = {};
  ui.session.std.vars.forEach((v) => { names[v.col] = v.name; });
  for (let k = 0; k < ui.session.std.V; k++) {
    const coef = r.row[k];
    if (coef.isZero()) continue;
    const name = names[k];
    const abs = coef.abs();
    const body = abs.eq(F.ONE) ? name : `${fmt(abs)}·${name}`;
    if (!parts.length) parts.push((coef.isNeg() ? '−' : '') + body);
    else parts.push((coef.isNeg() ? '− ' : '+ ') + body);
  }
  return `${parts.length ? parts.join(' ') : '0'} = ${fmt(r.row[ui.session.std.V])}`;
}

// ---------------------------------------------------------------- 自检

function renderSelfCheckBadge() { /* 结果由按钮触发 */ }

$('#verifyBtn').addEventListener('click', () => {
  const box = $('#verifyReport');
  if (!sessionReady()) return;
  const errors = verifyHistoryTree(ui.session);
  const n = ui.session.nodes.size;
  box.hidden = false;
  if (errors.length === 0) {
    box.className = 'verify-report';
    box.textContent = `全历史自检通过 ✓ 共 ${n} 张表、${ui.session.rootId ? '' : ''}所有枢轴边：基列单位化、右端非负、来源组合恒等式、枢轴重算一致、第一阶段 w=Σ人工基值、最优解/射线/证书的原问题映射全部为精确分数核对（0 错误）。`;
  } else {
    box.className = 'verify-report bad';
    box.textContent = `发现 ${errors.length} 个问题：\n` + errors.slice(0, 30).join('\n');
  }
});

// ---------------------------------------------------------------- 工具条动作

$('#buildBtn').addEventListener('click', buildSession);
$('#resetFormBtn').addEventListener('click', () => {
  const c = getCase('prod_plan');
  form.sense = c.input.sense; form.c = c.input.c.slice(); form.n = form.c.length;
  form.cons = c.input.constraints.map((con) => ({ a: con.a.slice(), op: con.op, b: con.b }));
  form.m = form.cons.length;
  $('#nVarsSel').value = String(form.n); $('#mConsSel').value = String(form.m); $('#senseSel').value = form.sense;
  renderForm();
});
$('#blandStepBtn').addEventListener('click', doBlandStep);
$('#undoBtn').addEventListener('click', () => { if (ui.session) { undo(ui.session); ui.selected = null; renderAll(); } });
$('#latestBtn').addEventListener('click', () => {
  if (ui.session?.lastNodeId) { gotoNode(ui.session, ui.session.lastNodeId); ui.selected = null; renderAll(); }
});
$('#collapseReportBtn').addEventListener('click', () => { $('#standardReport').hidden = true; });
$('#stageStepper').addEventListener('click', (e) => {
  const btn = e.target.closest('[data-goto="report"]');
  if (btn && !$('#standardReport').hidden) $('#standardReport').scrollIntoView({ behavior: 'smooth', block: 'start' });
  else if (btn) { $('#standardReport').hidden = false; $('#standardReport').scrollIntoView({ behavior: 'smooth' }); }
});

// 自动演示（异步逐帧，可停止）
$('#autoBtn').addEventListener('click', async () => {
  if (!ui.session || ui.autoRunning) return;
  ui.autoRunning = true; ui.autoStop = false; ui.selected = null;
  updateToolbarState();
  renderAnalysis();
  const stepMs = 520;
  try {
    while (!ui.autoStop) {
      const res = autoAdvance(ui.session, ui.session.currentId);
      renderAll();
      if (res.done) break;
      await delay(stepMs);
    }
  } catch (e) {
    $('#formError').hidden = false;
    $('#formError').textContent = '自动演示出错：' + e.message;
  } finally {
    ui.autoRunning = false;
    updateToolbarState();
  }
});
$('#stopAutoBtn').addEventListener('click', () => { ui.autoStop = true; });

// ---------------------------------------------------------------- 页签与材料页

function switchTab(name) {
  $$('.tab-btn').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  $$('.tab-panel').forEach((p) => { p.hidden = p.id !== 'tab-' + name; });
  if (name === 'materials') renderMaterials();
  if (name === 'conventions') renderConventions();
}
$('#mainTabs').addEventListener('click', (e) => {
  const btn = e.target.closest('.tab-btn');
  if (btn) switchTab(btn.dataset.tab);
});

function renderMaterials() {
  $('#topicCards').innerHTML = TOPIC_GUIDE.map((t) => `
    <article class="topic-card">
      <h3>${escapeHtml(t.title)}</h3>
      <p class="intro">${escapeHtml(t.intro)}</p>
      <ul>${t.facts.map((f) => `<li>${escapeHtml(f)}</li>`).join('')}</ul>
      <div class="action-row"><button class="btn primary" data-load-case="${t.practiceCase}">载入配套案例</button></div>
    </article>`).join('');

  $('#caseMaterials').innerHTML = CASES.map((c) => `
    <article class="case-mat">
      <h3>${escapeHtml(c.title)} <span class="pill blue">${escapeHtml(c.badge)}</span></h3>
      <p>${escapeHtml(c.description)}</p>
      ${c.material.paragraphs.map((p) => `<p>${escapeHtml(p)}</p>`).join('')}
      <ul>${c.material.points.map((p) => `<li>${escapeHtml(p)}</li>`).join('')}</ul>
      <div class="load-row"><button class="btn" data-load-case="${c.id}">在枢轴台打开此案例</button></div>
    </article>`).join('');
}
$('#tab-materials').addEventListener('click', (e) => {
  const btn = e.target.closest('[data-load-case]');
  if (btn) loadCase(btn.dataset.loadCase);
});

function renderConventions() {
  $('#conventionsBody').innerHTML = `
    <h3>1. 精确分数运算</h3>
    <p>所有系数、比值、右端项、目标值都用 <code>src/fraction.mjs</code> 的 <code>Fraction</code>（分子分母为 BigInt，构造时约分化简）。输入支持整数、<code>a/b</code>、有限小数；界面显示与测试断言均不经过浮点数。</p>
    <h3>2. 标准化与负右端</h3>
    <ul>
      <li>决策变量 x₁..xₙ ≥ 0（n≤8）；约束 m≤12，方向可为 ≤ / ≥ / =。</li>
      <li>右端 b&lt;0 时整行乘 −1：系数与右端变号，方向同时反转（≤↔≥，= 不变）；每行保留 <code>flipped</code> 与原约束序号。</li>
      <li>≤ 加松弛 s（+1 单位基）；≥ 加剩余 t（−1）与人工 a（+1，初始基）；= 只加人工 a。</li>
    </ul>
    <h3>3. 表的符号约定</h3>
    <p>表中最后一行是目标方程 <code>OBJ + Σ qⱼxⱼ = q₀</code>，基列系数为 0，当前目标值就是 q₀。最大化时改善列为 qⱼ&lt;0；最小化时改善列为 qⱼ&gt;0（页面另给教材口径检验数 σ=−q 对照）。枢轴 = 归一化枢轴行 + 高斯消去其余行（含目标行），并用并行的来源组合矩阵记录每行相对标准化约束的线性组合。</p>
    <h3>4. 第一阶段与零值人工基行</h3>
    <p>第一阶段最小化 w=Σa。最优 w*&gt;0 ⇒ 不可行，并由目标行的 λ 组合生成矛盾证书；w*=0 后若零值人工仍在基中：结构列全零 ⇒ 线性相关冗余行，凭组合证书删行；存在非零结构系数 ⇒ 以非零元换基驱逐（零右端行允许负枢轴）。绝不直接删除对应行。</p>
    <h3>5. Bland、退化与手动分叉</h3>
    <p>自动演示用 Bland：最小下标改善列入基，最小比值并列时基变量列号最小的行出基，精确算术下确定性终止。手动枢轴只接受旋转后所有右端非负的合法格（系统给出比值表与右端预测）；每个节点保存显式基身份 <code>basis[r]</code> 与行来源 <code>rowMeta</code>，历史为树，回退到任意旧表后执行新枢轴即产生新分支。</p>
    <h3>6. 终止分类与原问题映射</h3>
    <ul>
      <li><b>最优</b>：第二阶段符号条件耗尽；解向量代回每条原始约束（按原始方向，含反转前方向）做精确核对，并重算 c·x=z。</li>
      <li><b>无界</b>：改善列无正系数；输出射线 x(t)=x⁰+t·d、目标变化率，并把 x(t) 逐条代回原始约束验证对 t≥0 成立。</li>
      <li><b>不可行</b>：输出 λ 组合矛盾方程与每个松弛/剩余到原约束的非负映射。</li>
    </ul>
    <h3>7. 测试</h3>
    <pre>npm test                 # node --test test/：30 个测试
node tools/check-materials.mjs
npm run serve             # http://127.0.0.1:8080</pre>
    <p class="muted">测试覆盖：分数运算、解析、负右端反转、列顺序与规模限制；8 个教学案例的自动路径；<b>每张历史表</b>的基列单位化/右端非负/来源组合恒等式/枢轴边重算/w=Σ人工值；最优解与射线、证书的原问题映射；手动非法枢轴拒绝、回退与并列分叉。</p>`;
}

// ---------------------------------------------------------------- 启动

initSelectors();
renderCaseChips();
renderForm();
renderMaterials();
renderConventions();
buildSession(); // 默认载入 phase1_ge，打开页面即有一张可操作的第一阶段表
