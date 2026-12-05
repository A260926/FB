/*!
 * 应用控制器：把 core（状态/优先级/奇偶/历史）、SvgView、MoleculeGL 与页面 UI 接线。
 * 关键不变量：
 *  - 所有结构/交换/示例操作都经 History.commit 产生完整快照（稳定原子 ID 原样保留）；
 *  - 撤销/重做/回放只是游标移动到历史快照，分析结果由快照重算，绝不重新编号猜测；
 *  - 相机参数 cam 是独立视图状态，不进入分子状态、不进入历史。
 */
(function () {
  'use strict';
  const C = window.StereoCore;
  const ST = window.StereoScenarios;
  const SelfTest = window.StereoSelfTest;
  const $ = (id) => document.getElementById(id);

  /* ================= 全局状态 ================= */
  let history = new C.History(C.buildPresetState('four'), '初始示例：四个不同取代基（乳酸型）');
  let selection = { slot: 3, atomId: history.state.slots[3].graph.rootId };
  let currentPreset = 'four';
  let showIds = false;
  let playing = false;
  let playTimer = null;
  let lastAnalysis = null;
  let swapChoice = { a: 0, b: 1 };

  // 两个 WebGL 视图共享同一相机（镜像画面联动旋转）
  const cam = { yaw: 0.62, pitch: 0.30, dist: 9.6, auto: false };

  const toastEl = $('toast');
  let toastTimer = null;
  function toast(msg) {
    toastEl.textContent = msg;
    toastEl.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => toastEl.classList.remove('show'), 2600);
  }

  /* ================= 视图初始化 ================= */
  const svgView = new window.SvgView($('svg'), {
    onSelect(slot, atomId) { selection = { slot, atomId }; refresh(); },
    onSelectCenter() { selection = { slot: null, atomId: null }; refresh(); }
  });

  const glLabels = $('gl-labels');
  const labelEls = [0, 1, 2, 3].map((i) => {
    const d = document.createElement('div');
    d.className = 'gl-slot-label';
    d.addEventListener('click', () => {
      selection = { slot: i, atomId: history.state.slots[i].graph.rootId };
      refresh();
    });
    glLabels.appendChild(d);
    return d;
  });

  const glMain = new window.MoleculeGL($('gl-main'), {
    camera: cam,
    autoDriver: true,
    onPick(ref) {
      if (ref.slot < 0) { selection = { slot: null, atomId: null }; }
      else { selection = { slot: ref.slot, atomId: ref.atomId }; }
      refresh();
    },
    onFrame: updateGlLabels
  });
  const glMirror = new window.MoleculeGL($('gl-mirror'), { camera: cam, mirrored: true });

  /* ================= 提交操作 ================= */
  function stopPlay() {
    playing = false;
    if (playTimer) { clearInterval(playTimer); playTimer = null; }
    const btn = $('btn-play');
    if (btn) btn.textContent = '▶ 自动回放';
  }

  function commit(label, kind, mutator, after) {
    stopPlay();
    const entry = history.commit(label, kind, mutator);
    if (entry.data && entry.data.select) {
      selection = { slot: entry.data.select.slot, atomId: entry.data.select.atomId };
    }
    if (after) after(entry);
    normalizeSelection();
    refresh();
  }

  function normalizeSelection() {
    if (!selection || selection.slot == null) return;
    const slot = history.state.slots[selection.slot];
    if (!slot) { selection = { slot: 3, atomId: history.state.slots[3].graph.rootId }; return; }
    const g = slot.graph;
    if (!g.rootId) { selection = { slot: null, atomId: null }; return; }
    if (!selection.atomId || !C.findAtom(g, selection.atomId)) selection.atomId = g.rootId;
  }

  function loadPreset(id) {
    const preset = C.PRESETS[id];
    if (!preset) return;
    currentPreset = id;
    document.querySelectorAll('.example-btn').forEach((b) => b.classList.toggle('active', b.dataset.preset === id));
    commit('载入示例：' + preset.title, 'preset', (s) => {
      const fresh = C.buildPresetState(id);
      Object.keys(s).forEach((k) => { delete s[k]; });
      Object.assign(s, fresh);
      return { preset: id };
    }, () => {
      // 在 commit 的最终刷新前选中原子最多的槽位，保证面板/高亮与选择一致
      let best = 0, bestN = -1;
      history.state.slots.forEach((sl, i) => { if (sl.graph.atoms.length > bestN) { bestN = sl.graph.atoms.length; best = i; } });
      selection = { slot: best, atomId: history.state.slots[best].graph.rootId };
    });
  }

  function loadHistory(h, msg) {
    stopPlay();
    history = h;
    normalizeSelection();
    const best = history.state.slots.reduce((bi, sl, i, arr) =>
      sl.graph.atoms.length > arr[bi].graph.atoms.length ? i : bi, 0);
    selection = { slot: best, atomId: history.state.slots[best].graph.rootId };
    refresh();
    if (msg) toast(msg);
  }

  /* ================= 渲染：配置判定 ================= */
  function renderConfig(state, an) {
    const panel = $('config-panel');
    if (an.chiral) {
      const rankSlot = [0, 1, 2, 3].map((r) => an.order.find((s) => an.ranks[s] === r + 1));
      const r4Slot = rankSlot[3];
      const dirWord = an.orientation < 0 ? '顺时针' : '逆时针';
      const letterCls = an.label === 'R' ? 'R' : 'S';
      const rows = rankSlot.map((slotIdx, r) => {
        const rankColor = C.RANK_COLORS[r];
        const nick = state.slots[slotIdx].nick || ('槽' + (slotIdx + 1));
        return '<div class="rank-row"><span class="rk" style="background:' + rankColor + '">' + (r + 1) +
          '</span><span class="rr-slot">槽' + '①②③④'[slotIdx] + '</span>' +
          '<span class="rr-nick">' + esc(nick) + '</span></div>';
      }).join('');
      panel.innerHTML =
        '<div class="config-hero">' +
          '<div class="config-letter ' + letterCls + '">' + an.label + '</div>' +
          '<div class="config-text">' +
            '<div class="cfg-title">当前构型：' + an.label + '（' + (an.label === 'R' ? '右' : '左') + '旋）</div>' +
            '<p>最低优先级为 <b>槽' + '①②③④'[r4Slot] + ' · ' + esc(state.slots[r4Slot].nick || '取代基') +
            '</b>；把它转到远离观察者后，1→2→3 的投影为<b>' + dirWord + '</b>，故判 ' + an.label + '。</p>' +
          '</div>' +
        '</div>' +
        '<div class="rank-order">' + rows + '</div>' +
        '<div class="config-invariant">🔒 旋转相机 / 整体转动是刚性变换，<b>' + an.label + ' 不变</b>；' +
        '在下方交换两个不同取代基（奇置换）后，标记将翻转为 <b>' + (an.label === 'R' ? 'S' : 'R') + '</b>。</div>';
      const badge = $('gl-badge');
      badge.textContent = an.label;
      badge.className = 'gl-badge ' + letterCls;
    } else {
      const group = an.tieGroups[0] || [];
      const desc = group.length
        ? '槽' + group.map((i) => '①②③④'[i]).join(' 与 槽') + ' 的两个取代基逐层签名完全相同（' +
          esc(state.slots[group[0]].nick || '相同取代基') + '），优先级并列。'
        : '存在空槽或优先级并列。';
      panel.innerHTML =
        '<div class="config-hero">' +
          '<div class="config-letter none">无<br>手性</div>' +
          '<div class="config-text">' +
            '<div class="cfg-title">中心碳不是手性中心</div>' +
            '<p>' + desc + ' R/S 标记已取消；此时交换这两支也不会产生构型变化。</p>' +
          '</div>' +
        '</div>' +
        '<div class="config-invariant">🧭 可旋转模型观察：四个方向中存在等价取代基，四面体排列无法区分出一对对映体。</div>';
      const badge = $('gl-badge');
      badge.textContent = '无手性';
      badge.className = 'gl-badge none';
    }

    // 镜像徽章
    const am = C.analyze(state, { mirror: true });
    const ml = $('mirror-label');
    if (am.chiral) {
      ml.innerHTML = '镜像构型：<b style="color:' + (am.label === 'R' ? 'var(--r)' : 'var(--s)') + '">' + am.label + '</b>' +
        '（原构型 ' + (an.chiral ? an.label : '—') + '）';
      $('mirror-note').innerHTML = '反射是行列式为 −1 的变换，奇偶翻转：原图 <b>' + an.label +
        '</b> ↔ 镜像 <b>' + am.label + '</b>。两画面共用同一相机，拖动可同步旋转对照。';
    } else {
      ml.textContent = '镜像：仍无手性标记';
      $('mirror-note').textContent = '两支相同导致中心碳非手性，镜像与原图可重合，不产生 R/S 对立。';
    }
  }

  /* ================= 渲染：逐层解释 ================= */
  function zChip(entry) {
    const meta = C.ELEMENTS[entry.element];
    const light = ['H', 'S'].includes(entry.element);
    const title = entry.duplicate ? '键级展开的副本原子（Z=' + entry.z + '）' : ('原子序数 Z=' + entry.z);
    return '<span class="z-chip' + (light ? ' light' : '') + '" style="background:' + meta.color + '" title="' + title + '">' +
      entry.element + '<i>' + entry.z + '</i></span>';
  }

  function renderTrace(state, an) {
    const box = $('trace-panel');
    const cards = an.order.map((slotIdx) => {
      const t = an.traces[slotIdx].trace;
      const rank = an.ranks[slotIdx];
      const tied = an.tiedWith[slotIdx].length > 0;
      const color = tied ? '#868e96' : C.RANK_COLORS[rank - 1];
      const nick = state.slots[slotIdx].nick || ('槽' + (slotIdx + 1));
      const layersHtml = t.layers.map((l) =>
        '<div class="layer-row"><span class="layer-name">L' + l.depth + '</span>' +
        l.entries.map(zChip).join('') + '</div>').join('');
      return '<div class="trace-card' + (tied ? ' tied' : '') + '">' +
        '<div class="trace-head">' +
          '<span class="trace-rank" style="background:' + color + '">' + (tied ? '=' : rank) + '</span>' +
          '<span class="trace-title">槽' + '①②③④'[slotIdx] + ' · ' + esc(nick) + '</span>' +
          '<span class="trace-canon" title="忽略原子 ID 的规范结构键">' + esc(an.traces[slotIdx].canon.length > 46 ? an.traces[slotIdx].canon.slice(0, 46) + '…' : an.traces[slotIdx].canon) + '</span>' +
        '</div>' + layersHtml + '</div>';
    });

    const notes = an.comparisons.map((cp) => {
      const hiNick = state.slots[cp.higherSlot].nick || ('槽' + (cp.higherSlot + 1));
      const loNick = state.slots[cp.lowerSlot].nick || ('槽' + (cp.lowerSlot + 1));
      if (cp.tied) {
        return '<div class="compare-note tie">⚖️ 优先级 ' + an.ranks[cp.higherSlot] +
          ' 槽' + '①②③④'[cp.higherSlot] + '（' + esc(hiNick) + '）与 槽' + '①②③④'[cp.lowerSlot] +
          '（' + esc(loNick) + '）<b>逐层签名完全相同 → 并列</b>，手性标记取消。</div>';
      }
      const d = cp.decisive;
      return '<div class="compare-note decide">🔎 槽' + '①②③④'[cp.higherSlot] + '（' + esc(hiNick) + '，优先级 ' +
        an.ranks[cp.higherSlot] + '）对 槽' + '①②③④'[cp.lowerSlot] + '（' + esc(loNick) + '，优先级 ' +
        an.ranks[cp.lowerSlot] + '）：前 ' + d.layer + ' 层相同，<b>L' + d.layer + ' 第 ' + d.position +
        ' 位</b>首次差异 —— Z=<b>' + d.a + '</b> 对 Z=<b>' + d.b + '</b>，故前者优先。</div>';
    });

    box.innerHTML = cards.join('') + notes.join('');
  }

  /* ================= 渲染：槽位卡片 + 交换下拉 ================= */
  function renderSlotCards(state, an) {
    const box = $('slot-cards');
    box.innerHTML = state.slots.map((slot, i) => {
      const g = slot.graph;
      const rank = an.ranks[i];
      const tied = an.tiedWith[i].length > 0;
      const isSel = selection && selection.slot === i;
      const formula = g.rootId ? C.formulaText(g) : '空';
      const mini = (an.traces[i].trace.layers.slice(0, 3).map((l) =>
        '<span class="mini-z">L' + l.depth + ':' + l.z.join('/') + '</span>').join(''));
      return '<div class="slot-card' + (isSel ? ' selected' : '') + (tied ? ' tied' : '') + '" data-card-slot="' + i + '" role="button" tabindex="0">' +
        '<div class="slot-card-top">' +
          '<span class="slot-num">' + '①②③④'[i] + '</span>' +
          '<span class="slot-nick" title="' + esc(slot.nick || '') + '">' + esc(slot.nick || ('槽位 ' + (i + 1))) + '</span>' +
          (tied
            ? '<span class="rank-badge tie" title="与槽' + an.tiedWith[i].map((x) => '①②③④'[x]).join('、') + '相同">并列</span>'
            : '<span class="rank-badge" style="background:' + C.RANK_COLORS[rank - 1] + '" title="优先级 ' + rank + '（1 最高）">' + rank + '</span>') +
        '</div>' +
        '<div class="slot-formula">' + esc(formula) + ' · ' + g.atoms.length + ' 原子 · ' + g.bonds.length + ' 键</div>' +
        '<div class="slot-layers">' + mini + '</div>' +
      '</div>';
    }).join('');

    // 交换下拉
    const opts = state.slots.map((slot, i) => {
      const label = '槽' + '①②③④'[i] + ' ' + (slot.nick || ('槽位' + (i + 1))) +
        ' [' + (an.tiedWith[i].length ? '并列' : '优先级' + an.ranks[i]) + ']';
      return '<option value="' + i + '">' + esc(label) + '</option>';
    }).join('');
    const sa = $('swap-a'), sb = $('swap-b');
    sa.innerHTML = opts; sb.innerHTML = opts;
    if (swapChoice.a === swapChoice.b) swapChoice.b = (swapChoice.a + 1) % 4;
    sa.value = String(swapChoice.a);
    sb.value = String(swapChoice.b);
  }

  /* ================= 渲染：原子编辑面板 ================= */
  function renderEditor(state) {
    const box = $('editor-panel');
    if (!selection || selection.slot == null) {
      box.innerHTML = '<div class="editor-empty">👆 点击 SVG 结构图或 WebGL 模型中的<b>任意原子</b>开始编辑；' +
        '点击中心碳可查看说明。所有修改都会进入操作记录，可一键撤销。</div>';
      return;
    }
    const i = selection.slot;
    const slot = state.slots[i];
    const atom = C.findAtom(slot.graph, selection.atomId);
    if (!atom) { box.innerHTML = '<div class="editor-empty">该原子已不存在，请重新选择。</div>'; return; }
    const meta = C.ELEMENTS[atom.element];
    const isRoot = atom.id === slot.graph.rootId;
    const parentBond = isRoot ? null : C.parentBond(slot.graph, atom.id);

    const palette = C.ELEMENT_LIST.map((el) => {
      const m = C.ELEMENTS[el];
      return '<button type="button" class="el-btn' + (el === atom.element ? ' active' : '') +
        '" data-action="set-element" data-el="' + el + '" title="' + m.name + ' Z=' + m.z + '">' +
        '<span class="dot" style="background:' + m.color + '"></span>' + el + '</button>';
    }).join('');

    const orderSeg = isRoot ? '<p class="hint" style="margin:0">根原子与中心碳之间固定为<b>单键</b>（中心碳四条键等权，是立体排布的四个方向）。</p>'
      : '<div class="order-seg">' +
        [1, 2, 3].map((o) => '<button type="button" data-action="set-order" data-order="' + o + '" class="' +
          (parentBond && parentBond.order === o ? 'active' : '') + '">' + ({ 1: '单键', 2: '双键', 3: '三键' })[o] + '</button>').join('') +
        '</div>';

    box.innerHTML =
      '<div class="editor-head">' +
        '<span class="editor-loc">槽' + '①②③④'[i] + ' · ' + esc(slot.nick || ('取代基 ' + (i + 1))) + '</span>' +
        '<span class="editor-atom-id">' + atom.id + ' · ' + meta.name + ' ' + atom.element + '（Z=' + meta.z + '）' +
          (isRoot ? ' · 根原子' : '') + '</span>' +
      '</div>' +
      '<div class="editor-section"><div class="editor-label">修改元素（原子序数即时参与逐层比较，ID 保持不变）</div><div class="el-palette">' + palette + '</div></div>' +
      '<div class="editor-section"><div class="editor-label">该原子与父原子之间的键级</div>' + orderSeg + '</div>' +
      '<div class="editor-section"><div class="editor-label">为当前原子添加子原子（图始终保持无环树）</div>' +
        '<div class="add-row">' +
          '<select id="add-el" aria-label="新原子元素">' + C.ELEMENT_LIST.map((el) => '<option value="' + el + '">' + el + '（Z=' + C.ELEMENTS[el].z + '）</option>').join('') + '</select>' +
          '<select id="add-order" aria-label="新键键级"><option value="1">单键</option><option value="2">双键</option><option value="3">三键</option></select>' +
          '<button type="button" class="btn btn-primary btn-small" id="btn-add-child">＋ 添加子原子</button>' +
        '</div>' +
      '</div>' +
      (isRoot
        ? '<p class="hint">根原子不能删除；修改其元素即可改变中心相邻层的优先级。</p>'
        : '<button type="button" class="btn btn-danger" data-action="delete-atom">🗑 删除该原子及其下游分支</button>');
  }

  /* ================= 渲染：时间线 ================= */
  const KIND_NAME = { init: '初始', edit: '结构', swap: '交换', preset: '示例' };
  function renderTimeline() {
    const list = $('timeline-list');
    list.innerHTML = history.entries.map((e, i) =>
      '<li data-step="' + i + '" class="' + (i === history.cursor ? 'current' : '') + '">' +
        '<span class="tl-idx">' + (i + 1) + '</span>' +
        '<span class="tl-kind ' + (e.kind || 'edit') + '">' + (KIND_NAME[e.kind] || '操作') + '</span>' +
        '<span class="tl-label" title="' + esc(e.label) + '">' + esc(e.label) + '</span>' +
      '</li>').join('');
    $('step-info').textContent = '步骤 ' + (history.cursor + 1) + ' / ' + history.size;
    $('btn-undo').disabled = !history.canUndo();
    $('btn-redo').disabled = !history.canRedo();
    const cur = list.querySelector('li.current');
    if (cur && playing) cur.scrollIntoView({ block: 'nearest' });
  }

  function updateTransport() {
    $('btn-undo').disabled = !history.canUndo();
    $('btn-redo').disabled = !history.canRedo();
    $('step-info').textContent = '步骤 ' + (history.cursor + 1) + ' / ' + history.size;
  }

  /* ================= GL 槽位标签联动 ================= */
  function updateGlLabels(view) {
    if (!view || !view.ok || !lastAnalysis) {
      labelEls.forEach((d) => { d.style.display = 'none'; });
      return;
    }
    const state = history.state;
    for (let i = 0; i < 4; i++) {
      const el = labelEls[i];
      const anchor = view.scene.anchors[i];
      if (!anchor) { el.style.display = 'none'; continue; }
      const p = view.project(anchor.pos);
      if (p.behind) { el.style.display = 'none'; continue; }
      el.style.display = 'inline-flex';
      el.style.left = p.x + 'px';
      el.style.top = p.y + 'px';
      const rank = lastAnalysis.ranks[i];
      const tied = lastAnalysis.tiedWith[i].length > 0;
      const color = tied ? '#868e96' : C.RANK_COLORS[rank - 1];
      const nick = (state.slots[i].nick || ('槽' + (i + 1))).split(' ')[0];
      const sig = el.dataset.sig || '';
      const newSig = rank + '|' + nick + '|' + (selection && selection.slot === i ? 'sel' : '');
      if (sig !== newSig) {
        el.dataset.sig = newSig;
        el.innerHTML = '<span class="rk" style="background:' + color + '">' + (tied ? '=' : rank) + '</span>' +
          '<span>' + '①②③④'[i] + ' ' + esc(nick) + '</span>';
      }
      el.style.outline = (selection && selection.slot === i) ? '2px solid var(--accent)' : 'none';
    }
  }

  /* ================= 总刷新 ================= */
  function refresh() {
    normalizeSelection();
    const state = history.state;
    const an = C.analyze(state);
    lastAnalysis = an;
    svgView.update(state, an, selection, { showIds });
    const scene = window.buildMoleculeScene(state);
    glMain.setSelection(selection);
    glMain.setScene(scene);
    glMirror.setScene(scene);
    $('example-desc').textContent = C.PRESETS[currentPreset] ? C.PRESETS[currentPreset].desc : '';
    renderConfig(state, an);
    renderTrace(state, an);
    renderSlotCards(state, an);
    renderEditor(state);
    renderTimeline();
    updateTransport();
    updateGlLabels(glMain);
  }

  /* ================= 事件绑定 ================= */
  // 示例
  $('example-list').addEventListener('click', (e) => {
    const btn = e.target.closest('.example-btn');
    if (btn) loadPreset(btn.dataset.preset);
  });

  // SVG / 槽位卡片选择（槽位卡片事件委托）
  $('slot-cards').addEventListener('click', (e) => {
    const card = e.target.closest('[data-card-slot]');
    if (!card) return;
    const i = Number(card.dataset.cardSlot);
    selection = { slot: i, atomId: history.state.slots[i].graph.rootId };
    refresh();
  });
  $('slot-cards').addEventListener('keydown', (e) => {
    if ((e.key === 'Enter' || e.key === ' ') && e.target.matches('[data-card-slot]')) {
      e.preventDefault();
      e.target.click();
    }
  });

  // 编辑面板事件委托（元素 / 键级 / 删除 / 添加）
  $('editor-panel').addEventListener('click', (e) => {
    const actEl = e.target.closest('[data-action]');
    if (!actEl || !selection || selection.slot == null) return;
    const i = selection.slot;
    const atomId = selection.atomId;
    const action = actEl.dataset.action;
    if (action === 'set-element') {
      const el = actEl.dataset.el;
      commit('修改 槽' + '①②③④'[i] + ' 原子 ' + atomId + ' 元素→' + el + '（Z=' + C.ELEMENTS[el].z + '）',
        'edit', (s) => C.setAtomElement(s, i, atomId, el),
        () => { selection = { slot: i, atomId }; });
    } else if (action === 'set-order') {
      const order = Number(actEl.dataset.order);
      const bond = C.parentBond(history.state.slots[i].graph, atomId);
      if (!bond) return;
      commit('修改 槽' + '①②③④'[i] + ' 键 ' + bond.id + ' 键级→' + order, 'edit',
        (s) => C.setBondOrder(s, i, bond.id, order),
        () => { selection = { slot: i, atomId }; });
    } else if (action === 'delete-atom') {
      try {
        commit('删除 槽' + '①②③④'[i] + ' 原子 ' + atomId + ' 及其下游分支', 'edit',
          (s) => C.deleteSubtree(s, i, atomId),
          () => { selection = { slot: i, atomId: history.state.slots[i].graph.rootId }; });
      } catch (err) { toast(err.message); }
    }
  });
  $('editor-panel').addEventListener('click', (e) => {
    if (e.target.id !== 'btn-add-child') return;
    if (!selection || selection.slot == null) return;
    const i = selection.slot;
    const parentId = selection.atomId;
    const el = $('add-el').value;
    const order = Number($('add-order').value);
    let newId = null;
    commit('添加 槽' + '①②③④'[i] + ' 子原子 ' + el + '（' + ({ 1: '单', 2: '双', 3: '三' })[order] + '键连 ' + parentId + '）',
      'edit', (s) => { newId = C.addAtom(s, i, el, parentId, order); return { select: { slot: i, atomId: newId } }; });
  });

  // 交换
  $('swap-a').addEventListener('change', (e) => { swapChoice.a = Number(e.target.value); });
  $('swap-b').addEventListener('change', (e) => { swapChoice.b = Number(e.target.value); });
  $('btn-swap').addEventListener('click', () => {
    const i = Number($('swap-a').value), j = Number($('swap-b').value);
    if (i === j) { toast('请选择两个不同的槽位'); return; }
    const ni = history.state.slots[i].nick || ('槽' + (i + 1));
    const nj = history.state.slots[j].nick || ('槽' + (j + 1));
    commit('交换 槽' + '①②③④'[i] + '（' + ni + '）⇄ 槽' + '①②③④'[j] + '（' + nj + '）', 'swap',
      (s) => C.swapSlots(s, i, j),
      () => { selection = { slot: j, atomId: history.state.slots[j].graph.rootId }; });
    toast('已交换两个取代基：奇置换，构型奇偶翻转');
  });

  // 采纳镜像
  $('btn-adopt-mirror').addEventListener('click', () => {
    commit('采纳镜像构型（等价于交换 槽① 与 槽②，奇置换）', 'swap', (s) => C.swapSlots(s, 0, 1),
      () => { selection = { slot: 0, atomId: history.state.slots[0].graph.rootId }; });
    toast('已把镜像采纳为当前构型（R/S 翻转）');
  });

  // 视角
  $('btn-auto-rotate').addEventListener('click', (e) => {
    cam.auto = !cam.auto;
    e.currentTarget.setAttribute('aria-pressed', String(cam.auto));
    e.currentTarget.textContent = cam.auto ? '⏸ 停止旋转' : '自动旋转';
  });
  $('btn-reset-view').addEventListener('click', () => {
    cam.yaw = 0.62; cam.pitch = 0.30; cam.dist = 9.6; cam.auto = false;
    const b = $('btn-auto-rotate');
    b.setAttribute('aria-pressed', 'false'); b.textContent = '自动旋转';
    toast('视角已重置（分子构型未改变）');
  });
  $('toggle-ids').addEventListener('change', (e) => { showIds = e.target.checked; refresh(); });

  // 回放传输
  $('btn-undo').addEventListener('click', () => { stopPlay(); history.undo(); normalizeSelection(); refresh(); });
  $('btn-redo').addEventListener('click', () => { stopPlay(); history.redo(); normalizeSelection(); refresh(); });
  $('btn-step-first').addEventListener('click', () => { stopPlay(); history.seek(0); refresh(); });
  $('btn-step-last').addEventListener('click', () => { stopPlay(); history.seek(history.size - 1); refresh(); });
  $('btn-play').addEventListener('click', () => {
    if (playing) { stopPlay(); refresh(); return; }
    if (history.cursor >= history.size - 1) history.seek(0);
    playing = true;
    $('btn-play').textContent = '⏸ 暂停回放';
    refresh();
    playTimer = setInterval(() => {
      if (history.cursor < history.size - 1) {
        history.seek(history.cursor + 1);
        normalizeSelection();
        refresh();
      } else {
        stopPlay();
        refresh();
        toast('回放完成：共 ' + history.size + ' 步');
      }
    }, 1300);
  });
  $('timeline-list').addEventListener('click', (e) => {
    const li = e.target.closest('li[data-step]');
    if (!li) return;
    stopPlay();
    history.seek(Number(li.dataset.step));
    normalizeSelection();
    refresh();
  });

  // 键盘快捷键
  document.addEventListener('keydown', (e) => {
    const tag = (e.target.tagName || '').toUpperCase();
    const typing = tag === 'INPUT' || tag === 'SELECT' || tag === 'TEXTAREA';
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z') {
      if (typing) return;
      e.preventDefault();
      stopPlay();
      if (e.shiftKey) history.redo(); else history.undo();
      normalizeSelection(); refresh();
    } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'y') {
      if (typing) return;
      e.preventDefault();
      stopPlay(); history.redo(); normalizeSelection(); refresh();
    }
    if (e.key === 'Escape') $('selftest-modal').hidden = true;
  });

  // 保存 / 读取
  function timestamp() {
    const d = new Date();
    const p = (n) => String(n).padStart(2, '0');
    return d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + '-' + p(d.getHours()) + p(d.getMinutes()) + p(d.getSeconds());
  }
  $('btn-save-json').addEventListener('click', () => {
    const data = history.toSession();
    const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url; a.download = 'stereo-lab-session-' + timestamp() + '.json';
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 4000);
    toast('已导出会话：' + history.size + ' 个步骤快照，可用“打开回放”重走');
  });
  $('btn-save-local').addEventListener('click', () => {
    try {
      localStorage.setItem(C.STORAGE_KEY, JSON.stringify(history.toSession()));
      toast('已存入浏览器本地（' + history.size + ' 步）');
    } catch (err) { toast('本地存储失败：' + err.message); }
  });
  $('btn-load-local').addEventListener('click', () => {
    try {
      const text = localStorage.getItem(C.STORAGE_KEY);
      if (!text) { toast('浏览器中还没有保存的会话'); return; }
      loadHistory(C.History.fromSessionText(text), '已读取本地会话：共 ' + C.History.fromSessionText(text).size + ' 步');
    } catch (err) { toast('读取失败：' + err.message); }
  });
  $('btn-open-file').addEventListener('click', () => $('file-session').click());
  $('file-session').addEventListener('change', (e) => {
    const file = e.target.files && e.target.files[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = () => {
      try {
        const h = C.History.fromSessionText(String(reader.result));
        loadHistory(h, '已打开「' + file.name + '」：共 ' + h.size + ' 步，点 ▶ 可重走');
      } catch (err) { toast('会话文件无效：' + err.message); }
    };
    reader.onerror = () => toast('文件读取失败');
    reader.readAsText(file);
    e.target.value = '';
  });

  // 自检弹窗
  const modal = $('selftest-modal');
  $('btn-selftest').addEventListener('click', () => {
    const report = SelfTest.runAll(C, ST);
    SelfTest.renderInto($('selftest-results'), report);
    modal.hidden = false;
  });
  $('btn-selftest-close').addEventListener('click', () => { modal.hidden = true; });
  modal.addEventListener('click', (e) => { if (e.target === modal) modal.hidden = true; });

  /* ================= 工具 ================= */
  function esc(s) {
    return String(s == null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
  }

  /* ================= 启动 ================= */
  refresh();
  // 若 WebGL 不可用，给出明确提示（SVG 与全部逻辑仍工作）
  if (!glMain.ok || !glMirror.ok) {
    toast('部分 WebGL 视图不可用：SVG 编辑、优先级与测试不受影响');
  }
})();
