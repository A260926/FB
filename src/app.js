// 界面：带括号文本、SVG 语法树、自由变量、策略单步/连续规约、可分叉历史、来源定位、本地存档。
import {
  parse, toString, tokens, freeVars, findRedexes, pickRedex, reduceAt, reduceOnce,
  displayVar, binderSuffix, getCounters, setCounters, ensureCounters,
} from './lambda.js';

const EXAMPLES = {
  capture: '(lambda x. lambda y. x) y',
  shadow: '(lambda x. lambda x. x) y',
  omega: '(lambda x. x x) (lambda x. x x)',
  eta_like: '(lambda x. lambda y. x y) y',
};

const SAVE_KEY = 'lambda-workbench-v1';
const $ = (id) => document.getElementById(id);
const ui = {
  expr: $('expr'), err: $('parse-err'), text: $('textview'), fv: $('fvview'),
  redexes: $('redexlist'), info: $('info'), strategy: $('strategy'),
  step: $('step-btn'), run: $('run-btn'), limit: $('limit'), status: $('status-line'),
  tree: $('tree'), history: $('history'), saveState: $('save-state'),
  colorOrigin: $('color-origin'),
};

// ---------- 会话状态：规约历史是一棵树，切换策略/跳回旧状态只新增分支，不覆写 ----------

let doc = null;        // { seq, current, states: [{sid, term, step, parent, strategy, note, paused}] }
let selectedId = null; // 当前项里被选中的节点 id

function newDoc(term) {
  return { seq: 1, current: 's0', states: [{ sid: 's0', term, step: 0, parent: null, strategy: null, note: '输入', paused: false }] };
}
const current = () => doc.states.find((s) => s.sid === doc.current);

function addState(parentSid, term, strategy, note, paused) {
  const parent = doc.states.find((s) => s.sid === parentSid);
  const st = { sid: 's' + doc.seq++, term, step: parent.step + 1, parent: parentSid, strategy, note, paused };
  doc.states.push(st);
  doc.current = st.sid;
  selectedId = null;
  return st;
}

function doStepAt(redexId, strategy) {
  const cur = current();
  const ctx = { step: cur.step + 1 };
  const res = redexId ? reduceAt(cur.term, redexId, ctx) : reduceOnce(cur.term, strategy, ctx);
  if (!res) return false;
  const desc = 'β: ' + truncate(toString(res.redex), 42);
  addState(cur.sid, res.term, strategy, desc, false);
  return true;
}

function runAuto(limit) {
  const strat = ui.strategy.value;
  for (let n = 0; n < limit; n++) {
    if (!pickRedex(current().term, strat)) break;
    doStepAt(null, strat);
  }
  const cur = current();
  // 仍有可规约位置却被步数拦下：只能标记暂停，绝不能声称正规形
  cur.paused = Boolean(pickRedex(cur.term, strat));
}

const truncate = (s, n) => (s.length > n ? s.slice(0, n - 1) + '…' : s);

// ---------- 存档 ----------

function save() {
  const payload = { version: 1, counters: getCounters(), input: ui.expr.value, doc };
  localStorage.setItem(SAVE_KEY, JSON.stringify(payload));
  ui.saveState.textContent = '已自动保存 ' + new Date().toLocaleTimeString();
}

function load() {
  const raw = localStorage.getItem(SAVE_KEY);
  if (!raw) return false;
  try {
    const payload = JSON.parse(raw);
    if (!payload.doc || !Array.isArray(payload.doc.states)) return false;
    doc = payload.doc;
    ui.expr.value = payload.input || '';
    setCounters(payload.counters || { node: 1, key: 1 });
    ensureCounters(doc.states.map((s) => s.term)); // 恢复每条分支后再造节点不会撞 id
    return true;
  } catch {
    return false;
  }
}

// ---------- 渲染 ----------

function render() {
  const term = current().term;
  renderText(term);
  renderFV(term);
  renderRedexes(term);
  renderTree(term);
  renderHistory();
  renderInfo();
  renderStatus(term);
}

function renderText(term) {
  ui.text.textContent = '';
  const redexIds = new Set(findRedexes(term).map((r) => r.id));
  const color = ui.colorOrigin.checked;
  for (const tok of tokens(term)) {
    const span = document.createElement('span');
    span.textContent = tok.text;
    span.dataset.id = tok.id;
    span.className = 'node';
    if (redexIds.has(tok.id)) span.classList.add('redex');
    if (tok.id === selectedId) span.classList.add('sel');
    if (color) {
      const node = findNodeSafe(term, tok.id);
      if (node && node.born > 0) {
        span.style.background = `hsl(${(node.born * 67) % 360} 80% 88%)`;
        span.title = `生于第 ${node.born} 步`;
      }
    }
    span.addEventListener('click', () => select(tok.id));
    span.addEventListener('dblclick', () => { if (redexIds.has(tok.id)) stepAndRender(tok.id); });
    span.addEventListener('mouseenter', () => highlight(tok.id, true));
    span.addEventListener('mouseleave', () => highlight(tok.id, false));
    ui.text.appendChild(span);
  }
}

function findNodeSafe(root, id) {
  if (root.id === id) return root;
  if (root.v === 'abs') return findNodeSafe(root.body, id);
  if (root.v === 'app') return findNodeSafe(root.fun, id) || findNodeSafe(root.arg, id);
  return null;
}

function highlight(id, on) {
  document.querySelectorAll(`#textview span[data-id="${id}"]`).forEach((s) => s.classList.toggle('hl', on));
  const g = ui.tree.querySelector(`g[data-id="${id}"]`);
  if (g) g.classList.toggle('hl', on);
}

function renderFV(term) {
  const fvs = freeVars(term);
  ui.fv.innerHTML = fvs.length
    ? '{ ' + fvs.map((n) => `<span class="fv">${escapeHtml(n)}</span>`).join(' ') + ' }'
    : '<span class="empty">∅（闭项）</span>';
}

function renderRedexes(term) {
  ui.redexes.textContent = '';
  const reds = findRedexes(term);
  if (!reds.length) {
    ui.redexes.innerHTML = '<p class="hint">无可规约位置。</p>';
    return;
  }
  reds.forEach((r, i) => {
    const b = document.createElement('button');
    b.textContent = `位置 ${i + 1}：${truncate(toString(r), 48)}`;
    b.addEventListener('click', () => stepAndRender(r.id));
    ui.redexes.appendChild(b);
  });
}

// SVG 语法树：叶子按中序排 x，深度定 y；橙色节点是可规约位置，点击即在此处规约。
function renderTree(term) {
  const pos = new Map();
  let leafX = 0, maxDepth = 0;
  (function lay(n, depth) {
    maxDepth = Math.max(maxDepth, depth);
    if (n.v === 'var') { pos.set(n.id, { x: leafX++, y: depth, n }); return; }
    const kids = n.v === 'abs' ? [n.body] : [n.fun, n.arg];
    kids.forEach((k) => lay(k, depth + 1));
    const xs = kids.map((k) => pos.get(k.id).x);
    pos.set(n.id, { x: (Math.min(...xs) + Math.max(...xs)) / 2, y: depth, n });
  })(term, 0);

  const X = 52, Y = 58, W = Math.max(leafX, 1) * X + 30, H = (maxDepth + 1) * Y + 30;
  const svg = ui.tree;
  svg.textContent = '';
  svg.setAttribute('width', W);
  svg.setAttribute('height', H);
  const NS = 'http://www.w3.org/2000/svg';
  const redexIds = new Set(findRedexes(term).map((r) => r.id));
  const px = (p) => p.x * X + 30, py = (p) => p.y * Y + 30;

  for (const p of pos.values()) {
    const kids = p.n.v === 'abs' ? [p.n.body] : p.n.v === 'app' ? [p.n.fun, p.n.arg] : [];
    for (const k of kids) {
      const q = pos.get(k.id);
      const line = document.createElementNS(NS, 'path');
      line.setAttribute('class', 'edge');
      line.setAttribute('d', `M ${px(p)} ${py(p)} C ${px(p)} ${py(p) + 24}, ${px(q)} ${py(q) - 24}, ${px(q)} ${py(q)}`);
      svg.appendChild(line);
    }
  }
  for (const p of pos.values()) {
    const g = document.createElementNS(NS, 'g');
    g.dataset.id = p.n.id;
    if (redexIds.has(p.n.id)) g.classList.add('redex');
    if (p.n.id === selectedId) g.classList.add('sel');
    const c = document.createElementNS(NS, 'circle');
    c.setAttribute('cx', px(p)); c.setAttribute('cy', py(p)); c.setAttribute('r', 17);
    const t = document.createElementNS(NS, 'text');
    t.setAttribute('x', px(p)); t.setAttribute('y', py(p));
    t.textContent = p.n.v === 'app' ? '@'
      : p.n.v === 'abs' ? 'λ' + p.n.param + binderSuffix(p.n.key)
      : displayVar(p.n);
    const title = document.createElementNS(NS, 'title');
    title.textContent = toString(p.n);
    g.append(title, c, t);
    g.addEventListener('click', () => {
      if (redexIds.has(p.n.id)) stepAndRender(p.n.id);
      else select(p.n.id);
    });
    g.addEventListener('mouseenter', () => highlight(p.n.id, true));
    g.addEventListener('mouseleave', () => highlight(p.n.id, false));
    svg.appendChild(g);
  }
}

function renderHistory() {
  ui.history.textContent = '';
  const kids = new Map();
  for (const s of doc.states) {
    if (!kids.has(s.parent)) kids.set(s.parent, []);
    kids.get(s.parent).push(s);
  }
  const roots = kids.get(null) || [];
  const ul = document.createElement('ul');
  for (const r of roots) ul.appendChild(historyItem(r, kids));
  ui.history.appendChild(ul);
}

function historyItem(s, kids) {
  const li = document.createElement('li');
  const b = document.createElement('button');
  b.className = 'entry' + (s.sid === doc.current ? ' current' : '');
  const label = s.step === 0 ? '输入' : `第 ${s.step} 步`;
  const strat = s.strategy ? `<span class="strat">${s.strategy === 'normal' ? '正规序' : '应用序'}</span>` : '';
  const badge = s.paused ? '<span class="badge paused">已暂停·非正规形</span>'
    : !pickRedex(s.term, 'normal') ? '<span class="badge nf">正规形</span>'
    : '<span class="badge open">可继续</span>';
  b.innerHTML = `<strong>${label}</strong>${strat} ${escapeHtml(s.note)}${badge}`;
  b.title = toString(s.term);
  b.addEventListener('click', () => { doc.current = s.sid; selectedId = null; save(); render(); });
  li.appendChild(b);
  const children = kids.get(s.sid) || [];
  if (children.length) {
    const ul = document.createElement('ul');
    for (const c of children) ul.appendChild(historyItem(c, kids));
    li.appendChild(ul);
  }
  return li;
}

function renderInfo() {
  const term = current().term;
  const node = selectedId && findNodeSafe(term, selectedId);
  if (!node) {
    ui.info.innerHTML = '<p class="hint">在文本或语法树中点击一个子式。</p>';
    return;
  }
  const kind = { var: '变量', abs: '抽象', app: '应用' }[node.v];
  const fvs = freeVars(node);
  const born = node.born === 0 ? '初始输入' : `第 ${node.born} 步`;
  const extra = [];
  if (node.v === 'abs') extra.push(`<dt>绑定身份</dt><dd>${escapeHtml(node.key)}（显示名 ${escapeHtml(node.param)}，同名不同作用域下标不同）</dd>`);
  if (node.v === 'var') extra.push(`<dt>绑定</dt><dd>${node.bind === null ? '自由变量' : '受约束于 ' + escapeHtml(node.bind)}</dd>`);
  if (node.note) extra.push(`<dt>备注</dt><dd>${escapeHtml(node.note)}</dd>`);
  if (node.from) extra.push(`<dt>复制自</dt><dd>节点 ${escapeHtml(node.from)}</dd>`);
  const canReduce = node.v === 'app' && node.fun.v === 'abs';
  ui.info.innerHTML = `<dl>
    <dt>子式</dt><dd>${escapeHtml(toString(node))}</dd>
    <dt>类型</dt><dd>${kind}</dd>
    <dt>自由变量</dt><dd>${fvs.length ? '{ ' + fvs.map(escapeHtml).join(', ') + ' }' : '∅'}</dd>
    <dt>来源</dt><dd>生于${born}</dd>
    ${extra.join('')}
  </dl>
  <p>
    ${node.born > 0 ? '<button id="jump-origin">查看来源步骤</button>' : ''}
    ${canReduce ? '<button id="reduce-here">在此处规约</button>' : ''}
  </p>`;
  const jump = $('jump-origin');
  if (jump) jump.addEventListener('click', () => jumpToStep(node.born));
  const rh = $('reduce-here');
  if (rh) rh.addEventListener('click', () => stepAndRender(node.id));
}

// 沿当前状态的祖先链找到对应步数的状态并跳过去（来源定位）。
function jumpToStep(step) {
  let s = current();
  while (s) {
    if (s.step === step) { doc.current = s.sid; selectedId = null; save(); render(); return; }
    s = doc.states.find((x) => x.sid === s.parent);
  }
}

function renderStatus(term) {
  const cur = current();
  const n = findRedexes(term).length;
  ui.status.className = '';
  if (cur.paused && n > 0) {
    ui.status.textContent = `⏸ 已达步数上限而暂停（仍有 ${n} 个可规约位置，可能不终止）——这不是正规形。`;
    ui.status.classList.add('paused');
  } else if (n === 0) {
    ui.status.textContent = '✓ 已是正规形（无可规约位置）。';
    ui.status.classList.add('nf');
  } else {
    ui.status.textContent = `当前有 ${n} 个可规约位置。`;
  }
}

function select(id) {
  selectedId = id;
  render();
}

function stepAndRender(redexId) {
  if (doStepAt(redexId, ui.strategy.value)) { save(); }
  render();
}

const escapeHtml = (s) => String(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

// ---------- 事件 ----------

$('parse-btn').addEventListener('click', () => {
  try {
    const term = parse(ui.expr.value);
    doc = newDoc(term);
    selectedId = null;
    ui.err.textContent = '';
    save();
    render();
  } catch (e) {
    ui.err.textContent = '解析失败：' + e.message;
  }
});
ui.expr.addEventListener('keydown', (e) => { if (e.key === 'Enter') $('parse-btn').click(); });

document.querySelectorAll('[data-ex]').forEach((b) => b.addEventListener('click', () => {
  ui.expr.value = EXAMPLES[b.dataset.ex];
  $('parse-btn').click();
}));

ui.step.addEventListener('click', () => {
  if (!doStepAt(null, ui.strategy.value)) {
    // 无可规约位置时不产生新状态，只刷新状态行
  }
  save(); render();
});
ui.run.addEventListener('click', () => {
  const limit = Math.max(1, Math.min(5000, Number(ui.limit.value) || 100));
  runAuto(limit);
  save(); render();
});
ui.colorOrigin.addEventListener('change', render);
$('clear-btn').addEventListener('click', () => {
  localStorage.removeItem(SAVE_KEY);
  ui.expr.value = EXAMPLES.capture;
  doc = newDoc(parse(ui.expr.value));
  selectedId = null;
  save(); render();
});

// ---------- 启动：优先恢复存档（含每条规约分支与当前选择） ----------

if (!load()) {
  ui.expr.value = EXAMPLES.capture;
  doc = newDoc(parse(ui.expr.value));
  save();
}
render();
