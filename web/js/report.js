// Rendering for solve results: fairness, usage table, conflicts, imbalance.
import { el, clear, formatMetres } from './render.js';
import { teamColor } from './geometry.js';


const STATUS_LABEL = {
  fair: '公平解',
  unsat: '无公平解',
  unfair: '不均衡',
};

export function drawSolveResult(state) {
  const pill = document.getElementById('solve-state');
  const summary = document.getElementById('solve-summary');
  const usage = document.getElementById('usage-table');
  const conflict = document.getElementById('conflict-report');
  const unbalanced = document.getElementById('unbalanced-report');
  clear(summary); clear(usage); clear(conflict); clear(unbalanced);

  if (!state.solveResult) {
    pill.className = 'state-pill idle';
    pill.textContent = state.solveMessage || '未求解';
    return;
  }
  const r = state.solveResult;
  if (r.status !== 'fair') {
    pill.className = 'state-pill unsat';
  } else {
    pill.className = 'state-pill fair';
  }
  pill.textContent = STATUS_LABEL[r.status] || r.status;

  const head = el('div', { class: 'reason ' + (r.status === 'fair' ? 'good' : 'bad') });
  head.textContent = r.reason || '';
  summary.appendChild(head);

  const kv = el('div', { class: 'kv' });
  kv.appendChild(el('span', {}, `公平判定：${r.fairness?.criterion === 'per-edge-usage-counts' ? '逐段累计次数' : r.fairness?.criterion || '—'}`));
  if (r.status === 'fair') {
    kv.appendChild(el('span', {}, `最大段次差 ${r.fairness.maxSpread}`));
    kv.appendChild(el('span', {}, `不同分叉组合 ${r.fairness.distinctAssignments ?? 1} 种${r.fairness.allDistinct ? '（各队不同）' : '（有重复）'}`));
  } else {
    kv.appendChild(el('span', {}, `最大失衡 ${r.fairness?.maxSpread ?? '—'} 次`));
    kv.appendChild(el('span', {}, `失衡段 ${r.unbalancedEdges?.length ?? 0} 条`));
  }
  if (r.lengthCheck) {
    kv.appendChild(el('span', {}, `总距离${r.lengthCheck.equalTotals ? '相等' : '不等'}（${formatMetres(r.lengthCheck.minTotal)} … ${formatMetres(r.lengthCheck.maxTotal)}）`));
  }
  kv.appendChild(el('span', {}, `锁定${r.allLocksSatisfied ? '全部满足' : '存在无法满足项'}（求解器未改动任何锁定）`));
  kv.appendChild(el('span', {}, `求解步数 ${r.solverSteps}`));
  summary.appendChild(kv);
  if (r.lengthCheck && r.lengthCheck.EqualTotals && r.status !== 'fair') {
    const warn = el('div', { class: 'reason' });
    warn.style.marginTop = '.45rem';
    warn.textContent = '注意：各队总距离相等，但逐段使用次数不相等；本系统不会因为总距离相等就判定公平。';
    summary.appendChild(warn);
  }

  if (r.status === 'fair') {
    usage.appendChild(teamSummaryTable(r));
  } else {
    const intro = el('div', { class: 'section-note' }, '以下为锁定不变时最接近公平的合法组合，仅用于解释失衡，不是求解结果。');
    usage.appendChild(intro);
    if (r.reference) usage.appendChild(referenceTable(r.reference));
  }
  usage.appendChild(usageTable(state.scenario.course, r.usage));

  if (r.conflicts && (r.conflicts.conflictLocks?.length || r.conflicts.minimalReleaseSet?.length || r.conflicts.note)) {
    conflict.appendChild(conflictReport(r.conflicts));
  }
  if (r.unbalancedEdges && r.unbalancedEdges.length) {
    unbalanced.appendChild(unbalancedReport(r.unbalancedEdges));
  } else if (r.status !== 'fair') {
    const empty = el('div', { class: 'empty' }, '没有失衡路段。');
    unbalanced.appendChild(empty);
  }
}

function teamSummaryTable(r) {
  const wrap = el('div', {});
  wrap.appendChild(el('h4', {}, '各队路线与总距离'));
  const table = el('table', { class: 'mini-table' });
  const thead = el('tr');
  ['队', '各棒路线', '总距离', '段次合计'].forEach((h) => thead.appendChild(el('th', {}, h)));
  table.appendChild(thead);
  for (const team of r.teams) {
    const tr = el('tr');
    const td0 = el('td');
    const dot = el('span', { class: 'swatch' });
    dot.style.display = 'inline-block';
    dot.style.width = '.6rem'; dot.style.height = '.6rem'; dot.style.borderRadius = '50%';
    dot.style.background = teamColor(team.team); dot.style.marginRight = '.3rem';
    td0.appendChild(dot);
    td0.appendChild(el('span', {}, ` 队${team.team}`));
    tr.appendChild(td0);
    const legs = team.legs.map((l) => `第${l.leg}棒 ${l.routeId}`).join('\n');
    const td1 = el('td', { class: 'left' }, legs);
    td1.style.whiteSpace = 'pre-line';
    td1.style.fontFamily = 'var(--mono)';
    td1.style.fontSize = '.7rem';
    tr.appendChild(td1);
    tr.appendChild(el('td', {}, formatMetres(team.totalLength)));
    tr.appendChild(el('td', {}, String(team.segmentUses)));
    table.appendChild(tr);
  }
  wrap.appendChild(table);
  return wrap;
}

function referenceTable(reference) {
  const wrap = el('div', {});
  wrap.appendChild(el('h4', {}, reference.label || '参考组合'));
  const table = el('table', { class: 'mini-table' });
  const thead = el('tr');
  ['队', '各棒路线', '总距离'].forEach((h) => thead.appendChild(el('th', {}, h)));
  table.appendChild(thead);
  for (const team of reference.teams || []) {
    const tr = el('tr');
    tr.appendChild(el('td', {}, `队${team.team}`));
    const td = el('td', { class: 'left' }, team.legs.map((l) => `第${l.leg}棒 ${l.routeId}`).join('\n'));
    td.style.whiteSpace = 'pre-line';
    td.style.fontFamily = 'var(--mono)';
    td.style.fontSize = '.7rem';
    tr.appendChild(td);
    tr.appendChild(el('td', {}, formatMetres(team.totalLength)));
    table.appendChild(tr);
  }
  wrap.appendChild(table);
  return wrap;
}

function usageTable(course, usage) {
  const wrap = el('div', {});
  wrap.appendChild(el('h4', {}, '逐段累计使用次数（公平判定依据）'));
  if (!usage || !usage.length) {
    wrap.appendChild(el('div', { class: 'empty' }, '无使用数据'));
    return wrap;
  }
  const table = el('table', { class: 'mini-table' });
  const thead = el('tr');
  thead.appendChild(el('th', { class: 'left' }, '训练段'));
  thead.appendChild(el('th', {}, '方向'));
  const teamCount = usage[0].counts.length;
  for (let t = 1; t <= teamCount; t++) thead.appendChild(el('th', {}, `队${t}`));
  thead.appendChild(el('th', {}, '差'));
  table.appendChild(thead);
  for (const u of usage) {
    const tr = el('tr');
    tr.appendChild(el('td', { class: 'left edge-id' }, `${u.edgeId} ${u.from}→${u.to}`));
    tr.appendChild(el('td', {}, directionText(u.directions)));
    u.counts.forEach((c) => {
      const td = el('td', {}, String(c));
      if (u.spread !== 0) td.className = c === u.max ? 'diff' : '';
      else td.className = 'same';
      tr.appendChild(td);
    });
    tr.appendChild(el('td', { class: u.spread ? 'diff' : 'same' }, String(u.spread)));
    table.appendChild(tr);
  }
  wrap.appendChild(table);
  return wrap;
}

function directionText(dirs) {
  if (!dirs || dirs.length === 0) return '未声明';
  if (dirs.length === 2) return '双向';
  return dirs[0] === 'reverse' ? '反' : '顺';
}

function conflictReport(c) {
  const wrap = el('div', { class: 'conflict-block' });
  wrap.appendChild(el('h4', {}, '锁定冲突说明（锁定未被自动修改）'));
  if (c.note) {
    const note = el('div', { class: 'micro' });
    note.textContent = c.note;
    wrap.appendChild(note);
  }
  const flags = el('div', { class: 'kv' });
  flags.appendChild(el('span', {}, `释放全部锁定后公平：${c.allLocksReleasedFair ? '是' : '否'}`));
  flags.appendChild(el('span', {}, `课程本身导致失衡：${c.intrinsicUnfairness ? '是' : '否'}`));
  if (c.evaluations !== undefined) flags.appendChild(el('span', {}, `冲突评估 ${c.evaluations} 次`));
  wrap.appendChild(flags);

  if (c.individuallyBlockingLocks && c.individuallyBlockingLocks.length) {
    const h = el('div', { class: 'micro' }, '单条阻塞锁定（仅释放这一条即恢复公平）：');
    wrap.appendChild(h);
    for (const lock of c.individuallyBlockingLocks) {
      wrap.appendChild(lockChip(lock, '', true));
    }
  }
  if (c.minimalReleaseSet && c.minimalReleaseSet.length) {
    wrap.appendChild(el('div', { class: 'micro' }, '最小释放候选（需教练确认后才应解除，系统不会自动解除）：'));
    for (const lock of c.minimalReleaseSet) {
      wrap.appendChild(lockChip(lock, '', false));
    }
  }
  if (c.conflictLocks && c.conflictLocks.length) {
    wrap.appendChild(el('div', { class: 'micro' }, '冲突锁定明细：'));
    for (const lc of c.conflictLocks) {
      const item = el('div', { class: 'conflict-item' + (lc.invalidRoute ? ' invalid' : '') });
      const head = el('div');
      head.appendChild(el('span', { class: 'mono' }, `队${lc.team} 第${lc.leg}棒 → ${lc.routeId}`));
      if (lc.invalidRoute) head.appendChild(el('span', { class: 'tag bad' }, '非法路线'));
      if (lc.individuallyBlocking) head.appendChild(el('span', { class: 'tag warn' }, '单条阻塞'));
      if (lc.inMinimalReleaseSet) head.appendChild(el('span', { class: 'tag' }, '最小释放候选'));
      item.appendChild(head);
      if (lc.forcedEdges && lc.forcedEdges.length) {
        item.appendChild(el('div', { class: 'micro' }, `锁定迫使通过：${lc.forcedEdges.join(' → ')}`));
      }
      item.appendChild(el('div', { class: 'micro' }, lc.reason || ''));
      wrap.appendChild(item);
    }
  }
  return wrap;
}

function lockChip(lock, extraClass, individually) {
  const chip = el('div', { class: 'conflict-item' + (individually ? '' : '') },
    `队${lock.team}·第${lock.leg}棒 → ${lock.routeId}（路线锁定）`);
  return chip;
}

function unbalancedReport(edges) {
  const wrap = el('div', { class: 'unbalanced-block' });
  wrap.appendChild(el('h4', {}, `失衡路段（逐段次数不一致，共 ${edges.length} 段）`));
  const table = el('table', { class: 'mini-table' });
  const thead = el('tr');
  ['训练段', '方向', '长度', '各队次数', '差', '判定'].forEach((h) => thead.appendChild(el('th', {}, h)));
  table.appendChild(thead);
  for (const e of edges) {
    const tr = el('tr');
    tr.appendChild(el('td', { class: 'left edge-id' }, `${e.edgeId} ${e.from}→${e.to}`));
    tr.appendChild(el('td', {}, directionText(e.directions)));
    tr.appendChild(el('td', {}, formatMetres(e.length)));
    tr.appendChild(el('td', {}, (e.teamCounts || []).join(' / ')));
    tr.appendChild(el('td', { class: 'diff' }, String(e.spread)));
    let verdict = '组合选择导致';
    if (e.unavoidable) verdict = '课程本身导致';
    else if (e.forcedByLock) verdict = '锁定迫使';
    const td = el('td', {}, verdict);
    tr.appendChild(td);
    table.appendChild(tr);
  }
  wrap.appendChild(table);
  const detail = el('div', { class: 'micro' });
  for (const e of edges) {
    detail.appendChild(el('div', {}, `${e.edgeId}：共同可取值 ${(e.commonValues || []).join('/') || '无'}；${e.reason || ''}`));
  }
  wrap.appendChild(detail);
  return wrap;
}
