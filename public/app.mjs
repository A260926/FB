/* LDPC workbench browser client: vanilla JS + SVG, no frameworks.
 *
 * The page imports the very same decoder module the server uses
 * (/src/core.mjs).  Every view is derived from that single stored trace;
 * there is no second animation simulation.
 */
const core = await import('/src/core.mjs');
const presets = await import('/presets.mjs');

const el = (id) => document.getElementById(id);
const deep = (v) => JSON.parse(JSON.stringify(v));
const fmt = (v) => {
  if (v === null || v === undefined) return '—';
  const n = Math.round(v * 1000) / 1000;
  return String(n);
};

const S = {
  H: [],
  llr: [],
  alpha: 1,
  clip: 20,
  maxIterations: 10,
  schedule: 'flooding',
  fixedBits: {},
  inputFingerprint: '',
  run: null,
  runInput: null,
  cursor: { iteration: 0, row: -1 },
  selected: null,
  versions: [],
  errorText: '',
};

// ---------------------------------------------------------------- input model
function inputOf() {
  return {
    H: S.H.map((r) => r.slice()),
    llr: S.llr.slice(),
    alpha: Number(S.alpha),
    clip: Number(S.clip),
    maxIterations: Number(S.maxIterations),
    schedule: S.schedule,
    fixedBits: { ...S.fixedBits },
  };
}

// Any edit to the current input drops the previous run.  This is the guard
// that stops an old trace from being painted over a newer matrix.  The
// signature comes from the shared core module, not a UI-local copy.
function inputSignature() {
  return core.inputSignature(inputOf());
}

function invalidateRun() {
  S.run = null;
  S.runInput = null;
  S.cursor = { iteration: 0, row: -1 };
  S.selected = null;
  S.errorText = '';
  renderAll();
}

function markEdited() {
  const current = inputSignature();
  if (current === S.inputFingerprint) return;
  S.inputFingerprint = current;
  invalidateRun();
}

function isFrozen() {
  return S.run !== null && S.runInput !== null && inputSignature() !== S.inputFingerprint;
}

// ------------------------------------------------------------- matrix editing
function setShape(rows, cols) {
  const newH = [];
  for (let i = 0; i < rows; i += 1) {
    const row = [];
    for (let j = 0; j < cols; j += 1) row.push(S.H[i] && S.H[i][j] ? 1 : 0);
    newH.push(row);
  }
  S.H = newH;
  const newLlr = [];
  for (let j = 0; j < cols; j += 1) newLlr.push(j < S.llr.length ? S.llr[j] : 1);
  S.llr = newLlr;
  for (const key of Object.keys(S.fixedBits)) {
    if (Number(key) >= cols) delete S.fixedBits[key];
  }
  markEdited();
  syncInputs();
  renderAll();
}

function toggleCell(r, c) {
  S.H[r][c] = S.H[r][c] ? 0 : 1;
  markEdited();
  drawGrid();
  renderGraph();
}

function setLlr(c, raw) {
  const num = Number(raw);
  // Never commit NaN/Infinity into the model; the decoder would reject it.
  if (!Number.isFinite(num)) {
    setError(`c${c} 的 LLR 必须是有限数`);
    drawLlr();
    return;
  }
  setError('');
  S.llr[c] = num;
  markEdited();
  drawLlr();
}

// ------------------------------------------------------------------- decoding
function runDecode() {
  const input = inputOf();
  const fp = inputSignature();
  const result = core.decodeLDPC(input);
  S.runInput = deep(input);
  S.inputFingerprint = fp;
  S.run = result;
  S.cursor = { iteration: 0, row: -1 };
  S.errorText = result.status === 'invalid' || result.status === 'inconsistent' ? result.errors.join('\n') : '';
  renderAll();
}

// --------------------------------------------------------- trace micro-stepping
function trace() {
  return S.run ? S.run.trace || [] : [];
}

function layeredMode() {
  return S.runInput && S.runInput.schedule === 'layered';
}

function nextStep() {
  if (!S.run) { runDecode(); return; }
  if (S.run.status === 'invalid' || S.run.status === 'inconsistent') return;
  const tr = trace();
  if (tr.length === 0) return; // 0-round convergence has no trace steps
  const c = S.cursor;
  if (layeredMode()) {
    const rowCount = (tr[c.iteration - 1] && tr[c.iteration - 1].rows ? tr[c.iteration - 1].rows.length : 0);
    if (c.iteration === 0) { S.cursor = { iteration: 1, row: 0 }; renderAll(); return; }
    if (c.row + 1 < rowCount) { S.cursor = { iteration: c.iteration, row: c.row + 1 }; renderAll(); return; }
    if (c.iteration < tr.length) { S.cursor = { iteration: c.iteration + 1, row: 0 }; renderAll(); return; }
    return;
  }
  if (c.iteration < tr.length) { S.cursor = { iteration: c.iteration + 1, row: -1 }; renderAll(); }
}

function prevStep() {
  if (!S.run || trace().length === 0) return;
  const c = S.cursor;
  if (layeredMode()) {
    if (c.iteration === 0) return;
    if (c.row > 0) { S.cursor = { iteration: c.iteration, row: c.row - 1 }; renderAll(); return; }
    if (c.iteration > 1) {
      const prevRows = trace()[c.iteration - 2].rows || [];
      S.cursor = { iteration: c.iteration - 1, row: Math.max(0, prevRows.length - 1) };
      renderAll();
      return;
    }
    S.cursor = { iteration: 0, row: -1 };
    renderAll();
    return;
  }
  if (c.iteration <= 1) S.cursor = { iteration: 0, row: -1 };
  else S.cursor = { iteration: c.iteration - 1, row: -1 };
  renderAll();
}

// ---------------------------------------------------------------- display state
function fixedColumns() {
  return new Set(Object.keys(S.fixedBits).map(Number));
}

function computeSyndrome(bits) {
  return S.H.map((row) => row.reduce((acc, v, j) => (v === 1 ? acc ^ (bits[j] || 0) : acc), 0));
}

function rowParity(i) {
  let b = 0;
  for (let j = 0; j < (S.H[i] || []).length; j += 1) {
    if (S.H[i][j] === 1 && Object.prototype.hasOwnProperty.call(S.fixedBits, j) && S.fixedBits[j] === 1) b ^= 1;
  }
  return b;
}

function clipDisplay(v) {
  if (v === null || v === undefined) return null;
  return v > S.clip ? S.clip : v < -S.clip ? -S.clip : v;
}

function stateAtCursor() {
  if (!S.run) return null;
  if (S.run.status === 'invalid' || S.run.status === 'inconsistent') {
    return {
      status: S.run.status, bits: null, syndrome: null, posterior: null,
      iteration: 0, checkMessages: [], variableMessages: [], rows: [],
      freeColumns: [], note: S.errorText,
    };
  }
  const tr = trace();
  const c = S.cursor;
  if (c.iteration === 0) {
    // The round-0 view is the decoder's own initial snapshot for this run.
    const init = core.initialSnapshot(S.runInput);
    return {
      status: 'ready',
      bits: init.bits,
      syndrome: init.syndrome,
      posterior: init.posterior,
      rawPosterior: init.posterior,
      iteration: 0,
      row: -1,
      checkMessages: init.checkMessages,
      variableMessages: init.variableMessages,
      rows: [],
      freeColumns: init.freeColumns,
      checkInputs: [],
      note: '第 0 轮：尚未更新。q = L，r = 0；初始硬判已显示。',
    };
  }
  const t = tr[c.iteration - 1];
  if (!t) return null;
  const layered = layeredMode();
  let checkMessages = t.checkMessages;
  let variableMessages = t.variableMessages;
  let posterior = t.posterior;
  let bits = t.bits;
  let syndrome = t.syndrome;
  let rawPosterior = t.rawPosterior;
  let note = `第 ${t.iteration} 轮完整轮结束后的状态。`;
  if (layered && c.row >= 0 && t.rows && t.rows[c.row]) {
    const rr = t.rows[c.row];
    checkMessages = t.checkMessages.filter((m) => m.row === rr.row);
    variableMessages = t.variableMessages.filter((m) => m.row === rr.row);
    const after = {};
    (t.freeColumns || []).forEach((col, k) => { after[col] = rr.after[k]; });
    // Keep both posterior and raw beliefs indexed by column, with fixed
    // columns null, exactly like the trace's own arrays.
    posterior = t.posterior.map((v, j) => (v === null ? null : clipDisplay(after[j])));
    rawPosterior = t.posterior.map((v, j) => (v === null ? null : after[j]));
    bits = posterior.map((v, j) => (v === null ? (S.fixedBits[j] === 1 ? 1 : 0) : v > 0 ? 0 : v < 0 ? 1 : 0));
    syndrome = computeSyndrome(bits);
    note = `第 ${t.iteration} 轮 · 行 ${rr.row} 处理完：同批 q 求出整行新 r，随后 B += new r − old r，后续行立即看到。`;
  }
  return {
    status: S.run.status, bits, syndrome, posterior, rawPosterior,
    iteration: t.iteration, row: c.row, checkMessages, variableMessages,
    rows: t.rows || [], freeColumns: t.freeColumns || [],
    checkInputs: t.checkInputs || [], note,
  };
}

// --------------------------------------------------------------------- drawing
function drawGrid() {
  const rows = S.H.length;
  const cols = S.H[0] ? S.H[0].length : 0;
  const wrap = el('matrixWrap');
  const tbl = document.createElement('table');
  tbl.className = 'matrix';
  const head = document.createElement('tr');
  const corner = document.createElement('th');
  corner.textContent = 'H';
  head.appendChild(corner);
  for (let j = 0; j < cols; j += 1) {
    const th = document.createElement('th');
    th.textContent = 'c' + j;
    head.appendChild(th);
  }
  tbl.appendChild(head);
  for (let i = 0; i < rows; i += 1) {
    const tr = document.createElement('tr');
    const rh = document.createElement('td');
    rh.className = 'rowhead fixed1';
    rh.textContent = 'r' + i;
    tr.appendChild(rh);
    for (let j = 0; j < cols; j += 1) {
      const td = document.createElement('td');
      const on = S.H[i][j] === 1;
      td.className = 'toggle ' + (on ? 'on' : 'off');
      td.textContent = on ? '1' : '0';
      td.title = `r${i},c${j}（点击切换）`;
      td.addEventListener('click', () => toggleCell(i, j));
      tr.appendChild(td);
    }
    tbl.appendChild(tr);
  }
  wrap.textContent = '';
  wrap.appendChild(tbl);
}

function drawLlr() {
  const wrap = el('llrWrap');
  wrap.textContent = '';
  const cols = S.H[0] ? S.H[0].length : 0;
  const fixed = fixedColumns();
  const row = document.createElement('div');
  row.style.cssText = 'display:flex;flex-wrap:wrap;gap:6px';
  for (let j = 0; j < cols; j += 1) {
    const box = document.createElement('div');
    box.className = 'pcell' + (fixed.has(j) ? ' fixed' : '');
    const label = document.createElement('div');
    label.textContent = 'c' + j;
    label.style.cssText = 'color:var(--muted);font-size:11px';
    const inp = document.createElement('input');
    inp.type = 'number';
    inp.step = 'any';
    inp.style.width = '58px';
    inp.value = String(S.llr[j]);
    inp.title = '有限 LLR；正偏向 0，负偏向 1';
    inp.addEventListener('change', () => setLlr(j, inp.value));
    box.appendChild(label);
    box.appendChild(inp);
    row.appendChild(box);
  }
  wrap.appendChild(row);
}

function drawFixedChips() {
  const wrap = el('fixedChips');
  wrap.textContent = '';
  const cols = S.H[0] ? S.H[0].length : 0;
  if (cols === 0) return;
  const list = document.createElement('div');
  list.className = 'fixed-list';
  const keys = Object.keys(S.fixedBits).map(Number).sort((a, b) => a - b);
  if (keys.length === 0) {
    const note = document.createElement('span');
    note.className = 'small-note';
    note.textContent = '没有固定比特。';
    list.appendChild(note);
  }
  for (const c of keys) {
    const chip = document.createElement('span');
    chip.className = 'chip';
    chip.append(document.createTextNode(`c${c}=`));
    const b = document.createElement('b');
    b.textContent = String(S.fixedBits[c]);
    b.style.color = S.fixedBits[c] === 1 ? 'var(--warn)' : 'var(--accent2)';
    chip.appendChild(b);
    const x = document.createElement('button');
    x.className = 'small';
    x.textContent = '×';
    x.addEventListener('click', () => { delete S.fixedBits[c]; markEdited(); renderAll(); });
    chip.appendChild(x);
    list.appendChild(chip);
  }
  wrap.appendChild(list);

  const add = document.createElement('div');
  add.style.cssText = 'display:flex;gap:8px;align-items:center;margin-top:8px;flex-wrap:wrap';
  const cLabel = document.createElement('label');
  cLabel.textContent = '列';
  const cInp = document.createElement('input');
  cInp.type = 'number'; cInp.min = '0'; cInp.max = String(cols - 1); cInp.step = '1'; cInp.value = '0';
  cInp.style.width = '56px'; cInp.id = 'fixCol';
  cLabel.appendChild(cInp);
  const vLabel = document.createElement('label');
  vLabel.textContent = '值';
  const vSel = document.createElement('select');
  vSel.id = 'fixVal';
  vSel.style.cssText = 'background:#0c1424;color:var(--text);border:1px solid #2b3a5c;border-radius:6px;padding:4px';
  const o0 = document.createElement('option'); o0.value = '0'; o0.textContent = '0'; vSel.appendChild(o0);
  const o1 = document.createElement('option'); o1.value = '1'; o1.textContent = '1'; vSel.appendChild(o1);
  vLabel.appendChild(vSel);
  const btn = document.createElement('button');
  btn.className = 'small';
  btn.textContent = '固定';
  btn.addEventListener('click', () => {
    const c = Number(cInp.value);
    if (!Number.isInteger(c) || c < 0 || c >= cols) { setError(`固定列号须为 0..${cols - 1}`); return; }
    // Fixed bits are a complete column-level choice: remove any stale value
    // and store the requested 0/1.  This is not an infinite-LLR approximation.
    S.fixedBits[c] = Number(vSel.value);
    markEdited();
    renderAll();
  });
  add.append(cLabel, vLabel, btn);
  wrap.appendChild(add);
}

function renderGraph() {
  const svg = el('graph');
  svg.textContent = '';
  const ns = 'http://www.w3.org/2000/svg';
  const W = 520;
  const Hh = 420;
  svg.setAttribute('viewBox', `0 0 ${W} ${Hh}`);
  const rows = S.H.length;
  const cols = S.H[0] ? S.H[0].length : 0;
  if (rows === 0 || cols === 0) return;
  const padX = 40;
  const checkY = 74;
  const varY = Hh - 78;
  const checkX = (i) => padX + ((W - 2 * padX) * (rows === 1 ? 0.5 : i / (rows - 1)));
  const varX = (j) => padX + ((W - 2 * padX) * (cols === 1 ? 0.5 : j / (cols - 1)));
  const st = stateAtCursor();
  const cm = new Map();
  const vm = new Map();
  if (st) {
    for (const m of st.checkMessages) cm.set(`${m.row},${m.column}`, m.value);
    for (const m of st.variableMessages) vm.set(`${m.row},${m.column}`, m.value);
  }
  const fixed = fixedColumns();

  const hint = document.createElementNS(ns, 'text');
  hint.setAttribute('x', 12);
  hint.setAttribute('y', 20);
  hint.setAttribute('fill', '#8fa0bf');
  hint.textContent = 'Tanner 图：上方◆校验节点（行 r），下方▣变量节点（列 c）；点击任一条边查看旧/新消息';
  svg.appendChild(hint);

  // Edges first, nodes on top.
  for (let i = 0; i < rows; i += 1) {
    for (let j = 0; j < cols; j += 1) {
      if (S.H[i][j] !== 1) continue;
      const x1 = checkX(i);
      const y1 = checkY + 10;
      const x2 = varX(j);
      const y2 = varY - 16;
      const sel = S.selected && S.selected.row === i && S.selected.column === j;
      const isFixed = fixed.has(j);
      const line = document.createElementNS(ns, 'line');
      line.setAttribute('x1', x1); line.setAttribute('y1', y1);
      line.setAttribute('x2', x2); line.setAttribute('y2', y2);
      line.setAttribute('stroke', sel ? '#f0b955' : isFixed ? '#6d5420' : '#2f4a6f');
      line.setAttribute('stroke-width', sel ? 3.5 : 1.6);
      if (isFixed) line.setAttribute('stroke-dasharray', '5 4');
      line.style.cursor = 'pointer';
      line.addEventListener('click', () => {
        S.selected = { row: i, column: j };
        renderGraph();
        renderEdgeDetail();
        renderTraceTables();
      });
      svg.appendChild(line);
      // Show the new r and q as small labels on the edge.
      if (st && !isFixed && cm.has(`${i},${j}`)) {
        const rLabel = document.createElementNS(ns, 'text');
        rLabel.setAttribute('x', x1 + 4);
        rLabel.setAttribute('y', y1 + 14);
        rLabel.setAttribute('fill', '#7aa7ff');
        rLabel.textContent = 'r=' + fmt(cm.get(`${i},${j}`));
        svg.appendChild(rLabel);
      }
    }
  }

  for (let i = 0; i < rows; i += 1) {
    const x = checkX(i);
    const diamond = document.createElementNS(ns, 'path');
    const s = 9;
    diamond.setAttribute('d', `M${x},${checkY - s} L${x + s},${checkY} L${x},${checkY + s} L${x - s},${checkY} Z`);
    diamond.setAttribute('fill', '#132748');
    diamond.setAttribute('stroke', '#4d8ef7');
    diamond.setAttribute('stroke-width', '2');
    svg.appendChild(diamond);
    const label = document.createElementNS(ns, 'text');
    label.setAttribute('x', x);
    label.setAttribute('y', checkY - 14);
    label.setAttribute('text-anchor', 'middle');
    label.setAttribute('fill', '#8fa0bf');
    label.textContent = 'r' + i;
    svg.appendChild(label);
    const bLabel = document.createElementNS(ns, 'text');
    bLabel.setAttribute('x', x);
    bLabel.setAttribute('y', checkY + 25);
    bLabel.setAttribute('text-anchor', 'middle');
    bLabel.setAttribute('fill', '#5f7ba8');
    bLabel.textContent = 'b=' + rowParity(i);
    svg.appendChild(bLabel);
  }

  for (let j = 0; j < cols; j += 1) {
    const x = varX(j);
    const isFixed = fixed.has(j);
    const rect = document.createElementNS(ns, 'rect');
    rect.setAttribute('x', x - 17);
    rect.setAttribute('y', varY - 15);
    rect.setAttribute('width', 34);
    rect.setAttribute('height', 30);
    rect.setAttribute('rx', 6);
    rect.setAttribute('fill', isFixed ? '#3a2c12' : '#231a3f');
    rect.setAttribute('stroke', isFixed ? '#f0b955' : '#c58af9');
    rect.setAttribute('stroke-width', isFixed ? 2 : 1.4);
    svg.appendChild(rect);
    const label = document.createElementNS(ns, 'text');
    label.setAttribute('x', x);
    label.setAttribute('y', varY + 4);
    label.setAttribute('text-anchor', 'middle');
    label.setAttribute('fill', isFixed ? '#f0b955' : '#e7edf8');
    label.textContent = isFixed ? `${j}:${S.fixedBits[j]}` : 'c' + j;
    svg.appendChild(label);
    const post = document.createElementNS(ns, 'text');
    post.setAttribute('x', x);
    post.setAttribute('y', varY + 27);
    post.setAttribute('text-anchor', 'middle');
    post.setAttribute('fill', '#8fa0bf');
    if (isFixed) post.textContent = '固定';
    else post.textContent = st && st.posterior && st.posterior[j] !== null ? 'p=' + fmt(st.posterior[j]) : 'p=—';
    svg.appendChild(post);
  }

  // Highlight the selected edge's endpoints.
  if (S.selected) {
    const i = S.selected.row;
    const j = S.selected.column;
    const ring = document.createElementNS(ns, 'circle');
    ring.setAttribute('cx', checkX(i));
    ring.setAttribute('cy', checkY);
    ring.setAttribute('r', 13);
    ring.setAttribute('fill', 'none');
    ring.setAttribute('stroke', '#f0b955');
    ring.setAttribute('stroke-width', 2);
    svg.appendChild(ring);
    const ring2 = document.createElementNS(ns, 'rect');
    ring2.setAttribute('x', varX(j) - 19);
    ring2.setAttribute('y', varY - 17);
    ring2.setAttribute('width', 38);
    ring2.setAttribute('height', 34);
    ring2.setAttribute('rx', 8);
    ring2.setAttribute('fill', 'none');
    ring2.setAttribute('stroke', '#f0b955');
    ring2.setAttribute('stroke-width', 2);
    svg.appendChild(ring2);
  }
}

function renderEdgeDetail() {
  const box = el('edgeDetail');
  box.textContent = '';
  if (!S.selected) {
    box.innerHTML = '<span class="small-note">点击图上一条边，查看它本轮使用的旧/新消息、排除本边的计算，以及方向。</span>';
    return;
  }
  const { row, column } = S.selected;
  if (!S.H[row] || S.H[row][column] !== 1) {
    box.innerHTML = '<span class="small-note">该位置没有边（H 中为 0）。</span>';
    return;
  }
  const st = stateAtCursor();
  const tr = trace();
  const iter = S.cursor.iteration;
  const t = iter > 0 ? tr[iter - 1] : null;
  const layered = layeredMode();
  const isFixed = Object.prototype.hasOwnProperty.call(S.fixedBits, column);
  const b = rowParity(row);
  const lines = [];
  lines.push(`<div><b>边 r${row} → c${column}</b> <span class="small-note">（校验节点 r${row} 发出，变量节点 c${column} 接收；反向消息为 c${column} → r${row}）</span>${isFixed ? ' <span style="color:var(--warn)">该变量固定，不参与消息传递</span>' : ''}</div>`);

  if (isFixed) {
    lines.push('<div class="small-note">固定列在每轮末回填原值并参与综合征计算，但没有 q/r 消息边。</div>');
    box.innerHTML = lines.join('');
    return;
  }
  if (!S.run) {
    lines.push('<div class="small-note">先「运行」，再在这里查看该边在本轮使用的消息。</div>');
    box.innerHTML = lines.join('');
    return;
  }
  if (iter === 0 || !t) {
    lines.push('<div class="kv">');
    lines.push(`<span class="k">方向</span><span class="v">c${column} → r${row}（初始 q）</span>`);
    lines.push(`<span class="k">旧 q（初始化）</span><span class="v">clip(L[c${column}]) = clip(${fmt(S.llr[column])}) = ${fmt(clipDisplay(S.llr[column]))}</span>`);
    lines.push(`<span class="k">旧 r（初始化）</span><span class="v">0</span>`);
    lines.push(`<span class="k">本轮</span><span class="v">尚未开始（第 0 轮仅显示初值）。</span>`);
    lines.push('</div>');
    box.innerHTML = lines.join('');
    return;
  }

  const isThisRowTrace = layered
    ? t.variableMessages.filter((m) => m.row === row)
    : (t.checkInputs || []).filter((m) => m.row === row);
  const others = isThisRowTrace.filter((m) => m.column !== column);
  const own = isThisRowTrace.find((m) => m.column === column);
  const rNew = t.checkMessages.find((m) => m.row === row && m.column === column);
  const otherVals = others.map((m) => m.value);
  const ownValue = own ? own.value : null;
  const otherMinAbs = otherVals.length ? Math.min(...otherVals.map((v) => Math.abs(v))) : null;
  const otherSigns = otherVals.reduce((acc, v) => (v < 0 ? -acc : acc), 1);
  const hasZero = otherVals.some((v) => v === 0);
  const bSign = b === 1 ? -1 : 1;

  lines.push('<div class="kv">');
  lines.push(`<span class="k">本边 q（排除本边时不计入）</span><span class="v">${own ? fmt(ownValue) : '—'}</span>`);
  lines.push(`<span class="k">其他边 q</span><span class="v">${otherVals.length ? otherVals.map(fmt).join(', ') : '（无，度 1 行）'}</span>`);
  lines.push(`<span class="k">行右端奇偶 b</span><span class="v">${b} → (−1)<sup>b</sup> = ${bSign}</span>`);
  if (otherVals.length === 0) {
    lines.push(`<span class="k">规则</span><span class="v">度 1 行：直接发 (−1)<sup>b</sup> × clip = ${fmt(bSign * S.clip)}，不乘 alpha。</span>`);
  } else {
    lines.push(`<span class="k">其他边符号之积</span><span class="v">${otherSigns}</span>`);
    lines.push(`<span class="k">其他边 |q| 最小值</span><span class="v">${fmt(otherMinAbs)}${hasZero ? '（含 0 → 结果幅度为 0）' : ''}</span>`);
    const rawValue = hasZero ? 0 : otherSigns * bSign * S.alpha * otherMinAbs;
    lines.push(`<span class="k">排除本边后的新 r</span><span class="v">${bSign} × alpha(${S.alpha}) × ${otherSigns} × min|q|(${fmt(otherMinAbs)}) = <b>${fmt(rawValue)}</b>，取自完整轮轨迹 = <b>${rNew ? fmt(rNew.value) : '—'}</b></span>`);
  }
  lines.push(`<span class="k">新 r（方向 r${row} → c${column}）</span><span class="v"><b>${rNew ? fmt(rNew.value) : '—'}</b></span>`);
  if (!layered && rNew) {
    const raw = t.rawPosterior;
    const nextQ = (t.variableMessages || []).find((m) => m.row === row && m.column === column);
    lines.push(`<span class="k">S（未裁剪 L + Σr）</span><span class="v">${raw && raw[column] !== null ? fmt(raw[column]) : '—'}</span>`);
    lines.push(`<span class="k">下一轮 q = clip(S − 本边 r)</span><span class="v">clip(${fmt(raw[column])} − (${fmt(rNew.value)})) = ${nextQ ? fmt(nextQ.value) : '—'}</span>`);
    lines.push(`<span class="k">注意</span><span class="v">先算 clip 前的 S，再减本边 r；不是先 clip(S) 再减。</span>`);
  }
  if (layered) {
    lines.push(`<span class="k">layered q</span><span class="v">clip(B − old r) = ${own ? fmt(ownValue) : '—'}（本行更新前的 q）</span>`);
  }
  lines.push('</div>');
  box.innerHTML = lines.join('');
}

function renderTimeline() {
  const bar = el('timeline');
  bar.textContent = '';
  if (!S.run || S.run.status === 'invalid' || S.run.status === 'inconsistent') return;
  const tr = trace();
  const b0 = document.createElement('button');
  b0.className = 'step' + (S.cursor.iteration === 0 ? ' active' : '');
  b0.textContent = '0';
  b0.title = '第 0 轮（初始状态）';
  b0.addEventListener('click', () => { S.cursor = { iteration: 0, row: -1 }; renderAll(); });
  bar.appendChild(b0);
  if (tr.length === 0) {
    const note = document.createElement('span');
    note.className = 'small-note';
    note.textContent = '0 轮收敛，无完整轮轨迹';
    bar.appendChild(note);
    return;
  }
  const layered = layeredMode();
  for (let i = 0; i < tr.length; i += 1) {
    const iter = i + 1;
    if (layered) {
      const rowCount = (tr[i].rows || []).length;
      for (let r = 0; r < rowCount; r += 1) {
        const btn = document.createElement('button');
        btn.className = 'step' + (S.cursor.iteration === iter && S.cursor.row === r ? ' active' : '');
        btn.textContent = `${iter}.${r}`;
        btn.title = `第 ${iter} 轮 · 行 ${r}`;
        btn.addEventListener('click', () => { S.cursor = { iteration: iter, row: r }; renderAll(); });
        bar.appendChild(btn);
      }
    } else {
      const btn = document.createElement('button');
      btn.className = 'step' + (S.cursor.iteration === iter ? ' active' : '');
      btn.textContent = String(iter);
      btn.title = `第 ${iter} 轮`;
      btn.addEventListener('click', () => { S.cursor = { iteration: iter, row: -1 }; renderAll(); });
      bar.appendChild(btn);
    }
  }
}

function renderResults() {
  const statusEl = el('runStatus');
  const stats = el('stats');
  stats.textContent = '';
  el('errBox').textContent = S.errorText || '';

  const labels = { ready: '未运行', converged: 'converged', limit: 'limit', inconsistent: 'inconsistent', invalid: 'invalid' };
  if (S.run) {
    statusEl.className = 'badge ' + S.run.status;
    statusEl.textContent = labels[S.run.status] || S.run.status;
  } else if (isFrozen()) {
    statusEl.className = 'badge ready';
    statusEl.textContent = '输入已修改 · 旧运行失效';
  } else {
    statusEl.className = 'badge ready';
    statusEl.textContent = '未运行';
  }

  const st = stateAtCursor();
  if (!st) {
    const hint = document.createElement('div');
    hint.className = 'small-note';
    hint.textContent = '点击「运行」执行完整译码；「单步」只在已有轨迹上浏览。';
    stats.appendChild(hint);
    return;
  }
  if (st.status === 'invalid' || st.status === 'inconsistent') {
    const box = document.createElement('div');
    box.className = 'err';
    box.textContent = (st.note || '').split('\n').map((s) => '• ' + s).join('\n');
    stats.appendChild(box);
    return;
  }
  const row = document.createElement('div');
  row.className = 'result-row';
  const addStat = (label, value, small) => {
    const s = document.createElement('div');
    s.className = 'stat';
    const l = document.createElement('span');
    l.className = 'small-note';
    l.textContent = label;
    const v = document.createElement('b');
    v.textContent = String(value);
    if (small) v.style.color = 'var(--warn)';
    s.append(l, document.createElement('br'), v);
    row.appendChild(s);
  };
  addStat('进度', `第 ${st.iteration} 轮` + (st.row >= 0 ? ` · 行 ${st.row}` : ''));
  addStat('调度', S.runInput.schedule);
  addStat('bits', st.bits ? st.bits.join('') : '—');
  addStat('停止原因', stopReason(st));
  stats.appendChild(row);

  const note = document.createElement('div');
  note.className = 'small-note';
  note.style.marginTop = '6px';
  note.textContent = st.note;
  stats.appendChild(note);

  const synTitle = document.createElement('h3');
  synTitle.textContent = '校验综合征（原始 H 逐行异或；固定位原值参与）';
  stats.appendChild(synTitle);
  const t = document.createElement('table');
  t.className = 'tbl';
  const hr = document.createElement('tr');
  const h1 = document.createElement('th'); h1.textContent = 'row'; hr.appendChild(h1);
  const h2 = document.createElement('th'); h2.textContent = 'b'; hr.appendChild(h2);
  for (const c of st.freeColumns) {
    const th = document.createElement('th');
    th.textContent = 'c' + c;
    hr.appendChild(th);
  }
  const hs = document.createElement('th'); hs.textContent = 'syndrome'; hr.appendChild(hs);
  t.appendChild(hr);
  const bits = st.bits || [];
  for (let i = 0; i < S.H.length; i += 1) {
    const tr2 = document.createElement('tr');
    const c0 = document.createElement('td'); c0.textContent = 'r' + i; tr2.appendChild(c0);
    const c1 = document.createElement('td'); c1.textContent = String(rowParity(i)); tr2.appendChild(c1);
    for (const c of st.freeColumns) {
      const td = document.createElement('td');
      td.textContent = bits[c] === undefined ? '—' : String(bits[c]);
      tr2.appendChild(td);
    }
    const sd = document.createElement('td');
    const v = st.syndrome ? st.syndrome[i] : null;
    sd.textContent = v === null || v === undefined ? '—' : String(v);
    sd.style.color = v === 0 ? 'var(--good)' : 'var(--bad)';
    tr2.appendChild(sd);
    t.appendChild(tr2);
  }
  stats.appendChild(t);
}

function stopReason(st) {
  if (st.status === 'converged') return st.iteration === 0 ? '初始硬判已合法 · 0 轮停止' : '完整轮后综合征全 0';
  if (st.status === 'limit') return `达 ${S.runInput.maxIterations} 轮仍不合法（不证明无解）`;
  return '—';
}

function renderPosterior() {
  const wrap = el('posteriorGrid');
  wrap.textContent = '';
  const cols = S.H[0] ? S.H[0].length : 0;
  const st = stateAtCursor();
  const fixed = fixedColumns();
  for (let j = 0; j < cols; j += 1) {
    const cell = document.createElement('div');
    cell.className = 'pcell' + (fixed.has(j) ? ' fixed' : '');
    const head = document.createElement('b');
    head.textContent = 'c' + j;
    head.style.color = fixed.has(j) ? 'var(--warn)' : 'var(--accent2)';
    cell.appendChild(head);
    if (fixed.has(j)) {
      cell.appendChild(document.createTextNode(`固定 ${S.fixedBits[j]}`));
      const sub = document.createElement('div');
      sub.style.cssText = 'color:var(--muted);font-size:11px';
      sub.textContent = 'posterior = null';
      cell.appendChild(sub);
    } else if (st && st.posterior) {
      const p = st.posterior[j];
      cell.appendChild(document.createTextNode(`p ${p === null ? '—' : fmt(p)}`));
      const sub = document.createElement('div');
      sub.style.cssText = 'color:var(--muted);font-size:11px';
      sub.textContent = st.bits ? `bit ${st.bits[j]}` : '初始';
      cell.appendChild(sub);
    } else {
      cell.appendChild(document.createTextNode('—'));
    }
    wrap.appendChild(cell);
  }
}

function renderTraceTables() {
  const wrap = el('traceTables');
  wrap.textContent = '';
  const st = stateAtCursor();
  if (!st || st.status === 'invalid' || st.status === 'inconsistent') {
    wrap.innerHTML = '<div class="small-note">无轨迹。</div>';
    return;
  }
  const tr = trace();
  if (tr.length === 0) {
    wrap.innerHTML = '<div class="small-note">0 轮收敛：无完整轮轨迹。</div>';
    return;
  }
  if (S.cursor.iteration === 0) {
    wrap.innerHTML = '<div class="small-note">当前为第 0 轮（未更新）。点「单步」进入轨迹。</div>';
    return;
  }
  const t = tr[S.cursor.iteration - 1];
  const layered = layeredMode();
  const rowFilter = layered && S.cursor.row >= 0 && t.rows[S.cursor.row]
    ? t.rows[S.cursor.row].row
    : -1;

  const cmList = rowFilter >= 0 ? t.checkMessages.filter((m) => m.row === rowFilter) : t.checkMessages;
  const vmList = rowFilter >= 0 ? t.variableMessages.filter((m) => m.row === rowFilter) : t.variableMessages;

  const section = document.createElement('details');
  section.open = true;
  const sum = document.createElement('summary');
  sum.textContent = `第 ${t.iteration} 轮 · checkMessages（本边新 r）`;
  section.appendChild(sum);

  const tbl = document.createElement('table');
  tbl.className = 'tbl';
  tbl.innerHTML = '<tr><th>·</th><th>row</th><th>column</th><th>value</th></tr>';
  for (const m of cmList) {
    const r = document.createElement('tr');
    const sel = S.selected && S.selected.row === m.row && S.selected.column === m.column;
    r.innerHTML = `<td>${sel ? '◉' : '·'}</td><td>${m.row}</td><td>${m.column}</td><td class="${m.value < 0 ? 'neg' : ''}">${fmt(m.value)}</td>`;
    r.style.cursor = 'pointer';
    r.addEventListener('click', () => {
      S.selected = { row: m.row, column: m.column };
      renderGraph(); renderEdgeDetail(); renderTraceTables();
    });
    tbl.appendChild(r);
  }
  section.appendChild(tbl);
  wrap.appendChild(section);

  const vsection = document.createElement('details');
  vsection.open = true;
  const vsum = document.createElement('summary');
  vsum.textContent = layered
    ? 'variableMessages（该行更新前使用的 q）'
    : 'variableMessages（本轮更新 r 后算出的下一轮 q）';
  vsection.appendChild(vsum);
  const vtb = document.createElement('table');
  vtb.className = 'tbl';
  vtb.innerHTML = '<tr><th>·</th><th>row</th><th>column</th><th>q</th></tr>';
  for (const m of vmList) {
    const r = document.createElement('tr');
    r.innerHTML = `<td>·</td><td>${m.row}</td><td>${m.column}</td><td class="${m.value < 0 ? 'neg' : ''}">${fmt(m.value)}</td>`;
    vtb.appendChild(r);
  }
  vsection.appendChild(vtb);

  if (layered && t.rows) {
    const h = document.createElement('h3');
    h.textContent = 'layered 各行更新前后的自由变量 raw B（未裁剪）';
    vsection.appendChild(h);
    const bt = document.createElement('table');
    bt.className = 'tbl';
    const hr = document.createElement('tr');
    const th0 = document.createElement('th'); th0.textContent = 'row'; hr.appendChild(th0);
    const th1 = document.createElement('th'); th1.textContent = '阶段'; hr.appendChild(th1);
    for (const c of t.freeColumns) {
      const th = document.createElement('th');
      th.textContent = 'c' + c;
      hr.appendChild(th);
    }
    bt.appendChild(hr);
    for (const rr of t.rows) {
      for (const phase of ['before', 'after']) {
        const r = document.createElement('tr');
        const c0 = document.createElement('td'); c0.textContent = 'r' + rr.row; r.appendChild(c0);
        const c1 = document.createElement('td'); c1.textContent = phase; r.appendChild(c1);
        for (const v of rr[phase]) {
          const td = document.createElement('td');
          td.textContent = fmt(v);
          r.appendChild(td);
        }
        bt.appendChild(r);
      }
    }
    vsection.appendChild(bt);
  }
  wrap.appendChild(vsection);

  if (layered && S.cursor.row >= 0 && t.rows[S.cursor.row]) {
    const rr = t.rows[S.cursor.row];
    const info = document.createElement('div');
    info.className = 'small-note';
    info.style.marginTop = '6px';
    info.textContent = `当前行 r${rr.row}：before → after 的 raw B 差异由 new r − old r 直接累加；后续行使用更新后的 B。`;
    wrap.appendChild(info);
  }
}

// -------------------------------------------------------------------- versions
async function refreshVersions() {
  try {
    const res = await fetch('/api/versions');
    if (!res.ok) throw new Error('读取版本失败');
    const data = await res.json();
    S.versions = data.versions || [];
  } catch {
    S.versions = [];
  }
  renderVersions();
}

function renderVersions() {
  const wrap = el('versionList');
  wrap.textContent = '';
  if (S.versions.length === 0) {
    wrap.innerHTML = '<div class="small-note">还没有已保存的实验版本。</div>';
    return;
  }
  for (const v of S.versions) {
    const row = document.createElement('div');
    row.className = 'version';
    const grow = document.createElement('div');
    grow.className = 'grow';
    const nm = document.createElement('div');
    nm.textContent = v.name || v.id;
    const meta = document.createElement('div');
    meta.className = 'meta';
    meta.textContent = `${v.schedule || '?'} · ${new Date(v.savedAt).toLocaleString()}`;
    grow.append(nm, meta);
    const loadBtn = document.createElement('button');
    loadBtn.className = 'small';
    loadBtn.textContent = '载入';
    loadBtn.addEventListener('click', () => loadVersion(v.id));
    const delBtn = document.createElement('button');
    delBtn.className = 'small danger';
    delBtn.textContent = '删除';
    delBtn.addEventListener('click', () => deleteVersion(v.id));
    row.append(grow, loadBtn, delBtn);
    wrap.appendChild(row);
  }
}

async function saveVersion() {
  const name = el('versionName').value.trim() || '未命名实验';
  const body = { name, input: inputOf() };
  try {
    const res = await fetch('/api/versions', {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify(body),
    });
    const data = await res.json();
    if (!res.ok) {
      setError((data.errors || [data.error || '保存失败']).join('\n'));
      return;
    }
    setError('');
    await refreshVersions();
  } catch (err) {
    setError('保存失败：' + err.message);
  }
}

async function loadVersion(id) {
  try {
    const res = await fetch('/api/versions/' + encodeURIComponent(id));
    if (!res.ok) throw new Error('版本不存在');
    const { version } = await res.json();
    const input = version.input;
    // A saved version is a complete input + schedule binding.  Loading it
    // clears any previous run, so the trace always belongs to this input.
    S.H = input.H.map((r) => r.slice());
    S.llr = input.llr.slice();
    S.alpha = input.alpha;
    S.clip = input.clip;
    S.maxIterations = input.maxIterations;
    S.schedule = input.schedule;
    S.fixedBits = { ...input.fixedBits };
    S.run = null;
    S.runInput = null;
    S.cursor = { iteration: 0, row: -1 };
    S.selected = null;
    S.errorText = '';
    S.inputFingerprint = inputSignature();
    syncInputs();
    renderAll();
    runDecode();
  } catch (err) {
    setError('载入失败：' + err.message);
  }
}

async function deleteVersion(id) {
  try {
    const res = await fetch('/api/versions/' + encodeURIComponent(id), { method: 'DELETE' });
    if (!res.ok && res.status !== 404) throw new Error('删除失败');
    await refreshVersions();
  } catch (err) {
    setError('删除失败：' + err.message);
  }
}

// -------------------------------------------------------------------- helpers
function setError(text) {
  S.errorText = text || '';
  el('errBox').textContent = S.errorText;
}

function syncInputs() {
  el('rowsInp').value = String(S.H.length);
  el('colsInp').value = String(S.H[0] ? S.H[0].length : 0);
  el('alphaInp').value = String(S.alpha);
  el('clipInp').value = String(S.clip);
  el('maxIterInp').value = String(S.maxIterations);
  el('scheduleInp').value = S.schedule;
}

function renderAll() {
  drawGrid();
  drawLlr();
  drawFixedChips();
  renderGraph();
  renderTimeline();
  renderResults();
  renderPosterior();
  renderTraceTables();
  renderEdgeDetail();
}

// --------------------------------------------------------------------- wiring
function applyPreset(key) {
  const p = presets[key];
  if (!p) return;
  S.H = p.H.map((r) => r.slice());
  S.llr = p.llr.slice();
  S.alpha = p.alpha;
  S.clip = p.clip;
  S.maxIterations = p.maxIterations;
  S.fixedBits = { ...p.fixedBits };
  S.schedule = p.schedule;
  S.run = null;
  S.runInput = null;
  S.cursor = { iteration: 0, row: -1 };
  S.selected = null;
  S.errorText = '';
  S.inputFingerprint = inputSignature();
  syncInputs();
  renderAll();
}

function wire() {
  el('runBtn').addEventListener('click', runDecode);
  el('stepBtn').addEventListener('click', nextStep);
  el('prevBtn').addEventListener('click', prevStep);
  el('resetBtn').addEventListener('click', () => {
    S.run = null;
    S.runInput = null;
    S.cursor = { iteration: 0, row: -1 };
    S.selected = null;
    S.errorText = '';
    renderAll();
  });
  el('loadPresetBtn').addEventListener('click', () => applyPreset(el('presetSel').value));
  el('applyShapeBtn').addEventListener('click', () => {
    const r = Number(el('rowsInp').value);
    const c = Number(el('colsInp').value);
    if (!Number.isInteger(r) || r < 1 || r > 8) { setError('行数必须为 1..8 的整数'); return; }
    if (!Number.isInteger(c) || c < 1 || c > 12) { setError('列数必须为 1..12 的整数'); return; }
    setError('');
    setShape(r, c);
  });
  el('alphaInp').addEventListener('change', () => {
    S.alpha = Number(el('alphaInp').value);
    markEdited();
  });
  el('clipInp').addEventListener('change', () => {
    S.clip = Number(el('clipInp').value);
    markEdited();
  });
  el('maxIterInp').addEventListener('change', () => {
    S.maxIterations = Number(el('maxIterInp').value);
    markEdited();
  });
  el('scheduleInp').addEventListener('change', () => {
    S.schedule = el('scheduleInp').value;
    markEdited();
  });
  el('saveBtn').addEventListener('click', saveVersion);
  el('refreshVersionsBtn').addEventListener('click', refreshVersions);
  el('decodeBtn').addEventListener('click', () => {
    el('rawDebug').textContent = S.run ? JSON.stringify(S.run, null, 2) : '尚未运行。';
  });
}

// ----------------------------------------------------------------------- boot
function boot() {
  applyPreset('channelDemo');
  wire();
  renderAll();
  refreshVersions();
}

boot();
