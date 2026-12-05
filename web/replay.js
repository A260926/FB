/* 回合回看：逐回合播放/浏览，展示每卡题面、用时、当时登记的证据（含被撤回） */
(function () {
  'use strict';
  const { esc, getView, fmtDuration, fmtTime, compTag } = window.EXAM;
  const sid = window.EXAM.getSid();
  const player = document.getElementById('player');
  const timeline = document.getElementById('timeline');
  const eventsBox = document.getElementById('events');
  const meta = document.getElementById('meta');
  let view = null;
  let idx = 0;
  let playTimer = null;

  const STATUS_LABEL = { active: '当前回合', done: '已完成', abandoned: '已放弃路径' };

  function evidenceForRound(roundId) {
    return view.session.evidence.filter(e => e.roundId === roundId);
  }

  function renderMeta() {
    const s = view.session;
    document.getElementById('linkConsole').href = '/?sid=' + encodeURIComponent(sid);
    document.getElementById('linkScreen').href = '/screen.html?sid=' + encodeURIComponent(sid);
    meta.innerHTML =
      '<span class="pill">学员：' + esc(s.candidate) + '</span>' +
      '<span class="pill">回合 ' + s.rounds.length + '</span>' +
      '<span class="pill">证据记录 ' + s.evidence.length + ' 条（活动 ' +
      s.evidence.filter(e => e.active).length + '）</span>';
  }

  function renderTimeline() {
    timeline.innerHTML = view.session.rounds.map((r, i) => {
      const c = view.graph.cards.find(x => x.id === r.cardId);
      const evs = evidenceForRound(r.id);
      const withdrawn = evs.filter(e => !e.active).length;
      return '<button class="round-item ' + (i === idx ? 'selected' : '') + ' ' +
        (r.status === 'abandoned' ? 'abandoned' : '') + '" data-idx="' + i + '" type="button">' +
        '<div class="ri-top"><span class="ri-seq">#' + r.seq + '</span>' +
        '<span class="ri-title">' + esc(c ? (c.code || c.id) + ' ' + c.title : r.cardId) + '</span>' +
        '<span class="tag ' + (r.status === 'abandoned' ? 'bad' : r.status === 'active' ? 'good' : 'gray') + '">' +
        STATUS_LABEL[r.status] || r.status + '</span></div>' +
        '<div class="ri-meta">' + (r.branchLabel ? '分支「' + esc(r.branchLabel) + '」 · ' : '') +
        '实际 ' + fmtDuration(r.actualSec) + ' / 预计 ' + fmtDuration(c ? c.estSec : 0) +
        ' · 证据 ' + evs.length + (withdrawn ? '（其中 ' + withdrawn + ' 条后被撤回）' : '') + '</div>' +
        '</button>';
    }).join('');
  }

  function renderPlayer() {
    const rounds = view.session.rounds;
    const r = rounds[idx];
    if (!r) { player.innerHTML = '<div class="empty-hint">没有回合记录</div>'; return; }
    const c = view.graph.cards.find(x => x.id === r.cardId);
    const evs = evidenceForRound(r.id);
    const evHTML = evs.length ? evs.map(e =>
      '<div class="ev-row" style="margin-bottom:6px;' + (e.active ? '' : 'opacity:.65') + '">' +
      '<span class="ev-card">' + esc(e.cardId) + '</span>' + compTag(view.graph, e.compId) +
      (e.equivDuplicate ? '<span class="tag equiv">等价追问·不计新增</span>' : '') +
      (e.active ? '<span class="tag good">计入覆盖</span>' : '<span class="tag bad">已随分支撤回</span>') +
      (e.note ? '<span class="ev-note">📝 ' + esc(e.note) + '</span>' : '') + '</div>').join('')
      : '<div class="muted" style="padding:6px 0">本回合没有登记证据。</div>';

    const pct = rounds.length > 1 ? Math.round((idx + 1) / rounds.length * 100) : 100;
    player.innerHTML =
      '<div class="rp-card">' +
      '<div><span class="q-code" style="display:inline-block">' + esc(c ? (c.code || c.id) : r.cardId) + '</span>' +
      '<span class="rp-status ' + r.status + '">' + (STATUS_LABEL[r.status] || r.status) + '</span></div>' +
      '<h2 style="font-size:22px;margin-top:10px">' + esc(c ? c.title : r.cardId) + '</h2>' +
      (r.branchLabel ? '<div class="muted" style="margin-top:4px">到达分支：' + esc(r.branchLabel) + '</div>' : '') +
      '<div class="rp-stem">' + esc(c ? c.stem : '') + '</div>' +
      '<div class="rp-times">' +
      '<span>⏱ 实际用时 <b>' + fmtDuration(r.actualSec) + '</b></span>' +
      '<span>预计耗时 <b>' + fmtDuration(c ? c.estSec : 0) + '</b></span>' +
      '<span>进入时间 <b>' + fmtTime(r.enteredAt) + '</b></span>' +
      (r.actualSec && c && r.actualSec > c.estSec ? '<span class="tag warn">超出预计 ' + fmtDuration(r.actualSec - c.estSec) + '</span>' : '') +
      '</div>' +
      '<h4 style="margin:10px 0 4px">本回合证据（' + evs.length + '）</h4>' + evHTML +
      '</div>' +
      '<div class="rp-controls">' +
      '<button class="btn" id="rpPrev" type="button">⏮ 上一回合</button>' +
      '<button class="btn primary" id="rpPlay" type="button">▶ 自动播放</button>' +
      '<button class="btn" id="rpNext" type="button">下一回合 ⏭</button>' +
      '<div class="rp-progress"><i style="width:' + pct + '%"></i></div>' +
      '<span class="muted">' + (idx + 1) + ' / ' + rounds.length + '</span>' +
      '</div>';

    document.getElementById('rpPrev').onclick = () => { stopPlay(); idx = Math.max(0, idx - 1); renderAll(); };
    document.getElementById('rpNext').onclick = () => { stopPlay(); idx = Math.min(rounds.length - 1, idx + 1); renderAll(); };
    document.getElementById('rpPlay').onclick = togglePlay;
  }

  function renderEvents() {
    eventsBox.innerHTML = view.session.events.slice().reverse().map(e => {
      const d = e.data || {};
      let detail = '';
      if (e.type === 'advance') detail = esc(d.from) + ' → ' + esc(d.to) + '（' + esc(d.label || '') + '）';
      else if (e.type === 'evidence') detail = '能力点 ' + esc((d.compIds || []).join('、')) +
        (d.equivDuplicates ? '；等价去重 ' + d.equivDuplicates : '');
      else if (e.type === 'backtrack') detail = '回到 ' + esc(d.targetCardId) + '；撤回 ' + (d.withdrawn || 0) +
        ' 条；移除 [' + esc((d.removedComps || []).join(',')) + ']；保留共享 [' + esc((d.keptSharedComps || []).join(',')) + ']';
      else if (e.type === 'create') detail = '学员 ' + esc(d.candidate) + '，预算 ' + fmtDuration(d.budgetSec || 0);
      else detail = esc(e.type);
      return '<div class="feed-item ' + e.type + '"><span class="feed-time">' + fmtTime(e.at) + '</span>' +
        '<b>' + esc(e.type) + '</b> ' + detail + '</div>';
    }).join('');
  }

  function renderAll() { renderMeta(); renderTimeline(); renderPlayer(); renderEvents(); }

  function stopPlay() {
    if (playTimer) { clearInterval(playTimer); playTimer = null; }
    const btn = document.getElementById('rpPlay');
    if (btn) btn.textContent = '▶ 自动播放';
  }
  function togglePlay() {
    if (playTimer) { stopPlay(); return; }
    const btn = document.getElementById('rpPlay');
    btn.textContent = '⏸ 暂停';
    playTimer = setInterval(() => {
      const n = view.session.rounds.length;
      if (idx >= n - 1) { stopPlay(); idx = n - 1; renderAll(); return; }
      idx++; renderAll();
    }, 2600);
  }

  timeline.addEventListener('click', e => {
    const item = e.target.closest('[data-idx]');
    if (!item) return;
    stopPlay();
    idx = parseInt(item.getAttribute('data-idx'), 10) || 0;
    renderAll();
  });

  async function boot() {
    if (!sid) {
      player.innerHTML = '<div class="empty-hint">未指定会话。请从控制台进入「回合回看」，或先保存会话。</div>';
      return;
    }
    try {
      view = await getView(sid);
      idx = Math.max(0, view.session.rounds.length - 1); // 默认停在当前/最后回合
      renderAll();
    } catch (e) {
      player.innerHTML = '<div class="empty-hint" style="color:var(--red)">加载会话失败：' + esc(e.message) + '</div>';
    }
  }
  boot();
})();
