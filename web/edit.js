/* 问题图编辑器：卡片/分支/能力点/耗时/等价组的增删改，保存到服务端（对新会话生效） */
(function () {
  'use strict';
  const { esc, getGraph, putGraph, resetGraph, toast, confirm } = window.EXAM;
  const cardListEl = document.getElementById('cardList');
  const editorEl = document.getElementById('editor');
  const compListEl = document.getElementById('compList');
  const bannerEl = document.getElementById('banner');
  const $ = id => document.getElementById(id);

  let graph = null;
  let selectedId = null;

  function showBanner(type, msg) {
    bannerEl.innerHTML = '<div class="save-banner ' + type + '">' + esc(msg) + '</div>';
    if (type === 'ok') setTimeout(() => { bannerEl.innerHTML = ''; }, 5000);
  }

  function selectedCard() {
    return graph.cards.find(c => c.id === selectedId) || null;
  }

  function renderCardList() {
    cardListEl.innerHTML = graph.cards.map(c =>
      '<button class="card-list-item ' + (c.id === selectedId ? 'selected' : '') +
      '" data-card="' + esc(c.id) + '" type="button">' +
      '<span class="cl-id">' + esc(c.code || c.id) + (c.id === graph.root ? ' ★' : '') + '</span>' +
      '<span class="cl-title">' + esc(c.title || '（未命名）') + '</span>' +
      '<span class="tag gray">' + c.edges.length + ' 支</span></button>').join('');
  }

  function renderCompList() {
    compListEl.innerHTML = graph.competencies.map((c, i) =>
      '<div class="comp-edit-row">' +
      '<span class="form-input" style="background:#f8fafc;font-family:var(--mono);font-size:12px">' + esc(c.id) + '</span>' +
      '<input data-comp-name="' + i + '" value="' + esc(c.name) + '" placeholder="能力点名称">' +
      '<input data-comp-desc="' + i + '" value="' + esc(c.desc || '') + '" placeholder="能力点说明（可选）">' +
      '<button class="btn sm danger" data-comp-del="' + i + '" type="button">删</button></div>').join('');
    compListEl.querySelectorAll('[data-comp-name]').forEach(inp => {
      inp.addEventListener('input', () => { graph.competencies[+inp.dataset.compName].name = inp.value; });
    });
    compListEl.querySelectorAll('[data-comp-desc]').forEach(inp => {
      inp.addEventListener('input', () => { graph.competencies[+inp.dataset.compDesc].desc = inp.value; });
    });
    compListEl.querySelectorAll('[data-comp-del]').forEach(btn => {
      btn.addEventListener('click', async () => {
        const i = +btn.dataset.compDel;
        const c = graph.competencies[i];
        const used = graph.cards.some(card => card.covers.includes(c.id));
        const msg = used
          ? '能力点「' + c.name + '」仍被卡片关联，删除后保存会被校验拒绝。确定删除？'
          : '确定删除能力点「' + c.name + '」？';
        if (!(await confirm(msg))) return;
        graph.competencies.splice(i, 1);
        renderCompList(); renderEditor();
      });
    });
  }

  function equivGroupOptions() {
    const groups = Array.from(new Set(graph.cards.map(c => c.equivGroup).filter(Boolean)));
    return '<datalist id="equivGroups">' + groups.map(g => '<option value="' + esc(g) + '"></option>').join('') + '</datalist>';
  }

  function renderEditor() {
    const c = selectedCard();
    if (!c) { editorEl.innerHTML = '<div class="empty-hint">请选择或新增一张卡片</div>'; return; }
    const rootOptions = graph.cards.map(x =>
      '<option value="' + esc(x.id) + '" ' + (x.id === graph.root ? 'selected' : '') + '>' +
      esc(x.id + ' ' + x.title) + '</option>').join('');
    const targetOptions = current => graph.cards
      .filter(x => x.id !== c.id)
      .map(x => '<option value="' + esc(x.id) + '" ' + (x.id === current ? 'selected' : '') + '>' +
        esc((x.code || x.id) + ' ' + x.title) + '</option>').join('');

    editorEl.innerHTML =
      '<div class="editor-actions">' +
      '<button class="btn sm ' + (c.id === graph.root ? '' : 'primary') + '" id="btnSetRoot" type="button">' +
      (c.id === graph.root ? '★ 当前起始卡' : '设为起始卡') + '</button>' +
      '<button class="btn sm danger" id="btnDelCard" type="button">删除本卡</button>' +
      '<span class="muted" style="align-self:center">卡片 ID 固定为 <b style="font-family:var(--mono)">' + esc(c.id) + '</b>（分支引用以此为准）</span>' +
      '</div>' +
      '<div class="form-grid">' +
      '<div class="form-field"><label>图标题</label><input class="form-input" id="fGraphTitle" value="' + esc(graph.title) + '"></div>' +
      '<div class="form-field"><label>起始卡 root</label><select class="form-input" id="fRoot">' + rootOptions + '</select></div>' +
      '<div class="form-field"><label>卡片编号（大屏角标，可改）</label><input class="form-input" id="fCode" value="' + esc(c.code || '') + '" placeholder="如 Q01"></div>' +
      '<div class="form-field"><label>预计耗时（秒）</label><input class="form-input" id="fEst" type="number" min="0" step="10" value="' + c.estSec + '"></div>' +
      '<div class="form-field full"><label>卡片标题</label><input class="form-input" id="fTitle" value="' + esc(c.title) + '"></div>' +
      '<div class="form-field full"><label>题面（大屏只显示这部分与标题）</label><textarea id="fStem" rows="3">' + esc(c.stem) + '</textarea></div>' +
      '<div class="form-field full"><label>教员引导提示（仅控制台可见）</label><textarea id="fHint" rows="2">' + esc(c.hint || '') + '</textarea></div>' +
      '<div class="form-field"><label>等价追问组（同组卡片不计重复覆盖，留空=非等价）</label>' +
      '<input class="form-input" id="fEquiv" list="equivGroups" value="' + esc(c.equivGroup || '') + '" placeholder="如 EQ-EMERG">' + equivGroupOptions() + '</div>' +
      '<div class="form-field"><label>关联能力点（本卡回答可提供证据的点）</label>' +
      '<div style="display:flex;flex-wrap:wrap;gap:6px;padding-top:2px">' +
      graph.competencies.map(cp =>
        '<label class="tag ' + ({ C_SAFE: 'safe', C_DIAG: 'diag', C_OPS: 'ops', C_METER: 'meter', C_EMERG: 'emerg', C_DOC: 'doc' }[cp.id] || 'gray') +
        '" style="cursor:pointer;padding:5px 10px;font-size:12.5px">' +
        '<input type="checkbox" data-cover="' + esc(cp.id) + '" ' + (c.covers.includes(cp.id) ? 'checked' : '') +
        ' style="margin-right:5px;accent-color:var(--brand)">' + esc(cp.name) + '</label>').join('') +
      '</div></div>' +
      '<div class="form-field full"><label>分支（指向可追问的下一张卡）</label>' +
      '<div id="edgeRows"></div>' +
      '<button class="btn sm" id="btnAddEdge" type="button">＋ 添加分支</button></div>' +
      '</div>';

    // 字段绑定（直接写回工作图对象）
    $('#fGraphTitle').addEventListener('input', e => { graph.title = e.target.value; });
    $('#fRoot').addEventListener('change', e => { graph.root = e.target.value; renderCardList(); });
    $('#fCode').addEventListener('input', e => { c.code = e.target.value; renderCardList(); });
    $('#fTitle').addEventListener('input', e => { c.title = e.target.value; renderCardList(); });
    $('#fStem').addEventListener('input', e => { c.stem = e.target.value; });
    $('#fHint').addEventListener('input', e => { c.hint = e.target.value; });
    $('#fEst').addEventListener('input', e => { c.estSec = Math.max(0, parseInt(e.target.value, 10) || 0); });
    $('#fEquiv').addEventListener('input', e => { c.equivGroup = e.target.value.trim(); });
    editorEl.querySelectorAll('[data-cover]').forEach(cb => {
      cb.addEventListener('change', () => {
        const id = cb.dataset.cover;
        const i = c.covers.indexOf(id);
        if (cb.checked && i < 0) c.covers.push(id);
        if (!cb.checked && i >= 0) c.covers.splice(i, 1);
      });
    });
    $('#btnSetRoot').addEventListener('click', () => { graph.root = c.id; renderCardList(); renderEditor(); toast('起始卡已设为 ' + c.id); });
    $('#btnDelCard').addEventListener('click', deleteSelectedCard);
    $('#btnAddEdge').addEventListener('click', () => {
      const other = graph.cards.find(x => x.id !== c.id);
      c.edges.push({ to: other ? other.id : '', label: '新分支' });
      renderEdgeRows();
    });
    renderEdgeRows(targetOptions);
  }

  function renderEdgeRows(targetOptions) {
    const c = selectedCard();
    const box = document.getElementById('edgeRows');
    if (!box) return;
    box.innerHTML = c.edges.map((e, i) =>
      '<div class="edge-row">' +
      '<select data-edge-to="' + i + '">' +
      graph.cards.filter(x => x.id !== c.id).map(x =>
        '<option value="' + esc(x.id) + '" ' + (x.id === e.to ? 'selected' : '') + '>' +
        esc((x.code || x.id) + ' ' + x.title) + '</option>').join('') +
      (e.to === c.id || !graph.cards.find(x => x.id === e.to) ? '<option value="' + esc(e.to) + '" selected>' + esc(e.to) + '（无效）</option>' : '') +
      '</select>' +
      '<input data-edge-label="' + i + '" value="' + esc(e.label) + '" placeholder="分支文案，如：追问异常现象">' +
      '<button class="btn sm danger" data-edge-del="' + i + '" type="button">删除</button></div>').join('');
    box.querySelectorAll('[data-edge-to]').forEach(sel => {
      sel.addEventListener('change', () => { c.edges[+sel.dataset.edgeTo].to = sel.value; renderCardList(); });
    });
    box.querySelectorAll('[data-edge-label]').forEach(inp => {
      inp.addEventListener('input', () => { c.edges[+inp.dataset.edgeLabel].label = inp.value; });
    });
    box.querySelectorAll('[data-edge-del]').forEach(btn => {
      btn.addEventListener('click', () => { c.edges.splice(+btn.dataset.edgeDel, 1); renderEdgeRows(); renderCardList(); });
    });
  }

  async function deleteSelectedCard() {
    const c = selectedCard();
    if (!c) return;
    if (!(await confirm('确定删除卡片 ' + c.id + '「' + c.title + '」？所有指向它的分支也会一并移除。'))) return;
    graph.cards = graph.cards.filter(x => x.id !== c.id);
    graph.cards.forEach(x => { x.edges = x.edges.filter(e => e.to !== c.id); });
    if (graph.root === c.id) graph.root = graph.cards.length ? graph.cards[0].id : '';
    selectedId = graph.root || (graph.cards[0] && graph.cards[0].id) || null;
    renderAll();
    toast('已删除（保存后生效）', 'warn');
  }

  function addCard() {
    const nums = graph.cards.map(c => {
      const m = /^Q(\d+)$/.exec(c.id);
      return m ? parseInt(m[1], 10) : 0;
    });
    let n = Math.max(0, ...nums) + 1;
    let id = 'Q' + String(n).padStart(2, '0');
    while (graph.cards.some(c => c.id === id)) { n++; id = 'Q' + String(n).padStart(2, '0'); }
    const firstComp = graph.competencies[0] ? graph.competencies[0].id : '';
    graph.cards.push({
      id, code: id, title: '新问题卡', stem: '请填写题面……', hint: '',
      estSec: 120, covers: firstComp ? [firstComp] : [], equivGroup: '', edges: []
    });
    selectedId = id;
    renderAll();
    showBanner('ok', '已新增卡片 ' + id + '，编辑后请点「保存图」。');
  }

  function renderAll() { renderCardList(); renderEditor(); renderCompList(); }

  // ---------- 顶部操作 ----------
  document.getElementById('btnAddCard').addEventListener('click', addCard);

  document.getElementById('btnAddComp').addEventListener('click', () => {
    let n = graph.competencies.length + 1;
    let id = 'C_NEW_' + n;
    while (graph.competencies.some(c => c.id === id)) { n++; id = 'C_NEW_' + n; }
    graph.competencies.push({ id, name: '新能力点', desc: '' });
    renderCompList();
    renderEditor();
  });

  document.getElementById('btnSave').addEventListener('click', async () => {
    const btn = document.getElementById('btnSave');
    btn.disabled = true;
    try {
      const saved = await putGraph(graph);
      graph = saved;
      showBanner('ok', '✅ 问题图已保存并通过校验（' + graph.cards.length + ' 张卡、' +
        graph.competencies.length + ' 个能力点）。新建会话将使用此图；已保存的旧会话仍使用各自的图快照。');
      renderAll();
      toast('问题图保存成功', 'success');
    } catch (e) {
      showBanner('err', '❌ 保存被拒绝，请按以下校验信息修改：\n' + e.message);
      toast('图校验未通过', 'error');
    } finally {
      btn.disabled = false;
    }
  });

  document.getElementById('btnReset').addEventListener('click', async () => {
    if (!(await confirm('恢复为内置的十二卡演示图？当前未保存的编辑和已保存的编辑图都会被重置。'))) return;
    try {
      graph = await resetGraph();
      selectedId = graph.root;
      renderAll();
      showBanner('ok', '已恢复内置十二卡演示图。');
      toast('已恢复十二卡演示', 'success');
    } catch (e) { toast('重置失败：' + e.message, 'error'); }
  });

  document.getElementById('btnExport').addEventListener('click', () => {
    const blob = new Blob([JSON.stringify(graph, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url; a.download = 'question-graph.json';
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  });

  document.getElementById('fileImport').addEventListener('change', async e => {
    const file = e.target.files && e.target.files[0];
    if (!file) return;
    try {
      const text = await file.text();
      const parsed = JSON.parse(text);
      if (!parsed || !Array.isArray(parsed.cards) || !Array.isArray(parsed.competencies)) {
        throw new Error('文件不是有效的问题图（需要 cards 与 competencies 数组）');
      }
      graph = parsed;
      selectedId = graph.root && graph.cards.some(c => c.id === graph.root) ? graph.root : (graph.cards[0] && graph.cards[0].id);
      renderAll();
      showBanner('ok', '已导入「' + file.name + '」到编辑器，检查无误后点「保存图」生效。');
    } catch (err) {
      showBanner('err', '导入失败：' + err.message);
    } finally {
      e.target.value = '';
    }
  });

  cardListEl.addEventListener('click', e => {
    const item = e.target.closest('[data-card]');
    if (!item) return;
    selectedId = item.dataset.card;
    renderCardList();
    renderEditor();
  });

  // ---------- 载入 ----------
  getGraph().then(g => {
    graph = g;
    selectedId = g.root && g.cards.some(c => c.id === g.root) ? g.root : (g.cards[0] && g.cards[0].id);
    renderAll();
  }).catch(e => {
    editorEl.innerHTML = '<div class="save-banner err">无法加载问题图：' + esc(e.message) +
      '<br>请确认 Go 服务已启动（在项目根目录运行 <code>go run .</code>）。</div>';
  });
})();
