/*!
 * 课堂合成反应练习台 —— 页面交互层（原生 JavaScript，无框架、无依赖）
 * 所有领域计算来自 window.ChemCore（js/chem-core.js）。
 */
(function () {
  'use strict';
  const C = window.ChemCore;
  if (!C) { console.error('ChemCore 未加载：请先引入 js/chem-core.js'); return; }

  const $ = sel => document.querySelector(sel);
  const $$ = sel => Array.from(document.querySelectorAll(sel));
  const QZERO = C.Q.ZERO;

  const state = {
    example: null,          // 当前内置示例对象
    balance: null,          // 最近一次配平结果
    constraints: [],       // 当前生效的约束（索引对齐 balance.species）
    lastInputs: [],         // 最近一次收集的行（含 DOM 引用，供交换分组）
    plan: null,
    sim: null,
    reactByUid: new Map(),
    exampleCursor: 0
  };

  /* ---------------- 通用小工具 ---------------- */

  function setMsg(el, text, kind) {
    if (!el) return;
    el.textContent = text || '';
    el.className = 'msg-line' + (kind ? ' ' + kind : '');
  }
  function chargeText(q) {
    if (q.isZero()) return '0';
    return (q.n < 0n ? '−' : '+') + q.abs().n.toString();
  }
  function countText(q) {
    if (!q) return '0';
    return q.d === 1n ? q.n.toString() : q.toDecimal(3);
  }
  function letter(i) { return String.fromCharCode(97 + i); }
  function formulaText(raw) { return String(raw); }

  function optionsHTML(species, selected) {
    return species.map((s, i) =>
      `<option value="${i}"${i === selected ? ' selected' : ''}>${i + 1}. ${C.escapeHTML(formulaText(s.raw))}（${s.side === 'react' ? '反应物' : '生成物'}）</option>`
    ).join('');
  }

  /* ---------------- 示例按钮 ---------------- */

  function renderExamples() {
    const grid = $('#exampleGrid');
    grid.innerHTML = C.EXAMPLES.map(ex => `
      <button type="button" class="example-card" data-example="${ex.id}">
        <span class="example-badge">${C.escapeHTML(ex.badge)}</span>
        <strong>${C.escapeHTML(ex.title)}</strong>
        <span class="example-brief">${C.escapeHTML(ex.brief)}</span>
      </button>`).join('') + `
      <button type="button" class="example-card example-blank" data-example="__blank">
        <span class="example-badge">自定义</span>
        <strong>空白反应台</strong>
        <span class="example-brief">清空示例，自行录入反应物与生成物并配平。</span>
      </button>`;
  }

  function markExampleActive(id) {
    $$('.example-card').forEach(b => b.classList.toggle('active', b.dataset.example === id));
  }

  /* ---------------- 物种行 ---------------- */

  let rowSeq = 0;
  function addRow(side, raw) {
    const container = side === 'react' ? $('#reactRows') : $('#prodRows');
    const el = document.createElement('div');
    el.className = 'formula-row';
    el.dataset.side = side;
    el.innerHTML = `
      <input class="formula-input" type="text" autocomplete="off" spellcheck="false"
        placeholder="化学式：Ca(OH)2 / SO4^2- / CuSO4·5H2O"
        value="${C.escapeHTML(raw || '')}" aria-label="${side === 'react' ? '反应物化学式' : '生成物化学式'}">
      <button type="button" class="row-remove" title="删除该物种" aria-label="删除该物种">✕</button>
      <div class="parse-preview"></div>`;
    container.appendChild(el);
    const input = el.querySelector('.formula-input');
    input.addEventListener('input', () => { updateRowPreview(el); invalidateResults(); });
    input.addEventListener('keydown', e => { if (e.key === 'Enter') { e.preventDefault(); onBalanceClick(); } });
    el.querySelector('.row-remove').addEventListener('click', () => {
      el.remove();
      invalidateResults();
    });
    updateRowPreview(el);
    return el;
  }

  function updateRowPreview(rowEl) {
    const preview = rowEl.querySelector('.parse-preview');
    const raw = rowEl.querySelector('.formula-input').value.trim();
    if (!raw) { preview.innerHTML = ''; return; }
    try {
      const p = C.parseFormula(raw);
      const chips = p.elements.map(el =>
        `<span class="chip">${C.escapeHTML(el)}${countText(p.counts[el]) !== '1' ? '<sub>' + C.escapeHTML(countText(p.counts[el])) + '</sub>' : ''}</span>`
      ).join('');
      const charge = p.charge.isZero()
        ? '<span class="charge-badge charge-zero">中性</span>'
        : `<span class="charge-badge charge-ion">电荷 ${C.escapeHTML(chargeText(p.charge))}</span>`;
      const unknown = p.unknown.length
        ? `<span class="parse-error">未内置原子量：${C.escapeHTML(p.unknown.join(', '))}（仍可配平，但质量换算不可用）</span>`
        : '';
      preview.innerHTML = chips + charge + unknown;
    } catch (e) {
      preview.innerHTML = `<span class="parse-error">${C.escapeHTML(e.message)}</span>`;
    }
  }

  function clearRows() {
    $('#reactRows').innerHTML = '';
    $('#prodRows').innerHTML = '';
  }

  /** 行内容被修改后，旧配平/模拟结果失效 */
  function invalidateResults() {
    state.example = null;
    state.constraints = [];
    state.balance = null;
    state.plan = null;
    state.sim = null;
    markExampleActive(null);
    $('#balancePanel').classList.add('hidden');
    $('#labPanel').classList.add('hidden');
    setMsg($('#builderMsg'), '', '');
  }

  function collectInputs() {
    const out = [];
    for (const side of ['react', 'prod']) {
      const container = side === 'react' ? $('#reactRows') : $('#prodRows');
      container.querySelectorAll('.formula-row').forEach(rowEl => {
        const raw = rowEl.querySelector('.formula-input').value.trim();
        if (raw) out.push({ side, raw, el: rowEl });
      });
    }
    return out;
  }

  /* ---------------- 配平求解与结果渲染 ---------------- */

  function solveFromRows(constraints) {
    const inputs = collectInputs();
    const reactCount = inputs.filter(i => i.side === 'react').length;
    const prodCount = inputs.filter(i => i.side === 'prod').length;
    if (reactCount === 0 || prodCount === 0) {
      throw new Error('反应物与生成物两侧都至少需要一个化学式');
    }
    state.lastInputs = inputs;
    state.constraints = constraints || [];
    const res = C.solveBalance(inputs.map(i => ({ side: i.side, raw: i.raw })), state.constraints);
    state.balance = res;
    renderBalance(res);
    if (res.status === C.STATUS.BALANCED) {
      activatePlan(res);
    } else {
      state.plan = null; state.sim = null;
      $('#labPanel').classList.add('hidden');
    }
    return res;
  }

  function onBalanceClick() {
    try {
      state.constraints = [];
      const res = solveFromRows([]);
      setMsg($('#builderMsg'),
        res.status === C.STATUS.BALANCED ? '配平完成，见下方系数与守恒表。' : '配平未得到唯一正向系数，请按下方提示处理。',
        res.status === C.STATUS.BALANCED ? 'ok' : 'err');
      $('#balancePanel').scrollIntoView({ behavior: 'smooth', block: 'start' });
    } catch (e) {
      setMsg($('#builderMsg'), e.message, 'err');
    }
  }

  function statusBannerHTML(res) {
    const S = C.STATUS;
    if (res.status === S.PARSE_ERROR) {
      const items = res.errors.map(e =>
        `<li>【${e.side === 'react' ? '反应物' : '生成物'}｜${C.escapeHTML(e.raw)}】${C.escapeHTML(e.message)}</li>`).join('');
      return `<div class="status-banner status-danger"><h3>⚠ 化学式解析失败</h3><ul>${items}</ul><p>请修正标红的输入行后重新配平。</p></div>`;
    }
    if (res.status === S.BALANCED) {
      const via = state.constraints.length ? '（已应用补充约束）' : '';
      return `<div class="status-banner status-ok"><h3>✓ 配平成功${via}</h3>
        <p>元素与电荷同时守恒，系数已化为<b>最小正整数</b>（最大公约数为 1），可用于试剂计量。</p></div>`;
    }
    if (res.status === S.AMBIGUOUS) {
      const need = Math.max(0, res.nullity - 1);
      return `<div class="status-banner status-warn"><h3>⚠ 存在 ${res.nullity} 个独立守恒解（解空间维数 ${res.nullity}）</h3>
        <p>当前物种集合下，系数可以有多种独立配比，<b>不能随便选一个</b>。
        要确定唯一的最简整数方程，通常还需补充 <b>${need}</b> 个独立的配比约束（或等效的固定系数约束）；
        也可以增加/删除物种或补充产物比例等实验/题目信息。</p>
        ${res.constraintMessage ? `<p>${C.escapeHTML(res.constraintMessage)}</p>` : ''}</div>`;
    }
    if (res.status === S.DIRECTION_CONFLICT) {
      return `<div class="status-banner status-danger"><h3>✕ 无法按当前左右方向全部取正系数</h3>
        <p>唯一守恒关系的带符号系数中出现了负数：这些物种在该关系里实际位于另一侧。详见下方分组解释。</p></div>`;
    }
    if (res.status === S.UNUSED) {
      return `<div class="status-banner status-warn"><h3>⚠ 存在不参与守恒关系的物种（系数为 0）</h3>
        <p>唯一关系成立，但有物种在该反应中系数为 0，属于多余录入；可移除后再配平。</p></div>`;
    }
    if (res.status === S.NO_SOLUTION) {
      return `<div class="status-banner status-danger"><h3>✕ 不存在非零守恒系数</h3>
        <p>这些物种之间无法同时满足元素与电荷守恒。请检查化学式、电荷写法以及左右侧分组是否正确。</p></div>`;
    }
    if (res.status === S.CONSTRAINT_CONFLICT) {
      return `<div class="status-banner status-danger"><h3>✕ 约束与守恒方程组矛盾</h3><p>${C.escapeHTML(res.constraintMessage || '约束无解')}</p></div>`;
    }
    if (res.status === S.OVER_CONSTRAINED) {
      return `<div class="status-banner status-danger"><h3>✕ 约束过强</h3><p>${C.escapeHTML(res.constraintMessage || '约束后只剩零解')}</p></div>`;
    }
    return '';
  }

  function equationHTML(res) {
    const terms = indices => indices.map(i => {
      const c = res.coeffInts[i];
      return `<span class="eq-term"><span class="eq-coef">${c === 1 ? '' : c}</span>` +
        `<span class="eq-formula">${C.renderFormulaHTML(res.species[i].raw)}</span></span>`;
    });
    const reactIdx = res.species.map((s, i) => s.side === 'react' ? i : -1).filter(i => i >= 0);
    const prodIdx = res.species.map((s, i) => s.side === 'prod' ? i : -1).filter(i => i >= 0);
    const chips = state.constraints.length
      ? `<div class="constraint-chips">${state.constraints.map(describeConstraint).map(d => `<span class="constraint-chip">约束：${C.escapeHTML(d)}</span>`).join('')}</div>`
      : '';
    return `<div class="equation">
        ${terms(reactIdx).join('<span class="eq-plus">+</span>')}
        <span class="eq-arrow" title="课堂虚拟反应方向">→</span>
        ${terms(prodIdx).join('<span class="eq-plus">+</span>')}
      </div>
      <div class="eq-meta">有理数高斯消元：矩阵秩 ${res.rank}，零空间维数 ${res.nullity}；系数取最小正整数</div>
      ${chips}`;
  }

  function describeConstraint(c) {
    const sp = i => state.balance ? state.balance.species[i] : null;
    if (c.type === 'ratio') {
      const a = sp(c.i), b = sp(c.j);
      return `${a ? a.raw : c.i} : ${b ? b.raw : c.j} = ${c.ra} : ${c.rb}`;
    }
    const s = sp(c.i);
    return `${s ? s.raw : c.i} 系数固定为 ${c.value}`;
  }

  function systemHTML(res) {
    if (!res.species.length || !res.A.length) return '';
    const letters = res.species.map((_, i) => letter(i));
    const eqs = res.rowKeys.map((k, r) => {
      const parts = [];
      res.A[r].forEach((q, i) => {
        if (q.isZero()) return;
        const abs = q.abs();
        const coef = abs.d === 1n ? abs.n.toString() : abs.toDecimal(4);
        const sign = q.isNegative() ? '-' : (parts.length ? '+' : '');
        const coefTxt = coef === '1' ? '' : coef;
        parts.push(`<span class="eq-token">${sign}${coefTxt}${letters[i]}</span>`);
      });
      const name = k === C.CHARGE_KEY ? '电荷' : (C.ELEMENT_NAMES[k] ? `${C.ELEMENT_NAMES[k]}·${k}` : k);
      return `<div class="eq-line"><span class="row-name">${name}：</span>${parts.join(' ')} = 0</div>`;
    }).join('');
    const legend = res.species.map((s, i) =>
      `<span class="legend-item"><i>${letters[i]}</i>${C.renderFormulaHTML(s.raw)}<em class="side-mini ${s.side}">${s.side === 'react' ? '反应物' : '生成物'}</em></span>`
    ).join('');
    return `<div class="system-title">建立的守恒方程（列已按左右方向带符号：反应物取正、生成物取负）</div>${eqs}
      <div class="legend">${legend}</div>`;
  }

  function matrixTableHTML(res) {
    if (!res.species.length) return '';
    const head = `<tr><th>守恒项</th>${res.species.map((s, i) =>
      `<th class="sp-col ${s.side}"><span class="sp-letter">${letter(i)}</span>
        <div class="sp-formula">${C.renderFormulaHTML(s.raw)}</div>
        <span class="sp-side">${s.side === 'react' ? '反应物' : '生成物'}</span></th>`).join('')}</tr>`;
    const body = res.rowKeys.map(k => {
      const label = k === C.CHARGE_KEY ? '电荷 q' : (C.ELEMENT_NAMES[k] ? `${C.ELEMENT_NAMES[k]}（${k}）` : k);
      const cells = res.species.map(s => {
        if (k === C.CHARGE_KEY) {
          const q = s.parsed.charge;
          return `<td class="num ${q.isNegative() ? 'neg' : q.isPositive() ? 'pos' : ''}">${q.isZero() ? '0' : C.escapeHTML(chargeText(q))}</td>`;
        }
        const q = s.parsed.counts[k];
        return `<td class="num">${q ? C.escapeHTML(countText(q)) : '0'}</td>`;
      }).join('');
      return `<tr><th class="row-label">${label}</th>${cells}</tr>`;
    }).join('');
    return `<table class="data-table matrix-table"><thead>${head}</thead><tbody>${body}</tbody></table>`;
  }

  function balanceCheckTableHTML(res) {
    const rows = res.rowKeys.map(k => {
      let left = QZERO, right = QZERO;
      res.species.forEach((s, i) => {
        const v = k === C.CHARGE_KEY ? s.parsed.charge : (s.parsed.counts[k] || QZERO);
        const term = v.mul(res.coeffs[i]);
        if (s.side === 'react') left = left.add(term); else right = right.add(term);
      });
      const diff = left.sub(right);
      const label = k === C.CHARGE_KEY ? '电荷' : (C.ELEMENT_NAMES[k] ? `${C.ELEMENT_NAMES[k]}（${k}）` : k);
      return `<tr>
        <th class="row-label">${label}</th>
        <td class="num" title="${left}">${C.formatQ(left, 8)}</td>
        <td class="num" title="${right}">${C.formatQ(right, 8)}</td>
        <td class="num ${diff.isZero() ? 'diff-zero' : 'diff-bad'}" title="${diff}">${C.formatQ(diff, 8)}</td>
        <td>${diff.isZero() ? '<span class="check-ok">✓</span>' : '<span class="check-bad">✗</span>'}</td>
      </tr>`;
    }).join('');
    return `<table class="data-table"><thead><tr>
      <th>守恒项</th><th>反应物侧 Σ 系数×计数</th><th>生成物侧 Σ 系数×计数</th><th>差值</th><th>核对</th>
      </tr></thead><tbody>${rows}</tbody></table>
      <div class="table-caption">差值以 BigInt 有理数精确计算并约分；悬停数值可见精确分数。</div>`;
  }

  function basisTableHTML(res) {
    const head = `<tr><th>独立基解</th>${res.species.map((s, i) =>
      `<th class="sp-col ${s.side}"><span class="sp-letter">${letter(i)}</span><div class="sp-formula">${C.renderFormulaHTML(s.raw)}</div></th>`).join('')}</tr>`;
    const body = res.basis.map((b, bi) => `<tr>
      <th class="row-label">基解 ${bi + 1}</th>
      ${b.map(v => `<td class="num ${v < 0 ? 'neg' : v === 0 ? 'zero' : ''}">${v}</td>`).join('')}
    </tr>`).join('');
    return `<div class="basis-wrap table-wrap"><table class="data-table basis-table"><thead>${head}</thead><tbody>${body}</tbody></table>
      <div class="table-caption">基解已分别整数化；0 表示该边界配比不包含此物种。任意守恒配比都是这些基解的有理线性组合。</div></div>`;
  }

  function constraintPanelHTML(res) {
    const S = C.STATUS;
    if (res.status !== S.AMBIGUOUS && state.constraints.length === 0) return '';

    const activeList = state.constraints.length ? `
      <ul class="constraint-list">
        ${state.constraints.map((c, i) => `
          <li><span class="c-desc">${C.escapeHTML(describeConstraint(c))}</span>
          <button type="button" class="btn btn-danger-ghost btn-mini" data-constraint-remove="${i}">移除</button></li>`).join('')}
      </ul>` : '';

    if (res.status === S.BALANCED) {
      return `<div class="constraint-box" style="border-color:#86efac;background:var(--ok-tint)">
        <h3 style="color:#14532d">已用补充约束确定唯一配比</h3>${activeList}
        <div class="constraint-actions">
          <button type="button" class="btn btn-ghost btn-sm" data-constraint-action="clear">清除全部约束，回到多解状态</button>
        </div></div>`;
    }

    const quick = state.example && state.example.suggestedConstraint
      ? (() => {
          const sc = state.example.suggestedConstraint;
          const i = res.species.findIndex(s => s.raw === sc.a);
          const j = res.species.findIndex(s => s.raw === sc.b);
          if (i < 0 || j < 0) return '';
          const label = `${sc.a} : ${sc.b} = ${sc.ra} : ${sc.rb}`;
          return `<div class="constraint-actions" style="margin-top:0"><button type="button" class="btn btn-accent btn-sm quick-chip" data-quick-constraint="1">采用示例建议约束（${C.escapeHTML(label)}）</button></div>`;
        })()
      : '';

    return `<div class="constraint-box">
      <h3>补充约束，把多个独立解收敛为一个方程</h3>
      <p>每增加一个<b>独立</b>的配比/固定系数约束，解空间减少一维；约束不足时仍会显示剩余基解，不会替你选择。</p>
      ${basisTableHTML(res)}
      ${quick}
      <div class="constraint-form" style="margin-top:12px">
        <div class="cf-field"><label for="cKind">约束类型</label>
          <select id="cKind">
            <option value="ratio">配比约束：两物种系数比</option>
            <option value="fixed">固定系数：指定某物种</option>
          </select></div>
        <div id="cRatioBox" style="display:flex;gap:10px;align-items:flex-end;flex-wrap:wrap">
          <div class="cf-field"><label>物种 A</label><select id="cI">${optionsHTML(res.species, 0)}</select></div>
          <span class="cf-ratio-colon">:</span>
          <div class="cf-field"><label>物种 B</label><select id="cJ">${optionsHTML(res.species, Math.min(1, res.species.length - 1))}</select></div>
          <div class="cf-field"><label>比例 A</label><input id="cRa" type="number" min="1" step="1" value="1"></div>
          <span class="cf-ratio-colon">:</span>
          <div class="cf-field"><label>比例 B</label><input id="cRb" type="number" min="1" step="1" value="1"></div>
        </div>
        <div id="cFixedBox" class="hidden" style="gap:10px;align-items:flex-end;flex-wrap:wrap">
          <div class="cf-field"><label>物种</label><select id="cFi">${optionsHTML(res.species, 0)}</select></div>
          <div class="cf-field"><label>系数值（正整数）</label><input id="cFv" type="number" min="1" step="1" value="1"></div>
        </div>
        <button type="button" class="btn btn-accent btn-sm" data-constraint-action="add">＋ 添加约束</button>
      </div>
      <div class="constraint-actions">
        <button type="button" class="btn btn-primary btn-sm" data-constraint-action="apply">应用全部约束并配平</button>
        <button type="button" class="btn btn-ghost btn-sm" data-constraint-action="clear">清除全部约束</button>
      </div>
      ${activeList}
    </div>`;
  }

  function signedTableHTML(res) {
    const head = `<tr><th>当前分组下的物种</th>${res.species.map((s, i) =>
      `<th class="sp-col ${s.side}"><span class="sp-letter">${letter(i)}</span><div class="sp-formula">${C.renderFormulaHTML(s.raw)}</div><span class="sp-side">${s.side === 'react' ? '反应物' : '生成物'}</span></th>`).join('')}</tr>`;
    const row = `<tr><th class="row-label">带符号最小整数系数</th>${res.signedInts.map((v, i) =>
      `<td class="num ${v < 0 ? 'neg' : v > 0 ? 'pos' : 'zero'}">${v}</td>`).join('')}</tr>`;
    return `<div class="table-wrap signed-table"><table class="data-table"><thead>${head}</thead><tbody>${row}</tbody></table></div>`;
  }

  function conflictPanelHTML(res) {
    const S = C.STATUS;
    if (res.status === S.DIRECTION_CONFLICT) {
      const negNames = res.negative.map(i =>
        `<li><b>${C.renderFormulaHTML(res.species[i].raw)}</b>（当前录入为${res.species[i].side === 'react' ? '反应物' : '生成物'}）→ 系数为 <b class="check-bad">${res.signedInts[i]}</b>，守恒关系要求它位于${res.species[i].side === 'react' ? '生成物' : '反应物'}侧。</li>`).join('');
      return `<div class="conflict-box">
        <h3>哪一组物种无法组成该方向反应？</h3>
        <p>在“${res.species.filter(s => s.side === 'react').map(s => s.raw).join(' + ')} → ${res.species.filter(s => s.side === 'prod').map(s => s.raw).join(' + ')}”这一录入方向下，唯一守恒关系要求的系数如下（列的正负已按当前左右分组解释）：</p>
        ${signedTableHTML(res)}
        <ul>${negNames}</ul>
        <p>因此，<b>负系数物种所在的那一组</b>不能按当前方向与其余物种共存；把这些物种交换到另一侧后，即可得到全正的最简整数方程（等价于按守恒关系调整反应方向/分组）。这只是数学分组修正，不代表任何现实实验结论。</p>
        <div class="conflict-actions">
          <button type="button" class="btn btn-primary" data-conflict-action="reorient">按建议交换分组并重新配平</button>
        </div></div>`;
    }
    if (res.status === S.UNUSED) {
      const zeroNames = res.zero.map(i => `<li><b>${C.escapeHTML(res.species[i].raw)}</b> 在唯一关系中系数为 0，不参与该反应。</li>`).join('');
      return `<div class="conflict-box" style="border-color:#fde68a;background:var(--amber-tint)">
        <h3 style="color:#713f12">存在多余物种</h3>${signedTableHTML(res)}<ul>${zeroNames}</ul>
        <div class="conflict-actions">
          <button type="button" class="btn btn-primary" data-conflict-action="remove-unused">移除系数为 0 的物种并重新配平</button>
        </div></div>`;
    }
    return '';
  }

  function renderBalance(res) {
    $('#balancePanel').classList.remove('hidden');
    $('#balanceStatus').innerHTML = statusBannerHTML(res);
    $('#equationView').innerHTML = res.status === C.STATUS.BALANCED ? equationHTML(res) : '';
    $('#systemView').innerHTML = systemHTML(res);
    $('#matrixView').innerHTML = matrixTableHTML(res);
    $('#balanceTableView').innerHTML = res.status === C.STATUS.BALANCED
      ? balanceCheckTableHTML(res)
      : '<div class="table-caption">得到唯一的全正最小整数系数后，这里会生成按系数加权的守恒核对表。</div>';
    $('#constraintPanel').innerHTML = constraintPanelHTML(res);
    $('#conflictPanel').innerHTML = conflictPanelHTML(res);
  }

  /* ---------------- 试剂卡 / 模拟 ---------------- */

  function renderCards(plan, presetInitial) {
    $('#cardsGrid').innerHTML = plan.reactants.map(r => {
      const preset = presetInitial && presetInitial[r.raw];
      const initAmount = preset ? preset.amount : '1';
      const initUnit = preset ? preset.unit : 'mol';
      const unitOpts = selected => C.UNIT_OPTIONS.map(u =>
        `<option value="${u.value}"${u.value === selected ? ' selected' : ''}>${u.label}</option>`).join('');
      const mText = r.molarMass
        ? `${C.formatQ(r.molarMass, 3)} g/mol`
        : '未知原子量（仅支持 mol 口径）';
      return `
      <article class="reagent-card" data-uid="${r.uid}">
        <header class="card-head">
          <div class="card-formula">${C.renderFormulaHTML(r.raw)}</div>
          <span class="coef-chip">配平系数 ×${r.coeffInt}</span>
        </header>
        <div class="card-meta">摩尔质量（课堂常用原子量，精确十进制）：<b>${C.escapeHTML(mText)}</b></div>
        <div class="card-field">
          <label>卡面起始量（可改数值与单位）</label>
          <div class="input-unit">
            <input class="init-value" type="number" step="any" min="0" value="${C.escapeHTML(String(initAmount))}" aria-label="${C.escapeHTML(r.raw)} 起始量">
            <select class="init-unit" aria-label="起始量单位">${unitOpts(initUnit)}</select>
          </div>
        </div>
        <div class="card-readout">
          <div class="readout-row"><span>当前剩余</span><b class="rem-mol">–</b></div>
          <div class="readout-row"><span>折合质量</span><b class="rem-g">–</b></div>
          <div class="readout-row"><span>累计已消耗</span><b class="cons-mol">–</b></div>
          <div class="limit-line"><span class="limit-badge">等待载入</span></div>
          <div class="stock-bar"><div class="stock-fill" style="width:0%"></div></div>
        </div>
        <div class="card-field add-field">
          <label>本批新增加料（只计本批新增）</label>
          <div class="input-unit">
            <input class="add-value" type="number" step="any" min="0" placeholder="0" aria-label="${C.escapeHTML(r.raw)} 本批加料量">
            <select class="add-unit" aria-label="加料单位">${unitOpts('mol')}</select>
          </div>
        </div>
      </article>`;
    }).join('');
  }

  function renderProducts(plan) {
    $('#productsView').innerHTML = plan.products.map(p => `
      <div class="product-card" data-uid="${p.uid}">
        <div class="product-formula"><span>${C.renderFormulaHTML(p.raw)}</span><span class="coef-chip">×${p.coeffInt}</span></div>
        <div class="product-amount"><b class="prod-mol">0</b> mol</div>
        <div class="product-mass"><span class="prod-g">–</span></div>
      </div>`).join('');
  }

  function cardByUid(uid) {
    return $(`#cardsGrid .reagent-card[data-uid="${uid}"]`);
  }

  function readCardQuantity(card, valueClass, unitClass, uid) {
    const r = state.reactByUid.get(uid);
    const text = card.querySelector('.' + valueClass).value.trim();
    const unit = card.querySelector('.' + unitClass).value;
    if (text === '') return QZERO;
    return C.quantityToMoles(text, unit, r.molarMass);
  }

  function loadInitialFromCards() {
    const amounts = {};
    $$('#cardsGrid .reagent-card').forEach(card => {
      amounts[card.dataset.uid] = readCardQuantity(card, 'init-value', 'init-unit', card.dataset.uid);
    });
    state.sim.loadInitial(amounts);
    state.exampleCursor = 0;
    refreshSimulation();
    prefillExampleBatch(0);
    setMsg($('#labMsg'), '已载入卡面起始量，并按配平系数完成首次反应；卡片显示当前剩余与限量标记。', 'ok');
  }

  function prefillExampleBatch(index) {
    const ex = state.example;
    if (!ex || !ex.batches || index >= ex.batches.length) return;
    const spec = ex.batches[index];
    $$('#cardsGrid .reagent-card').forEach(card => {
      const r = state.reactByUid.get(card.dataset.uid);
      const s = spec[r.raw];
      if (s) {
        card.querySelector('.add-value').value = s.amount;
        card.querySelector('.add-unit').value = s.unit;
      }
    });
    state.exampleCursor = index + 1;
  }

  function applyBatchFromCards() {
    const deltas = {};
    let any = false;
    $$('#cardsGrid .reagent-card').forEach(card => {
      const uid = card.dataset.uid;
      const q = readCardQuantity(card, 'add-value', 'add-unit', uid);
      if (q.isNegative()) throw new Error('加料量不能为负数');
      deltas[uid] = q;
      if (!q.isZero()) any = true;
    });
    if (!any) { setMsg($('#labMsg'), '请至少在一张试剂卡的“本批新增加料”中填写正数。', 'err'); return; }
    const batch = state.sim.addBatch(deltas);
    refreshSimulation();
    // 先清空本次加料框，避免上一批数值残留；示例流程再把下一批预填进去
    $$('#cardsGrid .add-value').forEach(i => { i.value = ''; });
    if (state.example && state.example.batches && state.exampleCursor < state.example.batches.length) {
      prefillExampleBatch(state.exampleCursor);
    }
    setMsg($('#labMsg'), batchSummary(batch), 'ok');
  }

  function undoLastBatch() {
    const batch = state.sim.undoLast();
    if (!batch) { setMsg($('#labMsg'), '没有可撤销的加料批次。', ''); return; }
    refreshSimulation();
    // 把被撤销批次的新增量按卡片当前单位回填，方便调整后重新加入
    $$('#cardsGrid .reagent-card').forEach(card => {
      const uid = card.dataset.uid;
      const d = batch.deltas[uid] || QZERO;
      const unitSel = card.querySelector('.add-unit');
      const valInput = card.querySelector('.add-value');
      const r = state.reactByUid.get(uid);
      try {
        const conv = C.molesToUnit(d, unitSel.value, r.molarMass);
        valInput.value = C.formatQ(conv, 8);
      } catch (e) { valInput.value = C.formatQ(d, 8); unitSel.value = 'mol'; }
    });
    setMsg($('#labMsg'), `已撤销第 ${batch.seq} 批加料：该批之前的剩余试剂与生成物已恢复（快照回滚）。`, 'ok');
  }

  function demoExampleBatches() {
    const ex = state.example;
    if (!ex || !ex.batches || !ex.batches.length) return;
    loadInitialFromCards(); // 以卡片当前起始量重置
    ex.batches.forEach(spec => {
      const deltas = {};
      for (const [raw, s] of Object.entries(spec)) {
        const r = state.plan.reactants.find(x => x.raw === raw);
        if (!r) throw new Error('示例物种不在配平计划中：' + raw);
        deltas[r.uid] = C.quantityToMoles(s.amount, s.unit, r.molarMass);
      }
      state.sim.addBatch(deltas);
    });
    state.exampleCursor = ex.batches.length;
    $$('#cardsGrid .add-value').forEach(i => { i.value = ''; });
    refreshSimulation();
    setMsg($('#labMsg'), `已按示例连续执行 ${ex.batches.length} 批加料（每批独立快照）；可点“撤销最近一次加料”逐批回退并核对守恒。`, 'ok');
  }

  function batchSummary(batch) {
    const adds = Object.entries(batch.deltas)
      .filter(([, q]) => !q.isZero())
      .map(([uid, q]) => {
        const r = state.reactByUid.get(uid);
        return `${r ? r.raw : uid} +${C.formatQ(q, 6)} mol`;
      }).join('，');
    const lim = batch.step.limiting.map(uid => {
      const r = state.reactByUid.get(uid);
      return r ? r.raw : uid;
    }).join('、');
    const xi = C.formatQ(batch.step.xi, 8);
    return `第 ${batch.seq} 批已反应（新增：${adds || '无'}）；反应进度 ξ=${xi}；本步限量试剂：${lim || '无'}`;
  }

  function refreshSimulation() {
    if (!state.sim) return;
    // 试剂卡
    $$('#cardsGrid .reagent-card').forEach(card => {
      const uid = card.dataset.uid;
      const r = state.reactByUid.get(uid);
      const rem = state.sim.remaining.get(uid) || QZERO;
      const supplied = state.sim.supplied.get(uid) || QZERO;
      const consumed = supplied.sub(rem);
      card.querySelector('.rem-mol').textContent = `${C.formatQ(rem, 8)} mol`;
      card.querySelector('.rem-g').textContent = r.molarMass
        ? `${C.formatQ(rem.mul(r.molarMass), 4)} g` : '无原子量';
      card.querySelector('.cons-mol').textContent = `${C.formatQ(consumed, 8)} mol`;
      const pct = supplied.isZero() ? 0 : Math.max(0, Math.min(100, rem.toNumber() / supplied.toNumber() * 100));
      card.querySelector('.stock-fill').style.width = pct.toFixed(2) + '%';
      const badge = card.querySelector('.limit-badge');
      const isLimiting = !!(state.sim.lastStep && state.sim.lastStep.limiting.includes(uid));
      card.classList.toggle('is-depleted', rem.isZero());
      card.classList.toggle('is-limiting', isLimiting);
      if (isLimiting) {
        badge.className = 'limit-badge limiting' + (rem.isZero() ? ' depleted' : '');
        badge.textContent = rem.isZero() ? '本步限量试剂 · 已耗尽' : '本步限量试剂';
      } else if (rem.isZero()) {
        badge.className = 'limit-badge depleted';
        badge.textContent = '已耗尽';
      } else {
        badge.className = 'limit-badge available';
        badge.textContent = '尚有剩余';
      }
    });
    // 生成物卡
    $$('#productsView .product-card').forEach(card => {
      const uid = card.dataset.uid;
      const p = state.plan.products.find(x => x.uid === uid);
      const amt = state.sim.productAmount.get(uid) || QZERO;
      card.querySelector('.prod-mol').textContent = C.formatQ(amt, 8);
      card.querySelector('.prod-g').textContent = p.molarMass
        ? `${C.formatQ(amt.mul(p.molarMass), 4)} g` : '无原子量';
    });
    // 批次记录
    const log = $('#batchLog');
    if (state.sim.batches.length === 0) {
      log.innerHTML = '<li class="batch-empty">尚未执行加料批次。</li>';
    } else {
      log.innerHTML = state.sim.batches
        .slice()
        .reverse()
        .map(b => {
          const adds = Object.entries(b.deltas)
            .filter(([, q]) => !q.isZero())
            .map(([uid, q]) => {
              const r = state.reactByUid.get(uid);
              return `<li>${C.renderFormulaHTML(r ? r.raw : uid)} <b>+${C.formatQ(q, 6)}</b> mol</li>`;
            }).join('');
          const lim = b.step.limiting.map(uid => {
            const r = state.reactByUid.get(uid);
            return C.escapeHTML(r ? r.raw : uid);
          }).join('、');
          const isLatest = b.seq === state.sim.batches[state.sim.batches.length - 1].seq;
          return `<li class="${isLatest ? 'latest' : ''}">
            <div class="batch-head"><span>第 ${b.seq} 批加料</span>
              ${isLatest ? `<button type="button" class="btn btn-warn btn-mini" data-log-undo="1">撤销此批</button>` : `<span class="batch-step">需先撤销后续批次</span>`}
            </div>
            <ul class="batch-adds">${adds}</ul>
            <div class="batch-step">ξ = ${C.formatQ(b.step.xi, 8)}；限量：${lim || '无'}</div>
          </li>`;
        }).join('');
    }
    $('#undoBtn').disabled = state.sim.batches.length === 0;
    // 守恒表
    $('#liveTableView').innerHTML = liveTableHTML(state.sim.conservationRows());
  }

  function liveTableHTML(rows) {
    const head = `<tr><th>守恒项</th><th>累计供应<br><small>起始 + 各批新增</small></th><th>当前库存<br><small>剩余反应物 + 生成物</small></th><th>差值</th><th>核对</th></tr>`;
    const body = rows.map(r => `<tr>
      <th class="row-label">${C.escapeHTML(r.label)} <span style="font-weight:400;color:var(--muted)">(${C.escapeHTML(r.unit)})</span></th>
      <td class="num" title="${r.supplied}">${C.formatQ(r.supplied, 8)}</td>
      <td class="num" title="${r.current}">${C.formatQ(r.current, 8)}</td>
      <td class="num ${r.ok ? 'diff-zero' : 'diff-bad'}" title="${r.diff}">${C.formatQ(r.diff, 8)}</td>
      <td>${r.ok ? '<span class="check-ok">✓ 精确守恒</span>' : '<span class="check-bad">✗ 不平衡</span>'}</td>
    </tr>`).join('');
    const allOk = rows.every(r => r.ok);
    return `<table class="data-table"><thead>${head}</thead><tbody>${body}</tbody></table>
      <div class="table-caption">${allOk
        ? '<b style="color:var(--ok)">全部维度（元素、电荷、总质量）差值均为 0：分批反应与撤销前后总量守恒。</b>'
        : '<b style="color:var(--danger)">存在非零差值，请检查输入与撤销逻辑。</b>'} 悬停数值可看精确分数。</div>`;
  }

  function activatePlan(res) {
    state.plan = C.makePlan(res);
    state.reactByUid = new Map(state.plan.reactants.map(r => [r.uid, r]));
    state.sim = new C.ReactionSim(state.plan);
    $('#labPanel').classList.remove('hidden');
    const presetInitial = state.example && state.example.initial ? state.example.initial : null;
    renderCards(state.plan, presetInitial);
    renderProducts(state.plan);
    $('#batchLog').innerHTML = '<li class="batch-empty">正在载入起始量…</li>';
    $('#liveTableView').innerHTML = '';
    $('#undoBtn').disabled = true;
    $('#demoBatchesBtn').classList.toggle('hidden', !(state.example && state.example.batches && state.example.batches.length));
    try {
      loadInitialFromCards();
    } catch (e) {
      setMsg($('#labMsg'), '起始量载入失败：' + e.message, 'err');
    }
  }

  /* ---------------- 示例加载 / 建议调整 ---------------- */

  function loadExample(id, opts) {
    const wantScroll = !opts || opts.scroll !== false;
    if (id === '__blank') {
      state.example = null; state.constraints = []; state.balance = null; state.plan = null; state.sim = null;
      clearRows();
      addRow('react', 'H2'); addRow('react', 'O2');
      addRow('prod', 'H2O');
      markExampleActive(null);
      $('#balancePanel').classList.add('hidden');
      $('#labPanel').classList.add('hidden');
      setMsg($('#builderMsg'), '已清空为基础样例，可直接修改化学式后配平。', '');
      return;
    }
    const ex = C.EXAMPLES.find(e => e.id === id);
    if (!ex) return;
    state.example = ex;
    state.constraints = [];
    clearRows();
    ex.reactants.forEach(raw => addRow('react', raw));
    ex.products.forEach(raw => addRow('prod', raw));
    markExampleActive(id);
    try {
      const res = solveFromRows([]);
      setMsg($('#builderMsg'),
        res.status === C.STATUS.BALANCED ? `示例已载入并配平：${ex.title}` : '示例已载入，请按③的提示处理多解/方向问题。',
        res.status === C.STATUS.BALANCED ? 'ok' : 'err');
      if (wantScroll) $('#balancePanel').scrollIntoView({ behavior: 'smooth', block: 'start' });
    } catch (e) {
      setMsg($('#builderMsg'), e.message, 'err');
    }
  }

  function reorientBySuggestion() {
    const res = state.balance;
    if (!res) return;
    const moves = res.negative.slice();
    moves.forEach(i => {
      const inp = state.lastInputs[i];
      if (!inp || !inp.el) return;
      const target = inp.side === 'react' ? $('#prodRows') : $('#reactRows');
      inp.el.dataset.side = inp.side === 'react' ? 'prod' : 'react';
      target.appendChild(inp.el);
    });
    state.constraints = [];
    solveFromRows([]);
  }

  function removeUnusedSpecies() {
    const res = state.balance;
    if (!res) return;
    res.zero.slice().sort((a, b) => b - a).forEach(i => {
      const inp = state.lastInputs[i];
      if (inp && inp.el) inp.el.remove();
    });
    state.constraints = [];
    solveFromRows([]);
  }

  /* ---------------- 约束面板事件 ---------------- */

  function readDraftConstraint() {
    const kind = $('#cKind').value;
    if (kind === 'ratio') {
      const i = parseInt($('#cI').value, 10);
      const j = parseInt($('#cJ').value, 10);
      const ra = parseInt($('#cRa').value, 10);
      const rb = parseInt($('#cRb').value, 10);
      if (i === j) throw new Error('配比约束的两个物种不能相同');
      if (!Number.isInteger(ra) || !Number.isInteger(rb) || ra <= 0 || rb <= 0) {
        throw new Error('配比的两个数必须是正整数');
      }
      return { type: 'ratio', i, j, ra, rb };
    }
    const i = parseInt($('#cFi').value, 10);
    const value = $('#cFv').value.trim();
    const v = parseInt(value, 10);
    if (!Number.isInteger(v) || v <= 0) throw new Error('固定系数必须是正整数');
    return { type: 'fixed', i, value: String(v) };
  }

  function wireConstraintPanel() {
    const panel = $('#constraintPanel');
    panel.addEventListener('change', e => {
      if (e.target.id === 'cKind') {
        const fixed = e.target.value === 'fixed';
        $('#cRatioBox').classList.toggle('hidden', fixed);
        $('#cFixedBox').classList.toggle('hidden', !fixed);
      }
    });
    panel.addEventListener('click', e => {
      const quick = e.target.closest('[data-quick-constraint]');
      if (quick) {
        const sc = state.example && state.example.suggestedConstraint;
        if (!sc || !state.balance) return;
        const i = state.balance.species.findIndex(s => s.raw === sc.a);
        const j = state.balance.species.findIndex(s => s.raw === sc.b);
        if (i < 0 || j < 0) return;
        state.constraints = [{ type: 'ratio', i, j, ra: sc.ra, rb: sc.rb }];
        solveFromRows(state.constraints);
        return;
      }
      const rem = e.target.closest('[data-constraint-remove]');
      if (rem) {
        const idx = parseInt(rem.getAttribute('data-constraint-remove'), 10);
        state.constraints.splice(idx, 1);
        solveFromRows(state.constraints);
        return;
      }
      const actionBtn = e.target.closest('[data-constraint-action]');
      if (!actionBtn) return;
      const action = actionBtn.getAttribute('data-constraint-action');
      if (action === 'add') {
        try {
          state.constraints.push(readDraftConstraint());
          renderBalance(state.balance); // 仅刷新约束列表/表单
        } catch (err) { alert(err.message); }
      } else if (action === 'apply') {
        try { solveFromRows(state.constraints); }
        catch (err) { alert(err.message); }
      } else if (action === 'clear') {
        state.constraints = [];
        solveFromRows([]);
      }
    });
  }

  /* ---------------- 初始化与全局事件 ---------------- */

  function init() {
    renderExamples();
    wireConstraintPanel();

    $('#exampleGrid').addEventListener('click', e => {
      const btn = e.target.closest('[data-example]');
      if (btn) loadExample(btn.dataset.example);
    });

    document.addEventListener('click', e => {
      const addBtn = e.target.closest('[data-add]');
      if (addBtn) {
        addRow(addBtn.getAttribute('data-add'), '');
      }
    });

    $('#balanceBtn').addEventListener('click', onBalanceClick);
    $('#loadInitialBtn').addEventListener('click', () => {
      try { loadInitialFromCards(); } catch (e) { setMsg($('#labMsg'), '载入失败：' + e.message, 'err'); }
    });
    $('#addBatchBtn').addEventListener('click', () => {
      try { applyBatchFromCards(); } catch (e) { setMsg($('#labMsg'), '加料失败：' + e.message, 'err'); }
    });
    $('#undoBtn').addEventListener('click', () => {
      try { undoLastBatch(); } catch (e) { setMsg($('#labMsg'), '撤销失败：' + e.message, 'err'); }
    });
    $('#demoBatchesBtn').addEventListener('click', () => {
      try { demoExampleBatches(); } catch (e) { setMsg($('#labMsg'), '示例演示失败：' + e.message, 'err'); }
    });
    $('#conflictPanel').addEventListener('click', e => {
      const btn = e.target.closest('[data-conflict-action]');
      if (!btn) return;
      const action = btn.getAttribute('data-conflict-action');
      try {
        if (action === 'reorient') reorientBySuggestion();
        if (action === 'remove-unused') removeUnusedSpecies();
      } catch (err) { alert(err.message); }
    });
    $('#batchLog').addEventListener('click', e => {
      if (e.target.closest('[data-log-undo]')) {
        try { undoLastBatch(); } catch (err) { setMsg($('#labMsg'), '撤销失败：' + err.message, 'err'); }
      }
    });

    // 首屏直接载入水合物示例，立即展示完整联动效果（不滚动、不打断首屏）
    loadExample('hydrate', { scroll: false });
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();
})();
