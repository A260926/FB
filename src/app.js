// 交互控制层：把 DOM 事件翻译成 core 的纯数据操作，再调用 render 重绘。
import {
  createState, addGlyph, moveGlyph, addCut, undoLastCut,
  evaluateCut, cutStatus, relocateCut, abandonCut,
  exportState, importState, defaultGlyphPosition, MODES,
} from './core.js';
import { GLYPHS, DESIGN_SIZE } from './glyphs.js';
import { renderSeal, renderPrint, renderComponents, clientToSvg } from './render.js';

const RES = 120;

export function mountApp(root) {
  const refs = {
    svg: root.querySelector('#seal-svg'),
    printCanvas: root.querySelector('#print-canvas'),
    compCanvas: root.querySelector('#components-canvas'),
    compCount: root.querySelector('#component-count'),
    glyphButtons: root.querySelector('#glyph-buttons'),
    toolMove: root.querySelector('#tool-move'),
    toolCarve: root.querySelector('#tool-carve'),
    widthSlider: root.querySelector('#cut-width'),
    widthValue: root.querySelector('#cut-width-value'),
    modeRed: root.querySelector('#mode-red'),
    modeWhite: root.querySelector('#mode-white'),
    undoBtn: root.querySelector('#undo-cut'),
    exportBtn: root.querySelector('#export-btn'),
    importFile: root.querySelector('#import-file'),
    resetBtn: root.querySelector('#reset-btn'),
    riskBanner: root.querySelector('#risk-banner'),
    mismatchPanel: root.querySelector('#mismatch-panel'),
    mismatchList: root.querySelector('#mismatch-list'),
    relocateAllBtn: root.querySelector('#relocate-all'),
    cutList: root.querySelector('#cut-list'),
  };

  let state = createState();
  let tool = 'carve';
  let drag = null; // 字形拖拽或走刀的临时状态

  // ---- 字形按钮 ----
  for (const glyph of Object.values(GLYPHS)) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.textContent = '加入 ' + glyph.name;
    btn.addEventListener('click', () => {
      addGlyph(state, glyph.id, defaultGlyphPosition(state.instances.length));
      renderAll();
    });
    refs.glyphButtons.appendChild(btn);
  }

  refs.toolMove.addEventListener('change', () => { if (refs.toolMove.checked) tool = 'move'; });
  refs.toolCarve.addEventListener('change', () => { if (refs.toolCarve.checked) tool = 'carve'; });
  refs.widthSlider.addEventListener('input', () => {
    refs.widthValue.textContent = refs.widthSlider.value;
  });
  refs.modeRed.addEventListener('change', () => { if (refs.modeRed.checked) { state.mode = MODES.RED; renderAll(); } });
  refs.modeWhite.addEventListener('change', () => { if (refs.modeWhite.checked) { state.mode = MODES.WHITE; renderAll(); } });

  refs.undoBtn.addEventListener('click', () => {
    undoLastCut(state); // 钤印图与连通块由栅格重算，撤刀即同步恢复
    renderAll();
  });
  refs.resetBtn.addEventListener('click', () => {
    if (state.instances.length || state.cuts.length) {
      if (!confirm('清空当前练习板上的全部字形与刀路？')) return;
    }
    state = createState();
    renderAll();
  });
  refs.exportBtn.addEventListener('click', doExport);
  refs.importFile.addEventListener('change', doImport);
  refs.relocateAllBtn.addEventListener('click', () => {
    for (const cut of [...state.cuts]) {
      if (cutStatus(state, cut) === 'mismatch') relocateCut(state, cut.id);
    }
    renderAll();
  });

  // ---- SVG 指针交互 ----
  refs.svg.addEventListener('pointerdown', onPointerDown);
  refs.svg.addEventListener('pointermove', onPointerMove);
  refs.svg.addEventListener('pointerup', onPointerUp);
  refs.svg.addEventListener('pointercancel', onPointerUp);

  function onPointerDown(e) {
    const p = clientToSvg(refs.svg, e.clientX, e.clientY);
    if (tool === 'move') {
      const glyphNode = e.target.closest('[data-kind="glyph"]');
      if (!glyphNode) return;
      const inst = state.instances.find((g) => g.id === glyphNode.dataset.id);
      if (!inst) return;
      drag = {
        kind: 'move',
        pointerId: e.pointerId,
        instanceId: inst.id,
        startPointer: p,
        startPosition: { ...inst.position },
      };
      refs.svg.setPointerCapture(e.pointerId);
    } else {
      drag = {
        kind: 'carve',
        pointerId: e.pointerId,
        from: p,
        to: p,
      };
      refs.svg.setPointerCapture(e.pointerId);
    }
  }

  function onPointerMove(e) {
    if (!drag || drag.pointerId !== e.pointerId) return;
    const p = clientToSvg(refs.svg, e.clientX, e.clientY);
    if (drag.kind === 'move') {
      const inst = state.instances.find((g) => g.id === drag.instanceId);
      if (!inst) return;
      const max = state.sealSize - DESIGN_SIZE;
      const next = {
        x: clampInt(drag.startPosition.x + (p.x - drag.startPointer.x), 0, max),
        y: clampInt(drag.startPosition.y + (p.y - drag.startPointer.y), 0, max),
      };
      moveGlyph(state, inst.id, next);
      renderAll(); // 已确认刀路保持原坐标，失配即时可见
    } else {
      drag.to = p;
      renderAll();
    }
  }

  function onPointerUp(e) {
    if (!drag || drag.pointerId !== e.pointerId) return;
    if (drag.kind === 'carve') {
      const moved = Math.hypot(drag.to.x - drag.from.x, drag.to.y - drag.from.y);
      if (moved >= 3) {
        addCut(state, {
          from: drag.from,
          to: drag.to,
          width: Number(refs.widthSlider.value),
        });
      }
    }
    drag = null;
    renderAll();
  }

  function clampInt(v, lo, hi) {
    return Math.max(lo, Math.min(hi, Math.round(v)));
  }

  // ---- 失配面板 ----
  function renderMismatchPanel() {
    const problems = state.cuts
      .map((cut) => ({ cut, status: cutStatus(state, cut) }))
      .filter(({ status }) => status !== 'anchored');
    refs.mismatchPanel.hidden = problems.length === 0;
    refs.relocateAllBtn.style.display = problems.some((p) => p.status === 'mismatch') ? '' : 'none';
    refs.mismatchList.innerHTML = '';
    for (const { cut, status } of problems) {
      const li = document.createElement('li');
      const label = document.createElement('span');
      label.textContent = '刀路 ' + cut.id +
        (status === 'orphan' ? '（字形已删除，仅可放弃）' : '（字形移动后刀路未跟随：失配）') +
        (cut.riskStrokeKeys.length ? ' · 含断笔风险' : '');
      li.appendChild(label);
      if (status === 'mismatch') {
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.textContent = '重新定位';
        btn.addEventListener('click', () => { relocateCut(state, cut.id); renderAll(); });
        li.appendChild(btn);
      }
      const drop = document.createElement('button');
      drop.type = 'button';
      drop.textContent = '放弃';
      drop.addEventListener('click', () => { abandonCut(state, cut.id); renderAll(); });
      li.appendChild(drop);
      refs.mismatchList.appendChild(li);
    }
  }

  function renderCutList() {
    refs.cutList.innerHTML = '';
    for (const cut of state.cuts) {
      const li = document.createElement('li');
      const status = cutStatus(state, cut);
      li.textContent = cut.id +
        ' 宽' + cut.width +
        (cut.riskStrokeKeys.length ? ' · 断笔风险×' + cut.riskStrokeKeys.length : '') +
        (status === 'mismatch' ? ' · 失配' : status === 'orphan' ? ' · 无归属' : ' · 已锚定');
      refs.cutList.appendChild(li);
    }
  }

  function renderRiskBanner() {
    if (drag && drag.kind === 'carve') {
      const width = Number(refs.widthSlider.value);
      const { riskStrokeKeys } = evaluateCut(state, drag.from, drag.to, width);
      if (riskStrokeKeys.length) {
        refs.riskBanner.hidden = false;
        refs.riskBanner.textContent = '断笔风险：这一刀跨过 ' + riskStrokeKeys.length + ' 条相邻细笔画，可能切断笔画。';
        return;
      }
    }
    refs.riskBanner.hidden = true;
    refs.riskBanner.textContent = '';
  }

  function renderAll() {
    const ui = { tool, preview: null };
    if (drag && drag.kind === 'carve') {
      const width = Number(refs.widthSlider.value);
      const { riskStrokeKeys } = evaluateCut(state, drag.from, drag.to, width);
      ui.preview = { from: drag.from, to: drag.to, width, riskStrokeKeys };
    }
    renderSeal(refs.svg, state, ui);
    renderPrint(refs.printCanvas, state, RES);
    const count = renderComponents(refs.compCanvas, state, RES);
    refs.compCount.textContent = String(count);
    refs.undoBtn.disabled = state.cuts.length === 0;
    renderRiskBanner();
    renderMismatchPanel();
    renderCutList();
  }

  // ---- 导入 / 导出 ----
  function doExport() {
    const blob = new Blob([exportState(state)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = 'seal-practice-' + new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-') + '.json';
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  }

  function doImport(e) {
    const file = e.target.files && e.target.files[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = () => {
      try {
        state = importState(String(reader.result));
        drag = null;
        refs.modeRed.checked = state.mode === MODES.RED;
        refs.modeWhite.checked = state.mode === MODES.WHITE;
        renderAll();
      } catch (err) {
        alert('无法打开练习文件：' + err.message);
      } finally {
        refs.importFile.value = '';
      }
    };
    reader.readAsText(file);
  }

  renderAll();
  return { getState: () => state };
}
