/* 教员控制台：现场分支操作、证据登记、覆盖/预算展示、退回与会话管理 */
(function () {
  'use strict';
  const { esc, api, getView, action, saveSession, listSessions, createSession,
    fmtClock, fmtDuration, fmtTime, compTag, compName, toast, modal, confirm } = window.EXAM;

  let sid = window.EXAM.getSid();
  let view = null;
  let timerBase = 0;      // 本回合已登记/基准秒数
  let timerStart = performance.now();
  let busy = false;

  const $ = id => document.getElementById(id);

  function liveSec() {
    return Math.max(0, Math.round(timerBase + (performance.now() - timerStart) / 1000));
  }
  function resetTimer(base) {
    timerBase = Math.max(0, Number(base) || 0);
    timerStart = performance.now();
  }
  function submittedActual() {
    const inp = $('actualSecInput');
    const v = parseInt(inp && inp.value, 10);
    if (!isNaN(v) && v >= 0) return v;
    return liveSec();
  }

  // ---------- 启动 / 会话 ----------
  async function boot() {
    bindChrome();
    if (sid) {
      try {
        view = await getView(sid);
        window.EXAM.setSid(sid);
      } catch (e) {
        sid = '';
      }
    }
    if (!sid) {
      await startNewSession(window.EXAM.getCandidate(), 0, true);
    }
    renderAll();
    resetTimer(view.currentRound ? view.currentRound.actualSec : 0);
    setInterval(tickTimer, 250);
    setInterval(refreshBudgetOnly, 5000);
  }

  async function startNewSession(candidate, budgetMin, silent) {
    const body = { candidate: candidate || '现场学员' };
    if (budgetMin && budgetMin > 0) body.budgetSec = Math.round(budgetMin * 60);
    const r = await createSession(body);
    sid = r.view.session.id;
    view = r.view;
    window.EXAM.setSid(sid);
    window.EXAM.setCandidate(body.candidate);
    resetTimer(0);
    renderAll();
    if (!silent) toast('已创建新会话：' + sid, 'success');
  }

  function bindChrome() {
    $('btnSave').addEventListener('click', onSave);
    $('btnSessions').addEventListener('click', openSessionManager);
    $('btnRecordEvidence').addEventListener('click', onRecordEvidence);
    document.addEventListener('click', onDelegatedClick);
    const note = $('evidenceNote');
    if (note) note.addEventListener('keydown', e => {
      if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') onRecordEvidence();
    });
  }

  async function onSave() {
    if (!sid) return;
    const btn = $('btnSave');
    btn.disabled = true;
    try {
      const r = await saveSession(sid);
      toast('会话已保存，可随时从当前问题继续（ID: ' + sid + '）', 'success');
      if (view) {
        view.session.updatedAt = r.savedAt || new Date().toISOString();
        renderSessionMeta();
      }
    } catch (e) {
      toast('保存失败：' + e.message, 'error');
    } finally {
      btn.disabled = false;
    }
  }

  // ---------- 动作 ----------
  async function doAction(body) {
    if (busy) return null;
    busy = true;
    try {
      const r = await action(sid, body);
      view = r.view;
      resetTimer(view.currentRound ? view.currentRound.actualSec : 0);
      renderAll();
      return r;
    } catch (e) {
      toast(e.message, 'error');
      throw e;
    } finally {
      busy = false;
    }
  }

  async function onRecordEvidence() {
    if (!view || !view.currentCard) return;
    const ids = Array.from(document.querySelectorAll('#compChecks input[name="comp"]:checked'))
      .map(i => i.value);
    const note = $('evidenceNote').value.trim();
    if (ids.length === 0) {
      toast('请先勾选本回答已提供证据的能力点（可多选）', 'warn');
      return;
    }
    const btn = $('btnRecordEvidence');
    btn.disabled = true;
    try {
      const r = await doAction({ op: 'evidence', compIds: ids, note: note });
      const rep = r.evidenceReport;
      $('evidenceNote').value = '';
      renderEvidenceReport(rep);
    } catch (e) { /* toast already shown */ } finally {
      btn.disabled = false;
    }
  }

  function renderEvidenceReport(rep) {
    const parts = [];
    if (rep.addedCompNames && rep.addedCompNames.length) {
      parts.push('新增覆盖：' + rep.addedCompNames.join('、'));
    } else {
      parts.push('所选能力点此前均已覆盖（本次为补充来源）');
    }
    if (rep.equivDuplicates && rep.equivDuplicates.length) {
      rep.equivDuplicates.forEach(d => {
        parts.push('等价追问去重：' + d.compName + ' 已由 ' + d.partnerCard +
          '（同组 ' + d.equivGroup + '）确认，' + d.cardId + ' 不重复计入覆盖');
      });
    }
    toast(parts.join('；'), rep.equivDuplicates && rep.equivDuplicates.length ? 'warn' : 'success');
  }

  async function onAdvance(toCardId) {
    const actual = submittedActual();
    try {
      await doAction({ op: 'advance', to: toCardId, actualSec: actual, liveSec: liveSec() });
      toast('已进入下一问题卡，实际用时 ' + fmtDuration(actual));
    } catch (e) { /* shown */ }
  }

  async function onBacktrack(roundId) {
    const actual = submittedActual();
    let r;
    try {
      r = await doAction({ op: 'back', toRoundId: roundId, currentActualSec: actual, liveSec: liveSec() });
    } catch (e) { return; }
    showBacktrackReport(r.backtrackReport);
  }

  function showBacktrackReport(br) {
    if (!br) return;
    const g = view.graph;
    const cardTitleOf = id => { const c = g.cards.find(x => x.id === id); return c ? c.title : id; };
    const compNameOf = id => compName(g, id);
    const withdrawnRows = (br.withdrawn || []).map(e =>
      '<tr><td><b>' + esc(e.cardId) + '</b> ' + esc(cardTitleOf(e.cardId)) + '</td>' +
      '<td>' + esc(compNameOf(e.compId)) + '</td><td>' + esc(e.note || '—') + '</td></tr>').join('');
    const removed = (br.removedCompIds || []).map(id => compTag(g, id, 'bad')).join(' ') || '<span class="muted">无</span>';
    const kept = (br.keptSharedComps || []).map(id => compTag(g, id, 'good')).join(' ') || '<span class="muted">无</span>';
    const abandoned = (br.abandonedCards || []).map(id => '<span class="tag gray">' + esc(id) + ' ' + esc(cardTitleOf(id)) + '</span>').join(' ');
    modal({
      title: '↩️ 退回完成：已回到 ' + br.targetCardId + ' ' + esc(cardTitleOf(br.targetCardId)),
      wide: true,
      bodyHTML:
        '<p style="margin:0 0 10px">放弃路径上的回合：' + (abandoned || '—') + '</p>' +
        '<h4 style="margin:12px 0 6px;color:var(--red)">已撤回（放弃路径独有来源）的证据 ' + (br.withdrawn || []).length + ' 条</h4>' +
        (withdrawnRows ? '<table style="width:100%;border-collapse:collapse;font-size:13px">' +
          '<thead><tr style="text-align:left;color:var(--muted)"><th style="padding:6px;border-bottom:1px solid var(--line)">来源卡</th><th style="padding:6px;border-bottom:1px solid var(--line)">能力点</th><th style="padding:6px;border-bottom:1px solid var(--line)">备注</th></tr></thead>' +
          '<tbody>' + withdrawnRows + '</tbody></table>'
          : '<p class="muted">放弃路径上没有已登记证据。</p>') +
        '<h4 style="margin:14px 0 6px">覆盖变化</h4>' +
        '<div style="margin-bottom:6px">不再覆盖：' + removed + '</div>' +
        '<div>仍由其他已确认来源保留（共享证据）：' + kept + '</div>' +
        '<p class="muted" style="margin-top:12px">被撤回的回合与证据仍保留在「回合回看」中，可追溯全过程。</p>',
      buttons: [{ label: '继续现场操作', cls: 'primary' }]
    });
  }

  // 事件委托：分支按钮 / 退回按钮 / 方案跳转
  function onDelegatedClick(e) {
    const adv = e.target.closest('[data-advance]');
    if (adv) { onAdvance(adv.getAttribute('data-advance')); return; }
    const back = e.target.closest('[data-back]');
    if (back) { onBacktrack(back.getAttribute('data-back')); return; }
    const planGo = e.target.closest('[data-plan-first]');
    if (planGo) { onAdvance(planGo.getAttribute('data-plan-first')); return; }
  }

  // ---------- 定时刷新（预算面板轻量更新） ----------
  async function refreshBudgetOnly() {
    if (!sid || busy) return;
    try {
      const nv = await getView(sid, liveSec());
      if (nv.session.currentRoundId !== (view && view.session.currentRoundId)) {
        view = nv; resetTimer(view.currentRound ? view.currentRound.actualSec : 0); renderAll();
      } else {
        view = nv;
        renderBudget(); renderPlans(); renderBranches();
      }
    } catch (e) { /* 轮询失败静默 */ }
  }

  function tickTimer() {
    const el = $('timer');
    if (el) el.textContent = fmtClock(liveSec());
    const inp = $('actualSecInput');
    if (inp && document.activeElement !== inp) inp.value = String(liveSec());
  }

  // ---------- 渲染 ----------
  function renderAll() {
    if (!view) return;
    renderSessionMeta();
    renderQuestion();
    renderChecks();
    renderCurrentEvidence();
    renderTrail();
    renderBranches();
    renderBudget();
    renderPlans();
    renderCoverage();
    renderFeed();
    const ls = '/screen.html?sid=' + encodeURIComponent(sid);
    const lr = '/replay.html?sid=' + encodeURIComponent(sid);
    $('linkScreen').href = ls;
    $('linkReplay').href = lr;
  }

  function renderSessionMeta() {
    const s = view.session;
    $('sessionMeta').innerHTML =
      '<span class="pill">学员：' + esc(s.candidate) + '</span>' +
      '<span class="pill">预算 ' + fmtDuration(s.budgetSec) + '</span>' +
      '<span class="pill" title="会话 ID">' + esc(s.id.slice(0, 14)) + '…</span>';
  }

  function renderQuestion() {
    const c = view.currentCard;
    if (!c) { $('qTitle').textContent = '无当前卡'; return; }
    $('qCode').textContent = c.code || c.id;
    $('qTitle').textContent = c.title;
    $('qStem').textContent = c.stem;
    $('qEst').textContent = '预计 ' + fmtDuration(c.estSec);
    if (c.hint) {
      $('qHintWrap').style.display = '';
      $('qHint').textContent = c.hint;
    } else {
      $('qHintWrap').style.display = 'none';
    }
    $('actualSecInput').value = String(view.currentRound ? view.currentRound.actualSec : 0);
  }

  function renderChecks() {
    const c = view.currentCard;
    const box = $('compChecks');
    if (!c) { box.innerHTML = ''; return; }
    const recorded = new Set();
    (view.currentRound ? view.session.evidence : []).forEach(e => {
      if (e.active && e.roundId === view.currentRound.id) recorded.add(e.compId);
    });
    box.innerHTML = c.covers.map(cid => {
      const comp = view.graph.competencies.find(x => x.id === cid);
      const name = comp ? comp.name : cid;
      const desc = comp ? comp.desc : '';
      const done = recorded.has(cid);
      return '<label class="comp-check">' +
        '<input type="checkbox" name="comp" value="' + esc(cid) + '" ' + (done ? 'checked disabled' : '') + '>' +
        '<span><span class="c-name">' + esc(name) + '</span>' +
        (done ? ' <span class="done-tag">✓ 已登记</span>' : '') +
        (desc ? '<span class="c-desc" style="display:block">' + esc(desc) + '</span>' : '') +
        '</span></label>';
    }).join('');
  }

  function renderCurrentEvidence() {
    const box = $('currentEvidence');
    const rid = view.currentRound ? view.currentRound.id : '';
    const evs = view.session.evidence.filter(e => e.roundId === rid && e.active);
    if (!evs.length) { box.innerHTML = '<div class="empty-hint" style="padding:8px">本卡尚未登记证据</div>'; return; }
    box.innerHTML = evs.map(e =>
      '<div class="ev-row"><span class="ev-card">' + esc(e.cardId) + '</span>' +
      compTag(view.graph, e.compId) +
      (e.equivDuplicate ? '<span class="tag equiv">等价佐证·不计新增</span>' : '') +
      (e.note ? '<span class="ev-note">📝 ' + esc(e.note) + '</span>' : '') + '</div>').join('');
  }

  function renderTrail() {
    const ol = $('trail');
    ol.innerHTML = view.trail.map((node, i) => {
      const r = node.round;
      const isCurrent = i === view.trail.length - 1;
      const abandoned = r.status === 'abandoned';
      const cls = isCurrent ? 'current' : (abandoned ? 'abandoned' : '');
      const backBtn = isCurrent ? '' :
        '<div class="t-actions"><button class="btn sm" data-back="' + esc(r.id) + '" type="button">↩ 退回到此卡</button></div>';
      return '<li class="' + cls + '">' +
        '<span class="t-seq">' + r.seq + '</span>' +
        '<div class="t-body"><div class="t-title">' + esc(node.card.code || node.card.id) + ' ' + esc(node.card.title) + '</div>' +
        '<div class="t-meta">' + (r.branchLabel ? '分支：' + esc(r.branchLabel) + ' · ' : '') +
        '实际 ' + fmtDuration(r.actualSec) + ' / 预计 ' + fmtDuration(node.card.estSec) +
        ' · 证据 ' + node.activeEvidenceCount + (isCurrent ? ' · <b style="color:var(--brand)">当前</b>' : '') +
        (r.status === 'abandoned' ? ' · 已放弃' : '') + '</div></div>' +
        backBtn + '</li>';
    }).join('');
  }

  function renderBranches() {
    const box = $('branches');
    if (!view.branches.length) {
      box.innerHTML = '<div class="empty-hint">本卡是终卡，没有后续分支。可退回选择其他路径，或保存会话后进行回合回看。</div>';
      return;
    }
    box.innerHTML = view.branches.map(b => {
      const over = !b.fits;
      const chips = b.newComps.length
        ? b.newComps.map(c => compTag(view.graph, c.id)).join('')
        : '<span class="tag gray">无新增覆盖（等价/已覆盖）</span>';
      const notes = (b.equivNotes || []).map(n => '<div>🔁 ' + esc(n) + '</div>').join('');
      const budgetLine = over
        ? '<span class="branch-warn">⚠ 超剩余预算 ' + fmtDuration(b.overSec) + '，仍可选择</span>'
        : '<span class="branch-fit">✓ 预计 ' + fmtDuration(b.estSec) + '，预算内</span>';
      return '<button class="branch-btn ' + (over ? 'over' : '') + '" data-advance="' + esc(b.edge.to) + '" type="button">' +
        '<div class="branch-top"><span class="branch-label">' + esc(b.edge.label) + '</span>' +
        '<span class="branch-target">→ ' + esc(b.card.code || b.card.id) + ' ' + esc(b.card.title) + '</span>' +
        '<span class="branch-est">⏱ ' + fmtDuration(b.estSec) + '</span></div>' +
        '<div class="branch-meta">' + chips + budgetLine + '</div>' +
        (notes ? '<div class="branch-meta" style="color:var(--purple);font-size:12px">' + notes + '</div>' : '') +
        '</button>';
    }).join('');
  }

  function renderBudget() {
    const b = view.budget;
    const pct = Math.min(100, b.budgetSec > 0 ? Math.round(b.usedSec / b.budgetSec * 100) : 0);
    const barCls = b.overBudget ? 'over' : '';
    const covNames = view.coverage.items.filter(i => i.covered).map(i => compTag(view.graph, i.comp.id, 'good'));
    const banner = b.overBudget
      ? '<div class="budget-banner over">🚨 已超总预算 <b>' + fmtDuration(b.overSec) + '</b>（实际已耗 ' +
        fmtDuration(b.usedSec) + ' / 预算 ' + fmtDuration(b.budgetSec) + '）。仍可继续；下方方案标注了每条路线新增的覆盖与超出秒数。</div>'
      : '<div class="budget-banner ok">✅ 预算内：剩余可问时间 <b>' + fmtDuration(b.remainingSec) +
        '</b>（按实际已耗 ' + fmtDuration(b.usedSec) + ' 计算，含被放弃路径的真实用时）</div>';
    $('budgetPanel').innerHTML =
      '<h3>⏱ 时间预算（实际用时口径）</h3>' +
      '<div class="budget-grid">' +
      '<div class="budget-cell"><div class="b-v">' + fmtClock(b.usedSec) + '</div><div class="b-l">实际已耗</div></div>' +
      '<div class="budget-cell"><div class="b-v">' + fmtClock(b.budgetSec) + '</div><div class="b-l">总预算</div></div>' +
      '<div class="budget-cell ' + (b.overBudget ? 'over' : '') + '"><div class="b-v">' + (b.overBudget ? '+' + fmtClock(b.overSec) : fmtClock(b.remainingSec)) + '</div><div class="b-l">' + (b.overBudget ? '超出' : '剩余') + '</div></div>' +
      '<div class="budget-cell"><div class="b-v">' + view.coverage.coveredCount + '/' + view.coverage.totalCount + '</div><div class="b-l">已覆盖能力点</div></div>' +
      '</div>' +
      '<div class="budget-bar"><i class="' + barCls + '" style="width:' + pct + '%"></i></div>' +
      banner +
      '<div style="margin-top:9px;display:flex;gap:5px;flex-wrap:wrap;align-items:center"><span class="muted">当前覆盖：</span>' +
      (covNames.length ? covNames.join('') : '<span class="muted">尚未登记证据</span>') + '</div>';
  }

  function renderPlans() {
    const box = $('plans');
    if (!view.plans.length) { box.innerHTML = '<div class="empty-hint">当前卡之后没有可规划的路线。</div>'; return; }
    box.innerHTML = view.plans.map(p => {
      const chips = p.newComps.length
        ? p.newComps.map(c => compTag(view.graph, c.id)).join('')
        : '<span class="tag gray">无新增覆盖</span>';
      const timeCls = p.fits ? 'ok' : 'bad';
      const timeText = p.fits
        ? '预计 ' + fmtDuration(p.estSec) + ' · 预算内'
        : '预计 ' + fmtDuration(p.estSec) + ' · 超出 ' + fmtDuration(p.overSec);
      const notes = (p.equivNotes || []).map(n => '<div>🔁 ' + esc(n) + '</div>').join('');
      const first = p.route[0];
      const firstCard = view.graph.cards.find(c => c.id === first);
      return '<div class="plan-card ' + (p.fits ? 'fit' : 'over') + '">' +
        '<div class="plan-head"><span class="plan-seq">方案 ' + p.index + '</span>' +
        '<span class="plan-route">' + p.route.map((id, i) => {
          const c = view.graph.cards.find(x => x.id === id);
          return esc(c ? (c.code || c.id) : id) + (i < p.route.length - 1 ? ' → ' : '');
        }).join('') + '</span>' +
        '<span class="plan-time ' + timeCls + '">' + timeText + '</span></div>' +
        '<div class="plan-chips"><span class="muted" style="align-self:center">新增覆盖：</span>' + chips + '</div>' +
        (notes ? '<div class="plan-notes">' + notes + '</div>' : '') +
        '<div class="plan-go"><button class="btn sm ' + (p.fits ? 'primary' : 'danger') + '" data-plan-first="' + esc(first) + '" type="button">' +
        (p.fits ? '沿此方案问第一张 → ' + esc(firstCard ? firstCard.title : first) : '仍选择此路线（超预算）→ ' + esc(firstCard ? firstCard.title : first)) +
        '</button></div></div>';
    }).join('');
  }

  function renderCoverage() {
    $('coverageCount').textContent = view.coverage.coveredCount + ' / ' + view.coverage.totalCount + ' 个能力点';
    $('coverage').innerHTML = view.coverage.items.map(item => {
      const srcs = item.sources.map(s =>
        '<div class="cov-source ' + (s.active === false ? 'inactive' : '') + '">' +
        '<span class="src-card">' + esc(s.cardId) + '</span> ' + esc(s.cardTitle) +
        (s.equivDuplicate ? '<span class="tag equiv">等价佐证</span>' : '') +
        (s.note ? '<span class="muted">“' + esc(s.note) + '”</span>' : '') +
        '</div>').join('');
      return '<div class="cov-item ' + (item.covered ? 'done' : '') + '">' +
        '<div class="cov-head"><span class="cov-name">' + esc(item.comp.name) + '</span>' +
        '<span class="cov-status ' + (item.covered ? 'yes' : 'no') + '">' +
        (item.covered ? '✓ 已覆盖 · ' + item.count + ' 个来源' : '未覆盖') + '</span></div>' +
        (item.comp.desc ? '<div class="cov-desc">' + esc(item.comp.desc) + '</div>' : '') +
        (srcs ? '<div class="cov-sources">' + srcs + '</div>' : '') +
        '</div>';
    }).join('');
  }

  const EVENT_LABEL = {
    create: '创建会话', start: '开始口试', evidence: '登记证据',
    advance: '选择分支', backtrack: '退回换分支'
  };
  function renderFeed() {
    const evs = view.session.events.slice(-40).reverse();
    $('feed').innerHTML = evs.map(e => {
      const d = e.data || {};
      let detail = '';
      if (e.type === 'advance') detail = esc(d.from) + ' → ' + esc(d.to) + '（' + esc(d.label || '') + '，实际 ' + fmtDuration(d.actualSec || 0) + '）';
      else if (e.type === 'evidence') detail = '能力点 ' + esc((d.compIds || []).join('、')) +
        (d.addedComps && d.addedComps.length ? '；新增 ' + esc(d.addedComps.join('、')) : '；无新增计数') +
        (d.equivDuplicates ? '；等价去重 ' + d.equivDuplicates : '');
      else if (e.type === 'backtrack') detail = '回到 ' + esc(d.targetCardId) + '；撤回证据 ' + (d.withdrawn || 0) +
        ' 条；移除覆盖 [' + esc((d.removedComps || []).join(',')) + ']；保留共享 [' + esc((d.keptSharedComps || []).join(',')) + ']';
      else if (e.type === 'create') detail = '学员 ' + esc(d.candidate) + '，预算 ' + fmtDuration(d.budgetSec || 0);
      else if (e.type === 'start') detail = '起始卡 ' + esc(d.cardId);
      return '<div class="feed-item ' + e.type + '"><span class="feed-time">' + fmtTime(e.at) + '</span>' +
        '<b>' + (EVENT_LABEL[e.type] || e.type) + '</b> ' + detail + '</div>';
    }).join('');
  }

  // ---------- 会话管理弹窗 ----------
  function openSessionManager() {
    const m = modal({
      title: '📁 会话管理（保存后可从当前问题继续）',
      wide: true,
      bodyHTML: '<div id="smList"><div class="empty-hint">加载中…</div></div>' +
        '<hr style="border:none;border-top:1px solid var(--line);margin:16px 0">' +
        '<h4 style="margin-bottom:8px">开始新会话</h4>' +
        '<div style="display:flex;gap:10px;flex-wrap:wrap;align-items:flex-end">' +
        '<label style="font-size:13px;font-weight:700">学员姓名<input id="smCandidate" class="form-input" style="margin-top:4px;padding:8px 10px;border:1px solid var(--line);border-radius:8px;width:200px" value="' + esc(window.EXAM.getCandidate()) + '"></label>' +
        '<label style="font-size:13px;font-weight:700">总预算（分钟，0=用图默认）<input id="smBudget" type="number" min="0" value="20" style="margin-top:4px;padding:8px 10px;border:1px solid var(--line);border-radius:8px;width:140px"></label>' +
        '<button class="btn primary" id="smCreate" type="button">创建并进入</button>' +
        '</div>',
      buttons: [{ label: '关闭' }],
      onMount(modalEl, close) {
        const list = modalEl.querySelector('#smList');
        listSessions().then(metas => {
          if (!metas.length) { list.innerHTML = '<div class="empty-hint">还没有已保存的会话</div>'; return; }
          list.innerHTML = metas.map(mt =>
            '<div class="session-row"><div class="sr-main"><div class="sr-title">' + esc(mt.candidate) +
            (mt.id === sid ? ' <span class="tag good">当前</span>' : '') + '</div>' +
            '<div class="sr-meta">当前题：' + esc(mt.currentCardId) + ' ' + esc(mt.currentCardTitle || '') +
            ' · 回合 ' + mt.rounds + ' · 活动证据 ' + mt.activeEvidence +
            ' · 已耗 ' + fmtDuration(mt.usedSec) + ' · 更新 ' + fmtTime(mt.updatedAt) +
            '<br>ID：' + esc(mt.id) + '</div></div>' +
            '<button class="btn sm primary" data-resume="' + esc(mt.id) + '" type="button">从当前问题继续</button></div>').join('');
        }).catch(e => { list.innerHTML = '<div class="empty-hint" style="color:var(--red)">' + esc(e.message) + '</div>'; });
        modalEl.addEventListener('click', async ev => {
          const btn = ev.target.closest('[data-resume]');
          if (!btn) return;
          const id = btn.getAttribute('data-resume');
          try {
            view = await getView(id);
            sid = id;
            window.EXAM.setSid(id);
            resetTimer(view.currentRound ? view.currentRound.actualSec : 0);
            renderAll();
            close();
            toast('已恢复会话 ' + id + '，当前问题：' + (view.currentCard ? view.currentCard.id : '—'), 'success');
          } catch (e) { toast('恢复失败：' + e.message, 'error'); }
        });
        modalEl.querySelector('#smCreate').addEventListener('click', async () => {
          const name = modalEl.querySelector('#smCandidate').value.trim() || '现场学员';
          const min = parseInt(modalEl.querySelector('#smBudget').value, 10) || 0;
          close();
          await startNewSession(name, min, false);
        });
      }
    });
    return m;
  }

  boot().catch(e => {
    document.body.insertAdjacentHTML('beforeend',
      '<div style="position:fixed;inset:0;display:flex;align-items:center;justify-content:center;background:#fff;z-index:999;font-size:16px;padding:30px;text-align:center">' +
      '控制台启动失败：' + esc(e.message) + '<br><br>请确认已在项目根目录运行 <code>go run .</code>，然后刷新本页。</div>');
  });
})();
