/*
 * Two-editor demo for the optional review-delete module.
 *
 * Editor A is the review-enabled editor (window.RDDemo.quillA / rdA).
 * Editor B is a plain Quill instance whose text-change Deltas are
 * forwarded into A through `rdA.applyExternalChange(delta)` — i.e. the
 * exact external `updateContents(delta, 'api')` entry point the module
 * maps pending ranges through.
 *
 * This file is plain browser JS against the UMD build
 * (`../../dist/dist/quill.js`, global `Quill`); no bundler required.
 */
(function () {
  'use strict';

  const Quill = window.Quill;
  const Delta = Quill.import('delta');

  // 1x1 transparent PNG as a data URL so the demo works fully offline and
  // exercises an inline embed inside the same paragraph as text.
  const PNG =
    'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==';

  const INITIAL_DOC = [
    {
      insert:
        '审阅删除示例：本段文字与内嵌图片在同一段落中共存，选中后按 Backspace 即可登记待审；',
    },
    { insert: { image: PNG } },
    { insert: ' 边界映射测试 ABCDEFGH。' },
    { insert: '\n' },
  ];

  const $ = (selector, root = document) => root.querySelector(selector);
  const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

  /* ----------------------------- event log ---------------------------- */

  const logEl = $('#event-log');
  const MAX_LOG = 80;

  function log(kind, message) {
    const li = document.createElement('li');
    li.className = `ev-${kind}`;
    const time = document.createElement('span');
    time.className = 'time';
    time.textContent = new Date().toLocaleTimeString('zh-CN', { hour12: false });
    const body = document.createElement('span');
    body.textContent = message;
    li.append(time, body);
    logEl.prepend(li);
    while (logEl.children.length > MAX_LOG) {
      logEl.lastElementChild.remove();
    }
  }

  $('#clear-log').addEventListener('click', () => {
    logEl.innerHTML = '';
  });

  /* ----------------------------- editors ------------------------------ */

  const quillA = new Quill('#editor-a', {
    theme: 'snow',
    modules: {
      history: { delay: 400, maxStack: 200 },
      'review-delete': { enabled: true },
    },
  });

  const quillB = new Quill('#editor-b', {
    theme: 'snow',
    modules: {
      history: { delay: 400, maxStack: 200 },
    },
  });

  quillA.setContents(INITIAL_DOC);
  quillB.setContents(INITIAL_DOC);
  quillA.history.clear();
  quillB.history.clear();

  const rdA = quillA.getModule('review-delete');

  log('info', '编辑器 A 已加载 review-delete 模块；编辑器 B 为外部变更源。');

  /* ------------------ forward B changes into A as API ----------------- */

  const syncToggle = $('#sync-toggle');
  quillB.on(Quill.events.TEXT_CHANGE, (delta) => {
    if (syncToggle.checked) {
      // External change entry point: source 'api' -> ranges are mapped,
      // never intercepted as user deletions.
      rdA.applyExternalChange(delta);
    }
  });

  /* --------------------------- toolbars ------------------------------- */

  function wireFormatToolbar(quill, toolbarId) {
    const buttons = $$(`#${toolbarId} [data-format]`);
    buttons.forEach((button) => {
      button.addEventListener('click', () => {
        const format = button.dataset.format;
        quill.focus();
        const active = button.classList.contains('ql-active');
        quill.format(format, !active, Quill.sources.USER);
      });
    });
    quill.on(Quill.events.SELECTION_CHANGE, (range) => {
      if (!range) return;
      const formats = quill.getFormat(range);
      buttons.forEach((button) => {
        button.classList.toggle('ql-active', !!formats[button.dataset.format]);
      });
    });
  }

  wireFormatToolbar(quillA, 'toolbar-a');
  wireFormatToolbar(quillB, 'toolbar-b');

  function insertImage(quill) {
    const range = quill.getSelection();
    const index = range ? range.index : quill.getLength() - 1;
    quill.insertEmbed(index, 'image', PNG, Quill.sources.USER);
    quill.setSelection(index + 1, 0, Quill.sources.SILENT);
    log('info', `在 index=${index} 插入了内嵌图片（${quill === quillA ? 'A' : 'B'}）。`);
  }

  $('#insert-image-a').addEventListener('click', () => insertImage(quillA));
  $('#insert-image-b').addEventListener('click', () => insertImage(quillB));

  $('#stage-selection').addEventListener('click', () => {
    const range = quillA.getSelection();
    if (!range || range.length === 0) {
      log('info', '请先在编辑器 A 中选中一段文字或内嵌对象。');
      quillA.focus();
      return;
    }
    const item = rdA.stageRange(range.index, range.length);
    log('stage', `API stageRange [${range.index}, ${range.index + range.length}) -> ${item.id}`);
  });

  /* ------------------------- enable toggle ---------------------------- */

  const enableToggle = $('#enable-toggle');
  enableToggle.addEventListener('change', () => {
    rdA.enable(enableToggle.checked);
    document.body.classList.toggle('review-disabled', !enableToggle.checked);
    log(
      'info',
      enableToggle.checked
        ? '审阅拦截已开启：用户删除将登记为待审区间。'
        : '审阅拦截已关闭：删除恢复 Quill 原生行为（已有待审区间仍保留并继续映射）。',
    );
  });

  /* --------------------------- review panel --------------------------- */

  const reviewList = $('#review-list');
  const reviewCount = $('#review-count');
  let highlightEnabled = true;
  const highlightToggle = $('#highlight-toggle');
  highlightToggle.addEventListener('click', () => {
    highlightEnabled = !highlightEnabled;
    highlightToggle.textContent = `高亮联动：${highlightEnabled ? '开' : '关'}`;
    if (!highlightEnabled) rdA.highlight(null);
  });

  function snippetFor(item) {
    const texts = item.segments.map((segment) => {
      const text = quillA.getText(segment.start, segment.end - segment.start);
      return text.replace(/\n/g, '⏎');
    });
    return texts.join(' … ').slice(0, 80) || '(内嵌对象)';
  }

  function renderReview() {
    const items = rdA.getItems();
    reviewCount.textContent = String(items.length);
    if (items.length === 0) {
      reviewList.innerHTML =
        '<li class="review-empty">暂无待审区间 —— 在编辑器 A 中选中文字/图片后按 Backspace / Delete，或粘贴替换选区。</li>';
      return;
    }
    reviewList.innerHTML = '';
    items.forEach((item) => {
      const li = document.createElement('li');
      li.className = 'review-item';
      li.dataset.id = item.id;

      const id = document.createElement('span');
      id.className = 'rid';
      id.textContent = item.id;

      const snippet = document.createElement('span');
      snippet.className = 'snippet';
      snippet.textContent = snippetFor(item);
      snippet.title = snippetFor(item);

      const coords = document.createElement('span');
      coords.className = 'coords';
      coords.textContent = item.segments
        .map((s) => `[${s.start},${s.end})`)
        .join(' ');

      const actions = document.createElement('span');
      actions.className = 'item-actions';
      const acceptBtn = document.createElement('button');
      acceptBtn.type = 'button';
      acceptBtn.className = 'btn btn-small btn-primary';
      acceptBtn.textContent = '接受';
      acceptBtn.addEventListener('click', () => {
        rdA.accept(item.id);
        log('accept', `接受 ${item.id}：已真正删除标记内容。`);
      });
      const rejectBtn = document.createElement('button');
      rejectBtn.type = 'button';
      rejectBtn.className = 'btn btn-small';
      rejectBtn.textContent = '拒绝';
      rejectBtn.addEventListener('click', () => {
        rdA.reject(item.id);
        log('reject', `拒绝 ${item.id}：标记已移除，内容恢复普通状态。`);
      });
      actions.append(acceptBtn, rejectBtn);

      li.append(id, snippet, coords, actions);
      li.addEventListener('click', (event) => {
        if (event.target.closest('button')) return;
        if (!highlightEnabled) return;
        $$('.review-item', reviewList).forEach((row) =>
          row.classList.toggle('active', row.dataset.id === item.id),
        );
        rdA.highlight(item.id);
      });
      reviewList.appendChild(li);
    });
  }

  $('#accept-all').addEventListener('click', () => {
    const results = rdA.acceptAll();
    results.forEach(({ id }) => log('accept', `全部接受：${id}`));
  });

  $('#reject-all').addEventListener('click', () => {
    const results = rdA.rejectAll();
    results.forEach(({ id }) => log('reject', `全部拒绝：${id}`));
  });

  rdA.on((payload) => {
    renderReview();
    scheduleExport();
    if (payload.type === 'stage' && payload.item) {
      log(
        'stage',
        `登记待审 ${payload.item.id}，区间 ${payload.item.segments
          .map((s) => `[${s.start},${s.end})`)
          .join(' ')}。`,
      );
    }
  });

  renderReview();

  /* ----------------------------- export ------------------------------- */

  const exportView = $('#export-view');
  const autoExport = $('#auto-export');
  let exportKind = 'review';
  let exportScheduled = false;

  function renderExport() {
    let text;
    if (exportKind === 'review') {
      text = JSON.stringify(rdA.exportReview(), null, 2);
    } else if (exportKind === 'delta') {
      text = JSON.stringify(rdA.exportDelta().ops, null, 2);
    } else {
      text = JSON.stringify(rdA.exportCleanDelta().ops, null, 2);
    }
    exportView.textContent = text;
  }

  function scheduleExport() {
    if (!autoExport.checked || exportScheduled) return;
    exportScheduled = true;
    requestAnimationFrame(() => {
      exportScheduled = false;
      renderExport();
    });
  }

  $$('.tab').forEach((tab) => {
    tab.addEventListener('click', () => {
      $$('.tab').forEach((t) => t.classList.remove('active'));
      tab.classList.add('active');
      exportKind = tab.dataset.export;
      renderExport();
    });
  });
  $('#refresh-export').addEventListener('click', renderExport);
  autoExport.addEventListener('change', renderExport);
  renderExport();

  /* -------------------- scripted interleaving demo --------------------- */

  const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  $('#scripted-interleave').addEventListener('click', async () => {
    const btn = $('#scripted-interleave');
    btn.disabled = true;
    try {
      log('info', '脚本：把 A/B 重置为受控文档 "ABCDEFGH"（B 的 setContents 同样经转发进入 A）。');
      const controlled = [
        { insert: 'ABCDEFGH' },
        { insert: '\n' },
      ];
      quillB.setContents(controlled);
      await wait(250);

      const item1 = rdA.stageRange(1, 2); // [1,3) "BC"
      const item2 = rdA.stageRange(6, 2); // [6,8) "GH"
      log('stage', `脚本：A 中登记两个不相邻区间 ${item1.id}=[1,3)、${item2.id}=[6,8)。`);
      await wait(400);

      log('info', '脚本：B 在位置 0 插入 "XX"（外部插入，A 区间整体右移）。');
      quillB.insertText(0, 'XX', Quill.sources.USER);
      await wait(400);

      log('info', '脚本：B 在第一个区间新的左边界处插入 "Q"（左闭规则：插入归属外侧）。');
      quillB.insertText(3, 'Q', Quill.sources.USER);
      await wait(400);

      log('info', '脚本：B 对第一个区间内容加粗（外部格式化，位置不变、标记保留）。');
      quillB.formatText(4, 2, 'bold', true, Quill.sources.USER);
      await wait(400);

      log('info', '脚本：B 删除两个区间之间的空隙 "CDE"，两个区间位置靠近但 id 不同、不合并。');
      quillB.deleteText(2, 3, Quill.sources.USER);
      await wait(500);

      const items = rdA.getItems();
      log(
        'info',
        `脚本完成：A 仍有 ${items.length} 个独立待审项：` +
          items
            .map((i) => `${i.id}@${i.segments.map((s) => `[${s.start},${s.end})`).join('/')}`)
            .join('；'),
      );
      log('info', '现在可在左侧面板分别接受/拒绝，或按 Ctrl/Cmd+Z 观察撤销链中光标与标记一起恢复。');
    } catch (error) {
      log('info', `脚本出错：${error && error.message ? error.message : error}`);
      throw error;
    } finally {
      btn.disabled = false;
    }
  });

  /* ------------------------- test/automation hook --------------------- */

  window.RDDemo = {
    Quill,
    Delta,
    PNG,
    quillA,
    quillB,
    rdA,
    log,
    renderReview,
    renderExport,
    wait,
  };
})();
