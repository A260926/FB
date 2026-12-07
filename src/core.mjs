// src/core.mjs
// 无障碍播报调试台的纯逻辑状态机。
//
// 这里没有 DOM、没有定时器、没有 speechSynthesis：
// - createAnnouncer() 返回初始 state；
// - send(state, event) 不修改入参，返回 { state, effects }；
// - effect 只有三种：speak / interrupt / suppress。
//
// 合并与播放规则（与任务契约一一对应）：
// 1. notice 以 entity + revision 判断新旧；同一 entity 更高 revision 的 progress
//    取代“尚未开始播放”的旧 progress（从待播队列移除并记录原因）。
// 2. success / error 终态删除同一 entity 尚未播放的 progress；已经开始/播过的
//    内容保留在 notices / records 历史里，不消失。
// 3. 不同 entity 永不合并；即使 text 完全相同也各自有意义（不做字符串去重）。
// 4. assertive 立即抢占正在播的 polite：产出 interrupt（含被打断 id）与新 speak。
//    被打断的 polite 在恢复时：若同 entity 之后出现更高 revision 的更新，只读
//    最新状态；否则用新的 utteranceId 从头重播一次。
// 5. 每次 speak 都分配新的 utteranceId；done 只在携带的 utteranceId 与当前
//    播报一致时结束当前段；旧 utteranceId 的迟到 done 被忽略。
// 6. source=form 的 error，若 errorId 出现在最近一次 focus 的 describedErrorIds
//    中（即已由当前焦点控件的 aria-describedby 内联呈现），该通知标记 suppressed，
//    不产生 speak；focus 变化不回溯补播；新 revision 作为新通知正常参与判定。

export function createAnnouncer() {
  return {
    arrivalSeq: 0, // 通知/事件到达序号
    utteranceSeq: 0, // 每次 speak 递增，用于生成唯一 utteranceId
    traceSeq: 0,
    notices: [], // 按到达顺序保存的完整 notice（语义层历史，永不删除）
    records: Object.create(null), // id -> 运行时记录（处置状态、播放历史、合并原因）
    queue: [], // 待播 notice id，按队列位置排列
    current: null, // { id, utteranceId, priority, text } 正在模拟/人工确认的一段
    resume: null, // { id } 被 assertive 打断、等待恢复的 polite 通知 id
    focus: { describedErrorIds: [] }, // 最近一次 focus 事件携带的 errorId 列表
    entityRevision: Object.create(null), // entity -> 已见过的最高 revision
    trace: [], // 转换轨迹：调试台用来展示“为什么合并/打断/抑制”
    stats: {
      notify: 0,
      speak: 0,
      interrupt: 0,
      suppress: 0,
      done: 0,
      staleDone: 0,
      merge: 0,
    },
  };
}

function cloneState(state) {
  // state 全部是可结构化克隆的纯数据；克隆保证 send 的输入不被修改。
  return structuredClone(state);
}

function pushTrace(s, entry) {
  s.traceSeq += 1;
  s.trace.push({ seq: s.traceSeq, ...entry });
}

function recordOf(s, id) {
  return s.records[id];
}

// 发起一段播报：总是产生新的 utteranceId。
function startSpeak(s, id, cause, effects) {
  const rec = recordOf(s, id);
  const notice = rec.notice;
  s.utteranceSeq += 1;
  const utteranceId = `u${s.utteranceSeq}`;
  s.current = {
    id,
    utteranceId,
    priority: notice.priority,
    text: notice.text,
  };
  rec.status = 'speaking';
  rec.plays.push({ utteranceId, ended: null, cause });
  s.stats.speak += 1;
  effects.push({
    type: 'speak',
    id,
    utteranceId,
    text: notice.text,
    priority: notice.priority,
  });
  pushTrace(s, {
    t: 'speak',
    id,
    utteranceId,
    priority: notice.priority,
    text: notice.text,
    cause,
  });
}

function enqueue(s, id, insertAt) {
  const rec = recordOf(s, id);
  rec.status = 'queued';
  if (Number.isInteger(insertAt) && insertAt >= 0 && insertAt <= s.queue.length) {
    s.queue.splice(insertAt, 0, id);
  } else {
    s.queue.push(id);
  }
  pushTrace(s, { t: 'queued', id, position: s.queue.indexOf(id) });
}

// assertive 抢占当前正在播的内容。按契约，抢占对象是正在播的 polite；
// 若当前恰好是另一段 assertive，新的紧急通知同样立即接管（旧段 done 随后失效），
// 但只有被打断的 polite 会进入“恢复”流程。
function preempt(s, newId, effects) {
  const old = s.current;
  if (old) {
    const oldRec = recordOf(s, old.id);
    const lastPlay = oldRec.plays[oldRec.plays.length - 1];
    if (lastPlay && lastPlay.utteranceId === old.utteranceId) {
      lastPlay.ended = 'interrupt';
    }
    oldRec.status = 'interrupted';
    oldRec.interruptedBy = newId;
    s.stats.interrupt += 1;
    effects.push({ type: 'interrupt', id: old.id });
    pushTrace(s, {
      t: 'interrupt',
      id: old.id,
      utteranceId: old.utteranceId,
      priority: old.priority,
      byId: newId,
    });
    if (old.priority === 'polite') {
      s.resume = { id: old.id };
    }
  }
  s.current = null;
  startSpeak(s, newId, 'preempt', effects);
}

// 高 revision 进度取代队列中“尚未开始播”的同实体旧进度。
// 返回新通知应插入的队列位置（沿用最早被取代项的位置，保持到达顺序语义）。
function replaceLowerRevisionProgress(s, notice) {
  let insertAt = -1;
  const kept = [];
  for (const qid of s.queue) {
    const qn = recordOf(s, qid)?.notice;
    if (
      qn &&
      qn.entity === notice.entity &&
      qn.kind === 'progress' &&
      Number(qn.revision) < Number(notice.revision)
    ) {
      const qrec = recordOf(s, qid);
      qrec.status = 'superseded';
      qrec.mergeReason = 'higher-revision-progress';
      qrec.mergeDetail = `同 entity「${notice.entity}」出现 revision ${notice.revision} 的新进度 ${notice.id}，旧进度 ${qid}（revision ${qn.revision}）尚未开始播放，被取代`;
      qrec.replacedBy = notice.id;
      s.stats.merge += 1;
      pushTrace(s, {
        t: 'supersede',
        entity: notice.entity,
        removedId: qid,
        removedRevision: qn.revision,
        byId: notice.id,
        byRevision: notice.revision,
        reason: 'higher-revision-progress',
      });
      if (insertAt === -1) insertAt = kept.length;
      continue;
    }
    kept.push(qid);
  }
  s.queue = kept;
  return insertAt === -1 ? s.queue.length : insertAt;
}

// 终态（success/error）删除同实体尚未播放的 progress。
function removeUnplayedProgressForTerminal(s, notice) {
  const kept = [];
  for (const qid of s.queue) {
    const qn = recordOf(s, qid)?.notice;
    if (qn && qn.entity === notice.entity && qn.kind === 'progress') {
      const qrec = recordOf(s, qid);
      qrec.status = 'terminal-removed';
      qrec.mergeReason = 'terminal-replaces-progress';
      qrec.mergeDetail = `同 entity「${notice.entity}」的终态 ${notice.id}（${notice.kind}，revision ${notice.revision}）删除尚未播放的进度 ${qid}（revision ${qn.revision}）`;
      qrec.removedBy = notice.id;
      s.stats.merge += 1;
      pushTrace(s, {
        t: 'terminal-remove',
        entity: notice.entity,
        removedId: qid,
        removedRevision: qn.revision,
        byId: notice.id,
        terminalKind: notice.kind,
        byRevision: notice.revision,
        reason: 'terminal-replaces-progress',
      });
      continue;
    }
    kept.push(qid);
  }
  s.queue = kept;
}

// 被打断的 polite 恢复时决定读什么：
// 同实体存在 revision 更高的更新 → 取 revision 最高（并列取最晚到达）的那条；
// 否则重播被打断的原通知。
function resolveResume(s, interruptedId) {
  const interrupted = recordOf(s, interruptedId)?.notice;
  if (!interrupted) return { id: interruptedId, mode: 'replay' };
  let latest = null;
  for (const n of s.notices) {
    if (n.entity !== interrupted.entity) continue;
    if (Number(n.revision) <= Number(interrupted.revision)) continue;
    const rec = recordOf(s, n.id);
    if (rec && rec.status === 'suppressed') continue; // 已判定内联呈现的不复活
    if (!latest || Number(n.revision) > Number(latest.revision)) {
      latest = n;
    } else if (Number(n.revision) === Number(latest.revision)) {
      latest = n; // notices 按到达顺序排列，后者更晚
    }
  }
  if (latest) return { id: latest.id, mode: 'latest' };
  return { id: interruptedId, mode: 'replay' };
}

// 当前段结束后推进调度：先处理被打断 polite 的恢复，再按 FIFO 取待播队列。
function pump(s, effects) {
  if (s.resume) {
    const interruptedId = s.resume.id;
    s.resume = null;
    const decision = resolveResume(s, interruptedId);
    const interruptedRec = recordOf(s, interruptedId);
    if (decision.mode === 'latest' && decision.id !== interruptedId) {
      // 最新状态可能已经作为普通排队项进入队列，恢复时直接消费，避免重复播报。
      const qi = s.queue.indexOf(decision.id);
      if (qi !== -1) s.queue.splice(qi, 1);
      interruptedRec.resumeOutcome = { mode: 'latest', usedId: decision.id };
      const latestRec = recordOf(s, decision.id);
      latestRec.resumedFor = interruptedId;
      pushTrace(s, {
        t: 'resume',
        interruptedId,
        mode: 'latest',
        usedId: decision.id,
        detail: `被打断的 ${interruptedId} 恢复时发现同 entity 有更新，只读最新状态 ${decision.id}`,
      });
      startSpeak(s, decision.id, 'resume-latest', effects);
      return;
    }
    interruptedRec.resumeOutcome = { mode: 'replay', usedId: interruptedId };
    pushTrace(s, {
      t: 'resume',
      interruptedId,
      mode: 'replay',
      detail: `被打断的 ${interruptedId} 之后没有更新，用新 utteranceId 从头重播一次`,
    });
    startSpeak(s, interruptedId, 'resume-replay', effects);
    return;
  }

  while (s.queue.length > 0) {
    const id = s.queue.shift();
    const rec = recordOf(s, id);
    if (!rec) continue;
    // 防御：队列维护已经移除合并项；这里再跳过任何不可播状态。
    if (rec.status === 'superseded' || rec.status === 'terminal-removed' || rec.status === 'suppressed') {
      continue;
    }
    startSpeak(s, id, 'queue', effects);
    return;
  }

  s.current = null;
}

function handleNotify(s, notice, effects) {
  if (!notice || typeof notice.id !== 'string') {
    pushTrace(s, { t: 'bad-notify', notice: notice ?? null });
    return;
  }
  s.arrivalSeq += 1;
  s.stats.notify += 1;

  const rec = {
    id: notice.id,
    notice,
    arrivalSeq: s.arrivalSeq,
    status: 'received',
    mergeReason: null,
    mergeDetail: null,
    replacedBy: null,
    removedBy: null,
    interruptedBy: null,
    resumeOutcome: null,
    plays: [],
  };
  s.notices.push(notice);
  s.records[notice.id] = rec;
  pushTrace(s, {
    t: 'notify',
    id: notice.id,
    entity: notice.entity,
    revision: notice.revision,
    kind: notice.kind,
    priority: notice.priority,
    text: notice.text,
    source: notice.source,
    errorId: notice.errorId ?? null,
    at: notice.at ?? null,
  });

  // 同文本不同 entity：明确记录“不去重”，两个实体的相同提示各有意义。
  for (const prior of s.notices.slice(0, -1)) {
    if (
      prior.text === notice.text &&
      prior.entity !== notice.entity &&
      prior.id !== notice.id
    ) {
      pushTrace(s, {
        t: 'same-text-different-entity',
        id: notice.id,
        entity: notice.entity,
        text: notice.text,
        otherId: prior.id,
        otherEntity: prior.entity,
        deduped: false,
        detail: `与 ${prior.id} 文本相同，但 entity（${prior.entity} ≠ ${notice.entity}）不同，不做字符串去重`,
      });
    }
  }

  // 规则 6：表单内联错误已由当前焦点控件的 aria-describedby 呈现 → suppressed。
  if (
    notice.source === 'form' &&
    notice.kind === 'error' &&
    notice.errorId &&
    Array.isArray(s.focus.describedErrorIds) &&
    s.focus.describedErrorIds.includes(notice.errorId)
  ) {
    rec.status = 'suppressed';
    rec.mergeReason = 'inline-describedby';
    rec.mergeDetail = `errorId「${notice.errorId}」已通过当前焦点控件的 aria-describedby 内联呈现，后台通知不再播报`;
    s.stats.suppress += 1;
    effects.push({
      type: 'suppress',
      id: notice.id,
      errorId: notice.errorId,
      reason: 'inline-describedby',
    });
    pushTrace(s, {
      t: 'suppress',
      id: notice.id,
      errorId: notice.errorId,
      reason: 'inline-describedby',
      detail: rec.mergeDetail,
    });
    return;
  }

  // 过期 revision 防护：同 entity 已见过更高 revision，迟到的低版本不再入队。
  const knownRevision = s.entityRevision[notice.entity];
  if (knownRevision !== undefined && Number(notice.revision) < Number(knownRevision)) {
    rec.status = 'stale';
    rec.mergeReason = 'stale-revision';
    rec.mergeDetail = `entity「${notice.entity}」已处理到 revision ${knownRevision}，本通知 revision ${notice.revision} 为过期内容`;
    s.stats.merge += 1;
    pushTrace(s, {
      t: 'stale-revision',
      id: notice.id,
      entity: notice.entity,
      revision: notice.revision,
      knownRevision,
      reason: 'stale-revision',
    });
    return;
  }
  if (knownRevision === undefined || Number(notice.revision) > Number(knownRevision)) {
    s.entityRevision[notice.entity] = Number(notice.revision);
  }

  // 规则 1/2：先维护待播队列中的合并/终态替换。
  let insertAt;
  if (notice.kind === 'progress') {
    insertAt = replaceLowerRevisionProgress(s, notice);
  } else {
    insertAt = s.queue.length;
  }
  if (notice.kind === 'success' || notice.kind === 'error') {
    removeUnplayedProgressForTerminal(s, notice);
    // 终态清理可能缩短队列；插入位置仅用于本次新通知入队，取队尾即可。
    insertAt = s.queue.length;
  }

  // 规则 4/调度：空闲立即播；assertive 抢占；其余排队 FIFO。
  if (!s.current) {
    startSpeak(s, notice.id, 'notify', effects);
  } else if (notice.priority === 'assertive') {
    preempt(s, notice.id, effects);
  } else {
    enqueue(s, notice.id, insertAt);
  }
}

function handleDone(s, utteranceId, effects) {
  if (!s.current || s.current.utteranceId !== utteranceId) {
    // 旧 utteranceId 的迟到 done（或重复 done）不结束当前新播报。
    s.stats.staleDone += 1;
    pushTrace(s, {
      t: 'done-stale',
      utteranceId: utteranceId ?? null,
      currentUtteranceId: s.current?.utteranceId ?? null,
      detail: 'done 携带的 utteranceId 与当前播报不一致，忽略',
    });
    return;
  }
  const cur = s.current;
  const rec = recordOf(s, cur.id);
  const lastPlay = rec.plays[rec.plays.length - 1];
  if (lastPlay && lastPlay.utteranceId === cur.utteranceId) {
    lastPlay.ended = 'done';
  }
  rec.status = 'done';
  s.stats.done += 1;
  pushTrace(s, { t: 'done', id: cur.id, utteranceId: cur.utteranceId });
  s.current = null;
  pump(s, effects);
}

function handleFocus(s, describedErrorIds) {
  const ids = Array.isArray(describedErrorIds)
    ? describedErrorIds.filter((x) => typeof x === 'string')
    : [];
  s.focus.describedErrorIds = ids;
  pushTrace(s, { t: 'focus', describedErrorIds: ids });
}

// 主入口：send(state, event) -> { state, effects }。
// event.type: 'notify' | 'done' | 'focus'
export function send(state, event) {
  const s = cloneState(state);
  const effects = [];
  if (!event || typeof event.type !== 'string') {
    return { state: s, effects };
  }
  switch (event.type) {
    case 'notify':
      handleNotify(s, event.notice, effects);
      break;
    case 'done':
      handleDone(s, event.utteranceId, effects);
      break;
    case 'focus':
      handleFocus(s, event.describedErrorIds);
      break;
    default:
      pushTrace(s, { t: 'unknown-event', eventType: event.type });
  }
  return { state: s, effects };
}

export default { createAnnouncer, send };
