/* 口腔动作教学板 — 练习会话与编辑事务
 *
 * 稳定性质：
 * 1. 姿态只保存解剖坐标；视图镜像只发生在显示层（见 model.projectPoint）。
 * 2. 相邻姿态插值逐点采样，触及局部活动边界或硬腭时，标记整段无法平滑过渡。
 * 3. 播放暂停在中间时拖动控制点，创建分支姿态；原始练习姿态保持不变。
 */

import {
  CONTROL_IDS,
  CONTROL_META,
  clonePoint,
  makePoseId,
  normalizePose,
  validatePose,
  resolvePoint,
  interpolatePose,
  analyzePoses,
  unprojectPoint,
  serializeExercise,
  deserializeExercise,
} from './model.js';
function clonePose(p) {
  return normalizePose({
    id: p.id,
    label: p.label,
    studentLeft: p.studentLeft,
    studentRight: p.studentRight,
    points: CONTROL_IDS.reduce((acc, id) => {
      acc[id] = clonePoint(p.points[id]);
      return acc;
    }, {}),
  });
}

function cloneBranch(b) {
  return {
    id: b.id,
    label: b.label,
    poseId: b.poseId || b.pose.id,
    t: b.t,
    adjustedControl: b.adjustedControl || null,
    fork: b.fork
      ? {
        fromPoseId: b.fork.fromPoseId,
        toPoseId: b.fork.toPoseId,
        fromIndex: b.fork.fromIndex ?? null,
        toIndex: b.fork.toIndex ?? null,
      }
      : null,
    pose: clonePose(b.pose),
  };
}

export function cloneExercise(exercise) {
  return {
    schema: exercise.schema || 'oral-motor-board/v1',
    title: exercise.title || '未命名练习',
    view: exercise.view === 'frontal' ? 'frontal' : 'side',
    mirror: exercise.mirror !== false,
    poses: exercise.poses.map(clonePose),
    branches: (exercise.branches || []).map(cloneBranch),
    branchOf: exercise.branchOf || null,
  };
}

export function createSession(exercise) {
  const ex = cloneExercise(exercise);
  const first = ex.poses[0] ? ex.poses[0].id : null;
  return {
    exercise: ex,
    selectedPoseId: first,
    selection: first ? { kind: 'pose', id: first } : null,
    paused: null,
    playback: { position: 0, playing: false, speed: 1, includeBranches: true },
    lastAction: null,
    log: [],
  };
}

export function selectedEntry(state) {
  if (!state.selection) return null;
  if (state.selection.kind === 'branch') {
    const b = state.exercise.branches.find((x) => x.id === state.selection.id);
    return b ? { kind: 'branch', branch: b, pose: b.pose } : null;
  }
  const p = state.exercise.poses.find((x) => x.id === state.selection.id);
  return p ? { kind: 'pose', pose: p } : null;
}

export function selectedPose(state) {
  return selectedEntry(state)?.pose || null;
}

export function branchesOf(state) {
  return state.exercise.branches;
}

export function selectPose(state, poseId) {
  const base = state.exercise.poses.find((p) => p.id === poseId);
  if (base) {
    state.selection = { kind: 'pose', id: poseId };
    state.selectedPoseId = poseId;
    state.paused = null;
    return true;
  }
  const branch = state.exercise.branches.find((b) => b.pose.id === poseId || b.poseId === poseId);
  if (branch) {
    state.selection = { kind: 'branch', id: branch.id };
    state.selectedPoseId = branch.pose.id;
    state.paused = null;
    return true;
  }
  return false;
}

/* ---------- 播放序列 ---------- */

/* 基础姿态按顺序播放；分支按 fork 关系插到其 from→to 之间（含由分支派生的段）。
 * includeBranches=false 时只播放原始练习。 */
export function buildPlaybackSequence(exercise, includeBranches = true) {
  const items = exercise.poses.map((p, baseIndex) => ({
    pose: p, viaBranch: false, baseIndex,
  }));
  if (!includeBranches) return items;

  const pending = (exercise.branches || [])
    .filter((b) => b && b.fork)
    .slice()
    .sort((a, b) => a.t - b.t);

  // 迭代插入：处理可放在当前序列中的分支，直到稳定。
  // 这允许"分支上的分支"沿播放链继续插入。
  let progressed = true;
  while (progressed && pending.length) {
    progressed = false;
    for (let pi = pending.length - 1; pi >= 0; pi--) {
      const b = pending[pi];
      const fromIdx = items.findIndex((it) => it.pose.id === b.fork.fromPoseId);
      if (fromIdx < 0) continue;
      const forkKey = `${b.fork.fromPoseId}->${b.fork.toPoseId}`;
      const after = items[fromIdx + 1];
      // 允许插在 from 之后：后续要么是对应 to，要么是同 fork 点的其他分支。
      if (!after) continue;
      const canInsert = after.pose.id === b.fork.toPoseId
        || (after.viaBranch && after.forkKey === forkKey);
      if (!canInsert) continue;

      // 同 fork 点内按 t 排序；相同 t 时保持插入顺序稳定。
      let pos = fromIdx + 1;
      while (pos < items.length) {
        const it = items[pos];
        const sameFork = (it.pose.id === b.fork.toPoseId && !it.viaBranch)
          ? false
          : it.viaBranch && it.forkKey === forkKey;
        if (!sameFork) break;
        if (it.forkT > b.t) break;
        pos += 1;
      }
      items.splice(pos, 0, {
        pose: b.pose,
        viaBranch: true,
        branchId: b.id,
        branchIndex: pi,
        baseIndex: items[fromIdx].baseIndex,
        forkT: b.t,
        forkFrom: b.fork.fromPoseId,
        forkTo: b.fork.toPoseId,
        forkKey,
      });
      pending.splice(pi, 1);
      progressed = true;
    }
  }
  return items;
}

/* 播放序列中每段的过渡分析（含分支插入段）。 */
export function analyzePlayback(exercise, includeBranches = true) {
  const seq = buildPlaybackSequence(exercise, includeBranches);
  const segments = analyzePoses(seq.map((s) => s.pose));
  return segments.map((seg) => ({ ...seg, viaBranch: seq[seg.index].viaBranch && seq[seg.index + 1].viaBranch }));
}

/* ---------- 暂停 ---------- */

/* 在基础姿态 i 与 i+1 之间的 t 处暂停。 */
export function pauseBetween(state, fromIndex, t) {
  const from = state.exercise.poses[fromIndex];
  const to = state.exercise.poses[fromIndex + 1];
  if (!from || !to) return null;
  return pauseAtIds(state, from.id, to.id, t, fromIndex);
}

/* 按姿态 id 暂停（支持播放序列里由分支派生的段）。 */
export function pauseAtIds(state, fromId, toId, t, fromIndex = null) {
  const from = findPoseById(state, fromId);
  const to = findPoseById(state, toId);
  if (!from || !to) return null;
  const k = Math.min(0.999, Math.max(0.001, Number(t)));
  state.paused = {
    fromIndex: fromIndex ?? state.exercise.poses.findIndex((p) => p.id === fromId),
    fromPoseId: from.id,
    toPoseId: to.id,
    t: k,
    fromIsBranch: Boolean(findBranchByPoseId(state, fromId)),
    toIsBranch: Boolean(findBranchByPoseId(state, toId)),
  };
  state.selection = null;
  state.selectedPoseId = null;
  state.lastAction = { kind: 'pause', ...state.paused };
  return state.paused;
}

export function findPoseById(state, id) {
  const base = state.exercise.poses.find((p) => p.id === id);
  if (base) return base;
  const b = state.exercise.branches.find((x) => x.pose.id === id || x.poseId === id);
  return b ? b.pose : null;
}

export function findBranchByPoseId(state, id) {
  return state.exercise.branches.find((x) => x.pose.id === id || x.poseId === id) || null;
}

export function clearPause(state) {
  if (!state.paused) return false;
  state.lastAction = { kind: 'unpause' };
  state.paused = null;
  return true;
}

export function pausedSnapshot(state) {
  if (!state.paused) return null;
  const from = findPoseById(state, state.paused.fromPoseId);
  const to = findPoseById(state, state.paused.toPoseId);
  if (!from || !to) return null;
  return interpolatePose(from, to, state.paused.t);
}

/* ---------- 拖动控制点 ---------- */

/* displayPoint 使用当前视图的显示坐标；先反投影为解剖坐标再写。
 * 暂停中：分叉；未暂停：修改选中的姿态。 */
export function dragControl(state, controlId, displayPoint, view, mirror) {
  if (!CONTROL_META[controlId]) throw new Error('未知控制点: ' + controlId);
  const anatomical = unprojectPoint(displayPoint, view, mirror);
  if (state.paused) return forkFromPause(state, controlId, anatomical);
  return editSelectedPose(state, controlId, anatomical);
}

function editSelectedPose(state, controlId, anatomical) {
  const entry = selectedEntry(state);
  if (!entry) return { kind: 'none', reason: '没有选中姿态' };
  const next = resolvePoint(controlId, anatomical);
  const prev = entry.pose.points[controlId];
  const unchanged = prev[0] === next[0] && prev[1] === next[1];
  entry.pose.points[controlId] = next;
  state.lastAction = {
    kind: 'edit',
    poseId: entry.pose.id,
    control: controlId,
    before: clonePoint(prev),
    after: clonePoint(next),
    unchanged,
  };
  state.log.push(state.lastAction);
  return {
    kind: 'pose',
    poseId: entry.pose.id,
    control: controlId,
    point: clonePoint(next),
    clamped: !unchanged && (prev[0] !== next[0] || prev[1] !== next[1]),
    unchanged,
  };
}

/* 关键事务：暂停中拖动一定创建新分支，原练习的姿态全部保持原样。 */
export function forkFromPause(state, controlId, anatomicalPoint) {
  const p = state.paused;
  if (!p) throw new Error('只能在暂停的过渡中间分叉');
  const from = findPoseById(state, p.fromPoseId);
  const to = findPoseById(state, p.toPoseId);
  if (!from || !to) throw new Error('暂停位置对应的姿态不存在');

  const snapshot = interpolatePose(from, to, p.t);
  // 原始姿态的完整深拷贝，用于断言未被修改。
  const originalsBefore = state.exercise.poses.map((x) => clonePose(x));
  const branchesBefore = state.exercise.branches.map((b) => JSON.stringify(cloneBranch(b)));
  // 也保护当前暂停的 from/to（若它们本身是分支）。
  const pausePosesBefore = [clonePose(from), clonePose(to)];

  const safePoint = resolvePoint(controlId, anatomicalPoint);
  const branchPose = {
    id: makePoseId('branch-pose'),
    label: `分支：${from.label} → ${to.label} @ ${(p.t * 100).toFixed(0)}%`,
    studentLeft: `暂停在「${from.label}」到「${to.label}」的 ${(p.t * 100).toFixed(0)}% 处，`
      + `只调整了${CONTROL_META[controlId].label}；这是一个新分支。`,
    studentRight: '原始练习姿态保持不变；可继续播放、再分叉或保存练习。',
    points: CONTROL_IDS.reduce((acc, id) => {
      acc[id] = id === controlId ? clonePoint(safePoint) : clonePoint(snapshot.points[id]);
      return acc;
    }, {}),
  };

  const branch = {
    id: makePoseId('branch'),
    label: branchPose.label,
    poseId: branchPose.id,
    t: p.t,
    adjustedControl: controlId,
    fork: {
      fromPoseId: from.id,
      toPoseId: to.id,
      fromIndex: p.fromIsBranch ? null : p.fromIndex,
      toIndex: p.toIsBranch ? null : p.fromIndex + 1,
    },
    pose: branchPose,
  };

  state.exercise.branches.push(branch);
  state.selection = { kind: 'branch', id: branch.id };
  state.selectedPoseId = branchPose.id;
  // 暂停保持激活：同一暂停点可继续产生并列分支。
  state.lastAction = {
    kind: 'fork',
    branchId: branch.id,
    poseId: branchPose.id,
    originalUntouched: true,
    pause: { ...p },
    control: controlId,
    before: snapshot.points[controlId],
    after: safePoint,
  };
  state.log.push(state.lastAction);

  // 验证已有姿态与既有分支确实一字未动（防御性断言，测试也会覆盖）。
  const originalsAfter = state.exercise.poses.map((x) => clonePose(x));
  for (let i = 0; i < originalsBefore.length; i++) {
    if (JSON.stringify(originalsBefore[i]) !== JSON.stringify(originalsAfter[i])) {
      throw new Error('内部错误：分叉修改了原始姿态');
    }
  }
  for (let i = 0; i < branchesBefore.length; i++) {
    if (JSON.stringify(cloneBranch(state.exercise.branches[i])) !== branchesBefore[i]) {
      throw new Error('内部错误：分叉修改了既有分支');
    }
  }

  return {
    kind: 'branch',
    branch,
    poseId: branchPose.id,
    originalUntouched: true,
    clamped: Boolean(
      anatomicalPoint[0] !== safePoint[0] || anatomicalPoint[1] !== safePoint[1],
    ),
    point: clonePoint(safePoint),
    snapshotPoint: clonePoint(snapshot.points[controlId]),
  };
}

/* 直接编辑指定姿态（用于暂停分叉后的同一手势后续拖动，避免每次
 * pointermove 都新建分支）。 */
export function editPoseById(state, poseId, controlId, displayPoint, view, mirror) {
  if (!CONTROL_META[controlId]) throw new Error('未知控制点: ' + controlId);
  const anatomical = unprojectPoint(displayPoint, view, mirror);
  const pose = findPoseById(state, poseId);
  if (!pose) return { kind: 'none', reason: '姿态不存在' };
  const next = resolvePoint(controlId, anatomical);
  const prev = pose.points[controlId];
  const unchanged = prev[0] === next[0] && prev[1] === next[1];
  pose.points[controlId] = next;
  state.lastAction = {
    kind: 'edit-branch',
    poseId,
    control: controlId,
    before: clonePoint(prev),
    after: clonePoint(next),
    unchanged,
  };
  return { kind: 'pose', poseId, control: controlId, point: clonePoint(next), unchanged };
}

/* ---------- 姿态编辑（文字、排序、新建） ---------- */

export function updatePoseText(state, poseId, field, value) {
  if (!['label', 'studentLeft', 'studentRight'].includes(field)) {
    throw new Error('不支持的文字字段: ' + field);
  }
  const pose = findPoseById(state, poseId);
  if (!pose) return null;
  pose[field] = String(value);
  state.lastAction = { kind: 'text', poseId, field };
  state.log.push(state.lastAction);
  return pose;
}

export function movePose(state, poseId, dir) {
  const idx = state.exercise.poses.findIndex((p) => p.id === poseId);
  if (idx < 0) return false;
  const target = idx + dir;
  if (target < 0 || target >= state.exercise.poses.length) return false;
  const [p] = state.exercise.poses.splice(idx, 1);
  state.exercise.poses.splice(target, 0, p);
  state.lastAction = { kind: 'reorder', poseId, from: idx, to: target };
  state.log.push(state.lastAction);
  return true;
}

export function addBlankPose(state, template = null) {
  const src = template || state.exercise.poses[state.exercise.poses.length - 1];
  const points = {};
  for (const id of CONTROL_IDS) {
    points[id] = src && src.points[id] ? clonePoint(src.points[id]) : clonePoint(CONTROL_META[id].anchor);
  }
  const pose = normalizePose({
    id: makePoseId('pose'),
    label: `新姿态 ${state.exercise.poses.length + 1}`,
    studentLeft: '（在此填写面向学生左侧的说明）',
    studentRight: '（在此填写面向学生右侧的说明）',
    points,
  });
  const at = src ? state.exercise.poses.findIndex((p) => p.id === src.id) + 1 : state.exercise.poses.length;
  state.exercise.poses.splice(at, 0, pose);
  state.selection = { kind: 'pose', id: pose.id };
  state.selectedPoseId = pose.id;
  state.paused = null;
  return pose;
}

/* ---------- 保存 / 重开 ---------- */

export function saveExercise(state) {
  return serializeExercise({
    ...state.exercise,
    branches: state.exercise.branches,
  });
}

export function openExercise(text) {
  const { exercise, report, branchReport } = deserializeExercise(text);
  const state = createSession(exercise);
  state.log.push({ kind: 'open', title: exercise.title });
  return { state, report, branchReport };
}

/* ---------- 报告辅助 ---------- */

export function validateState(state) {
  const out = new Map();
  for (const p of state.exercise.poses) out.set(p.id, validatePose(p));
  for (const b of state.exercise.branches) out.set(b.pose.id, validatePose(b.pose));
  return out;
}

export function segmentSummary(segments) {
  return segments.map((s) => ({
    index: s.index,
    fromLabel: s.fromLabel,
    toLabel: s.toLabel,
    status: s.status,
    messages: s.problems.map((p) => p.message),
  }));
}
