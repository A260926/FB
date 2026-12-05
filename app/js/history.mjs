// history.mjs — 步骤历史、撤销/重做与逐步播放。
// 保存的讲解 = 初始模型快照 + 一串带标签的动作；重放可逐步恢复每次上穿决定。
import { applyAction, clone, createModel } from './model.mjs';

export function createStore(initialModel = createModel()) {
  return {
    base: clone(initialModel), // 讲解起点（示例载入时的模型）
    past: [], // { action, label, model(动作之后的快照), time }
    future: [], // 撤销后暂存，用于重做
    present: clone(initialModel),
    cursor: 0, // 播放位置：已执行到第几步
  };
}

// 执行一个动作并记入历史；任何新动作都会清空重做栈。
export function dispatch(store, action, label) {
  const model = applyAction(store.present, action);
  store.past.push({ action, label: label || labelFor(action), time: Date.now(), model });
  store.present = model;
  store.future = [];
  store.cursor = store.past.length;
  return model;
}

export function undo(store) {
  const step = store.past.pop();
  if (!step) return null;
  store.future.unshift(step);
  store.present = store.past.length
    ? store.past[store.past.length - 1].model
    : clone(store.base);
  store.cursor = store.past.length;
  return step;
}

export function redo(store) {
  const step = store.future.shift();
  if (!step) return null;
  store.past.push(step);
  store.present = step.model;
  store.cursor = store.past.length;
  return step;
}

export function canUndo(store) {
  return store.past.length > 0;
}

export function canRedo(store) {
  return store.future.length > 0;
}

// ---------- 播放：把历史游标移动到指定步骤（游标处的模型即时派生，不污染历史） ----------

export function stepCount(store) {
  return store.past.length;
}

export function modelAt(store, index) {
  const total = store.past.length;
  const at = Math.max(0, Math.min(index, total));
  if (at === 0) return clone(store.base);
  return clone(store.past[at - 1].model);
}

export function seek(store, index) {
  store.cursor = Math.max(0, Math.min(index, store.past.length));
  return modelAt(store, store.cursor);
}

// ---------- 讲解的序列化与重放 ----------

export function serializeLesson(store, meta = {}) {
  return JSON.stringify(
    {
      format: 'knot-lesson/v1',
      meta,
      base: store.base,
      steps: store.past.map(({ action, label, time }) => ({ action, label, time })),
    },
    null,
    2,
  );
}

export function replayLesson(data) {
  const lesson = typeof data === 'string' ? JSON.parse(data) : data;
  if (lesson.format !== 'knot-lesson/v1') throw new Error('讲解文件格式不被支持');
  const store = createStore(lesson.base);
  for (const step of lesson.steps) {
    dispatch(store, step.action, step.label);
  }
  return store;
}

// 逐步重放：生成 { index, label, action, model } 序列，首项是初始状态。
export function* replayFrames(lesson) {
  const data = typeof lesson === 'string' ? JSON.parse(lesson) : lesson;
  let model = clone(data.base);
  yield { index: 0, label: '初始结形', action: null, model: clone(model) };
  for (let i = 0; i < data.steps.length; i += 1) {
    const { action, label } = data.steps[i];
    model = applyAction(model, action);
    yield { index: i + 1, label, action, model: clone(model) };
  }
}

// 历史面板与提示使用的中文动作描述。
export function labelFor(action) {
  switch (action.type) {
    case 'addRope': return `添加${action.rope.closed ? '绳环' : '绳子'}`;
    case 'movePoint': return '拖动整理版面（不改变上下关系）';
    case 'addPoint': return '插入绳上节点（分裂绳段，次序保留）';
    case 'deletePoint': return '删除节点（合并绳段，次序保留）';
    case 'toggleClosed': return '切换开口/封闭';
    case 'setOrigin': return '更换循环阅读起点';
    case 'renameRope': return '重命名绳子';
    case 'confirmCrossing':
      return `确认交叉 ${action.crossingId}：指定上穿绳股`;
    case 'flipCrossing':
      return `翻转交叉 ${action.crossingId}：上穿 ⇄ 下穿`;
    case 'deleteCrossing': return `移除待确认点 ${action.crossingId}`;
    default: return action.type;
  }
}
