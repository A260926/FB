/**
 * demo/layout-history/main.ts
 *
 * Entry for the locally-openable layout-history demo page (demo/layout-history.html).
 * Bundled to demo/layout-history/gridstack-history.bundle.js with rolldown:
 *   npm run build:history-demo
 * The page only uses the public GridStack API + enableHistory(); the bundle is a
 * classic IIFE script so the HTML can be opened via file:// without a server.
 */
import { GridStack, GridItemHTMLElement, GridStackNode } from '../../src/gridstack';

// Render widget `content` HTML (the demo cards contain real form controls).
GridStack.renderCB = (el: HTMLElement, w: GridStackNode): void => {
  if (w?.content) el.innerHTML = String(w.content);
};

/* ------------------------------------------------------------------ */
/* card markup (real controls whose state must survive history replay) */
/* ------------------------------------------------------------------ */

const cardXContent = `
  <div class="lh-card">
    <div class="lh-card-title">卡片 X <span class="lh-card-tag">子网格 A</span></div>
    <label>文本输入框（撤销/重做后值保留）
      <input type="text" class="lh-text" value="我正在编辑，撤销不会重建我" data-keep="card-x">
    </label>
    <div class="lh-card-row">
      <button type="button" class="lh-count-btn">点击计数</button>
      <span class="lh-count-val" data-count>0</span>
      <span class="lh-note">监听器挂在元素上，回放不丢失</span>
    </div>
    <div class="lh-grow"></div>
    <div class="lh-note">可直接把我拖到右侧「子网格 B」，再用工具栏撤销。</div>
  </div>`;

const cardQContent = `
  <div class="lh-card">
    <div class="lh-card-title">卡片 Q <span class="lh-card-tag">子网格 A</span></div>
    <label>Q 的输入
      <input type="text" class="lh-text" value="Q 的草稿" data-keep="card-q">
    </label>
    <div class="lh-card-row">
      <button type="button" class="lh-count-btn">点击计数</button>
      <span class="lh-count-val" data-count>0</span>
    </div>
    <div class="lh-grow"></div>
    <div class="lh-note">阻挡演示会把我移到 X 的原位置。</div>
  </div>`;

const cardA2Content = `
  <div class="lh-card">
    <div class="lh-card-title">A-2 <span class="lh-card-tag">子网格 A</span></div>
    <label>备注 <input type="text" class="lh-text" value="A-2 内容"></label>
    <div class="lh-grow"></div>
  </div>`;

const cardA3Content = `
  <div class="lh-card">
    <div class="lh-card-title">A-3 <span class="lh-card-tag">子网格 A</span></div>
    <div class="lh-card-row">
      <button type="button" class="lh-count-btn">点击计数</button>
      <span class="lh-count-val" data-count>0</span>
    </div>
    <div class="lh-grow"></div>
    <div class="lh-note">缩放我右下角试试，缩放也是一步历史。</div>
  </div>`;

const cardB1Content = `
  <div class="lh-card">
    <div class="lh-card-title">B-1 <span class="lh-card-tag sub-b">子网格 B</span></div>
    <label>B 区输入
      <input type="text" class="lh-text" value="B-1 草稿" data-keep="card-b1">
    </label>
    <div class="lh-card-row">
      <button type="button" class="lh-count-btn">点击计数</button>
      <span class="lh-count-val" data-count>0</span>
    </div>
    <div class="lh-grow"></div>
  </div>`;

const cardB2Content = `
  <div class="lh-card">
    <div class="lh-card-title">B-2 <span class="lh-card-tag sub-b">子网格 B</span></div>
    <label><input type="text" class="lh-text" value="B-2"></label>
    <div class="lh-grow"></div>
  </div>`;

const cardB3Content = `
  <div class="lh-card">
    <div class="lh-card-title">B-3 <span class="lh-card-tag sub-b">子网格 B</span></div>
    <div class="lh-card-row">
      <button type="button" class="lh-count-btn">点击计数</button>
      <span class="lh-count-val" data-count>0</span>
    </div>
    <div class="lh-grow"></div>
    <div class="lh-note">跨网格拖动时我可能被碰撞链推开。</div>
  </div>`;

/* ------------------------------------------------------------------ */
/* build the fixed grid tree: root + two existing fixed sub-grids      */
/* ------------------------------------------------------------------ */

const host = document.getElementById('grid-host') as HTMLElement;

const root = GridStack.init({
  column: 12,
  cellHeight: 64,
  margin: 10,
  mode: 'top',
  animate: true,
  acceptWidgets: true,
  children: [
    {
      id: 'host-a', x: 0, y: 0, w: 7, h: 12,
      subGridOpts: {
        id: 'sub-a', class: 'lh-sub-grid', column: 6, cellHeight: 56, margin: 8,
        mode: 'top', animate: true, acceptWidgets: true,
        children: [
          { id: 'card-x', x: 0, y: 0, w: 3, h: 4, content: cardXContent },
          { id: 'card-q', x: 3, y: 0, w: 3, h: 3, content: cardQContent },
          { id: 'card-a2', x: 3, y: 3, w: 3, h: 3, content: cardA2Content },
          { id: 'card-a3', x: 0, y: 4, w: 3, h: 3, content: cardA3Content },
        ],
      },
    },
    {
      id: 'host-b', x: 7, y: 0, w: 5, h: 12,
      subGridOpts: {
        id: 'sub-b', class: 'lh-sub-grid', column: 5, cellHeight: 56, margin: 8,
        mode: 'top', animate: true, acceptWidgets: true,
        children: [
          { id: 'card-b1', x: 0, y: 0, w: 5, h: 3, content: cardB1Content },
          { id: 'card-b2', x: 0, y: 3, w: 2, h: 3, content: cardB2Content },
          { id: 'card-b3', x: 2, y: 3, w: 3, h: 4, content: cardB3Content },
        ],
      },
    },
  ],
}, host)!;

const history = root.enableHistory();

function findNode(id: string): GridStackNode {
  const all: GridStackNode[] = [];
  const walk = (g: GridStack): void => {
    all.push(...g.engine.nodes);
    g.engine.nodes.forEach(n => { if (n.subGrid) walk(n.subGrid); });
  };
  walk(root);
  const n = all.find(n => n.id === id);
  if (!n) throw new Error(`demo node ${id} not found`);
  return n;
}

const subA = findNode('host-a').subGrid!;
const subB = findNode('host-b').subGrid!;
// Modifier class added as a single token (widget `class` is applied via classList).
subB.el.classList.add('lh-sub-b');
const xEl = findNode('card-x').el as GridItemHTMLElement;
const qEl = findNode('card-q').el as GridItemHTMLElement;

// Mark host panels and add section labels (purely visual).
root.engine.nodes.forEach(n => {
  if (!n.subGrid || !n.el) return;
  n.el.classList.add('lh-host-item');
  const title = document.createElement('div');
  title.className = 'lh-subgrid-title';
  title.textContent = n.id === 'host-a' ? '子网格 A · 固定 6 列' : '子网格 B · 固定 5 列';
  n.el.appendChild(title);
});

// Wire the card counter buttons once; the same elements survive every replay.
root.el.querySelectorAll('.lh-count-btn').forEach(btn => {
  btn.addEventListener('click', () => {
    const val = (btn.parentElement?.querySelector('[data-count]') as HTMLElement | null);
    if (val) val.textContent = String((Number(val.textContent) || 0) + 1);
  });
});

/* ------------------------------------------------------------------ */
/* toolbar / status / message / log                                    */
/* ------------------------------------------------------------------ */

const undoBtn = document.getElementById('undo-btn') as HTMLButtonElement;
const redoBtn = document.getElementById('redo-btn') as HTMLButtonElement;
const statusEl = document.getElementById('hist-status') as HTMLElement;
const messageEl = document.getElementById('lh-message') as HTMLElement;
const logEl = document.getElementById('lh-event-log') as HTMLElement;
const setupBtn = document.getElementById('block-setup-btn') as HTMLButtonElement;
const addBlockBtn = document.getElementById('block-add-btn') as HTMLButtonElement;
const clearBlockBtn = document.getElementById('block-clear-btn') as HTMLButtonElement;

function setMessage(kind: 'info' | 'ok' | 'error', text: string): void {
  messageEl.dataset.kind = kind;
  messageEl.textContent = text;
}

function logLine(text: string): void {
  logEl.style.display = 'block';
  const line = document.createElement('div');
  line.textContent = `[${new Date().toLocaleTimeString()}] ${text}`;
  logEl.appendChild(line);
  while (logEl.children.length > 40) logEl.removeChild(logEl.firstChild!);
  logEl.scrollTop = logEl.scrollHeight;
}

function refreshButtons(): void {
  undoBtn.disabled = !history.canUndo;
  redoBtn.disabled = !history.canRedo;
  statusEl.textContent = `canUndo=${history.canUndo ? 'true' : 'false'} · canRedo=${history.canRedo ? 'true' : 'false'}`;
}

function xInA(): boolean { return xEl.gridstackNode?.grid === subA; }
function xInB(): boolean { return xEl.gridstackNode?.grid === subB; }
function qAtXSlot(): boolean {
  const q = qEl.gridstackNode;
  return !!q && q.x === 0 && q.y === 0;
}

function refreshBlockButtons(): void {
  setupBtn.disabled = !xInA();
  addBlockBtn.disabled = !xInB() || qAtXSlot();
  clearBlockBtn.disabled = !qAtXSlot();
}

undoBtn.addEventListener('click', () => {
  const ok = history.undo();
  if (ok) {
    setMessage('ok', '撤销成功：面板（含碰撞链/归属变化）已放回，输入框的值与监听器保持不变。');
    logLine('history.undo() -> true');
  } else {
    setMessage('error', '撤销被拒绝（返回 false）：没有可撤销步骤，或待恢复矩形压到了本步骤之外的现存面板；整棵网格与历史均未改变。');
    logLine('history.undo() -> false (blocked or empty)');
  }
  refreshButtons();
  refreshBlockButtons();
});

redoBtn.addEventListener('click', () => {
  const ok = history.redo();
  if (ok) {
    setMessage('ok', '重做成功：步骤重新应用，仍然复用原面板元素与控件子树。');
    logLine('history.redo() -> true');
  } else {
    setMessage('error', '重做被拒绝（返回 false）：没有可重做步骤，或当前树已被后续独立摆放改变。');
    logLine('history.redo() -> false');
  }
  refreshButtons();
  refreshBlockButtons();
});

// The single root-grid notification sent after every successful replay.
root.el.addEventListener('historychange', (e) => {
  const d = (e as CustomEvent<{ reason: 'undo' | 'redo'; canUndo: boolean; canRedo: boolean }>).detail;
  logLine(`historychange: reason=${d.reason} canUndo=${d.canUndo} canRedo=${d.canRedo}`);
  setMessage('info', `收到根网格 historychange：reason=${d.reason}，canUndo=${d.canUndo}，canRedo=${d.canRedo}（此时所有网格已恢复完毕）。`);
  refreshButtons();
  refreshBlockButtons();
});

// Gesture commits happen just after the grid event handlers; refresh on the next tick
// so the button states reflect the newly recorded step.
root.on('dragstop', () => window.setTimeout(() => { refreshButtons(); refreshBlockButtons(); }, 0));
root.on('resizestop', () => window.setTimeout(() => { refreshButtons(); refreshBlockButtons(); }, 0));

/* ------------------------------------------------------------------ */
/* deterministic blocker-retry scenario                                */
/* ------------------------------------------------------------------ */

setupBtn.addEventListener('click', () => {
  if (!xInA()) return;
  // One run() block = one history step composing removeWidget(false) + reparent + makeWidget.
  history.run(() => {
    subA.removeWidget(xEl, false);
    subB.el.appendChild(xEl);
    subB.makeWidget(xEl, { id: 'card-x', x: 0, y: 0, w: 3, h: 4 });
  });
  setMessage('info', '已通过 history.run() 把「卡片 X」从子网格 A 搬到 B（合成 1 步，目标里的 B-1 被碰撞推开也在同一步）。可点②制造阻挡，或直接撤销。');
  logLine('run(): transfer card-x subA -> subB');
  refreshButtons();
  refreshBlockButtons();
});

addBlockBtn.addEventListener('click', () => {
  if (!xInB() || qAtXSlot()) return;
  // Independent program placement (NOT wrapped in run) that occupies X's old slot in subA.
  subA.update(qEl, { x: 0, y: 0 });
  setMessage('info', '阻挡已放置：Q 被程序移到 X 在子网格 A 的原位置 (0,0)。现在点「撤销」会失败并保持整棵树不变。');
  logLine('blocker: q moved to (0,0) in subA');
  refreshBlockButtons();
});

clearBlockBtn.addEventListener('click', () => {
  if (!qAtXSlot()) return;
  subA.update(qEl, { x: 3, y: 0 });
  setMessage('ok', '阻挡已移开：Q 回到 (3,0)。现在再点「撤销」即可重试成功。');
  logLine('blocker cleared: q back to (3,0)');
  refreshBlockButtons();
});

refreshButtons();
refreshBlockButtons();
logLine('demo ready: history enabled on root grid');
