// 教学台状态机：工作图（可随时编辑）+ 各次运行的不可变快照与轨迹。
//
// 版本规则（对应需求“反传暂停时改图 → 旧带子后续步骤失效，保留旧计算作对照，
// 再从新版重算”）：
// - 任何语义编辑（输入值、节点、连线、输出权重、等值策略、载入材料）都让工作图
//   rev +1，并基于新图生成一条新 Run；
// - 旧的当前 Run 被标记 superseded，并记录 invalidAt（暂停时已经走到的位置），
//   该位置之后的旧步骤在界面上标记为“已失效”，但整条旧轨迹与数值保留用于对照；
// - 纯布局移动（节点坐标）不产生新版本。
//
// 浏览器 UI 与 Node 测试都使用本类，因此改版/失效/持久化逻辑有可执行测试。

import {
  createGraph,
  cloneGraph,
  addNode as modelAddNode,
  removeNode as modelRemoveNode,
  addEdge as modelAddEdge,
  removeEdge as modelRemoveEdge,
  setInputValue,
  setNodeLabel,
  setInputConstant,
  addOutput,
  removeOutput,
  setOutputWeight,
} from './model.js';
import { computeRun } from './ad.js';
import { buildPreset } from './presets.js';

export const STORAGE_KEY = 'autodiff-teaching-station:v1';
export const STATE_APP = 'autodiff-teaching-station';

export class Studio {
  // data 为 saveState 写出的 JSON 对象；不传则以“共享节点”材料启动。
  constructor(data = null) {
    this.tiePolicy = data?.tiePolicy ?? 'average';
    this.graph = data?.graph ? reviveGraph(data.graph) : buildPreset('shared');
    this.runs = Array.isArray(data?.runs) ? data.runs : [];
    this.activeRunId = data?.activeRunId ?? null;
    this.viewRunId = data?.viewRunId ?? null;
    // 当前（最新）运行的播放游标：pos = 已揭示前向步数，bpos = 已揭示反向步数。
    this.pos = Number.isInteger(data?.pos) ? data.pos : 0;
    this.bpos = Number.isInteger(data?.bpos) ? data.bpos : 0;
    // 浏览历史旧版本时各自独立的游标。
    this.viewCursors = data?.viewCursors ?? {};
    this.updatedAt = data?.updatedAt ?? null;

    if (!this.activeRunId || !this.runs.some((r) => r.id === this.activeRunId)) {
      const run = this.createRun('初始材料：共享节点');
      this.activeRunId = run.id;
    }
    if (this.viewRunId && !this.runs.some((r) => r.id === this.viewRunId)) {
      this.viewRunId = null;
    }
  }

  get activeRun() {
    return this.runs.find((r) => r.id === this.activeRunId) ?? null;
  }

  // 画布/讲解当前展示的运行：浏览旧版本时是旧 Run，否则是最新 Run。
  get displayRun() {
    return this.runs.find((r) => r.id === this.viewRunId) ?? this.activeRun;
  }

  get isViewingOld() {
    return Boolean(this.viewRunId) && this.viewRunId !== this.activeRunId;
  }

  cursorOf(run) {
    if (!run || run.id === this.activeRunId) {
      return { pos: this.pos, bpos: this.bpos };
    }
    return this.viewCursors[run.id] ?? { pos: 0, bpos: 0 };
  }

  setCursor(run, cursor) {
    if (!run) return;
    if (run.id === this.activeRunId) {
      this.pos = cursor.pos;
      this.bpos = cursor.bpos;
    } else {
      this.viewCursors[run.id] = { pos: cursor.pos, bpos: cursor.bpos };
    }
  }

  // 旧运行失效边界：已执行到的步数上限。null 表示整条带子都有效。
  invalidCap(run) {
    if (!run?.invalidAt) return { f: run?.fsteps.length ?? 0, b: run?.bsteps.length ?? 0 };
    if (run.invalidAt.phase === 'backward') {
      return { f: run.fsteps.length, b: run.invalidAt.at };
    }
    return { f: run.invalidAt.at, b: 0 };
  }

  createRun(reason = '') {
    const run = computeRun(this.graph, {
      seq: this.runs.length + 1,
      reason,
      tiePolicy: this.tiePolicy,
    });
    this.runs.push(run);
    return run;
  }

  // 所有语义编辑的唯一入口：归档旧带 → 改图 → 生成新带。
  commit(mutator, reason) {
    const oldRun = this.activeRun;
    const invalidAt = oldRun ? this.captureInvalidAt(oldRun) : null;

    const result = mutator(this.graph) ?? null;
    this.graph.rev = (this.graph.rev || 1) + 1;

    if (oldRun && oldRun.id !== this.activeRunId) {
      // 理论上 activeRun 始终是最新；防御性处理。
    }
    if (oldRun) {
      oldRun.superseded = true;
      oldRun.invalidAt = invalidAt;
      oldRun.invalidReason = reason;
    }

    const newRun = this.createRun(reason);
    if (oldRun) {
      oldRun.supersededBy = newRun.id;
      newRun.supersedes = oldRun.id;
    }
    this.activeRunId = newRun.id;
    this.viewRunId = null; // 改版后回到新版画面
    this.pos = 0;
    this.bpos = 0;
    this.updatedAt = new Date().toISOString();
    return { run: newRun, previous: oldRun, result };
  }

  // 记录“暂停点”：优先反传进度（需求场景），否则前向进度。
  captureInvalidAt(run) {
    const c = this.cursorOf(run);
    if (c.bpos > 0) return { phase: 'backward', at: c.bpos };
    if (c.pos > 0) return { phase: 'forward', at: c.pos };
    return null;
  }

  // ---- 语义编辑封装（供 UI 与测试调用）----

  addNodeOfType(type, pos) {
    let node;
    const out = this.commit((g) => {
      node = modelAddNode(g, type, pos ?? {});
    }, `添加${typeName(type)}节点`);
    return { ...out, node };
  }

  deleteNode(nodeId) {
    return this.commit((g) => modelRemoveNode(g, nodeId), '删除节点');
  }

  connect(from, to, slot) {
    let connection;
    const out = this.commit((g) => {
      connection = modelAddEdge(g, { from, to, slot });
    }, '修改连线');
    return { ...out, connection };
  }

  deleteEdge(edgeId) {
    return this.commit((g) => modelRemoveEdge(g, edgeId), '删除连线');
  }

  changeInputValue(nodeId, value) {
    return this.commit((g) => setInputValue(g, nodeId, value), '修改输入数值');
  }

  changeLabel(nodeId, label) {
    return this.commit((g) => setNodeLabel(g, nodeId, label), '重命名节点');
  }

  changeConstant(nodeId, constant) {
    return this.commit((g) => setInputConstant(g, nodeId, constant), constant ? '标记为常数' : '取消常数标记');
  }

  setOutput(nodeId, enabled, weight = 1) {
    return this.commit((g) => {
      if (enabled) addOutput(g, nodeId, weight);
      else removeOutput(g, nodeId);
    }, enabled ? '设为输出' : '取消输出标记');
  }

  changeOutputWeight(nodeId, weight) {
    return this.commit((g) => setOutputWeight(g, nodeId, weight), '修改输出权重');
  }

  setTiePolicy(policy) {
    if (policy === this.tiePolicy) return null;
    this.tiePolicy = policy;
    return this.commit(() => {}, `最大值等值策略：${policy}`);
  }

  loadPreset(preset) {
    const graph = preset?.build ? preset.build() : buildPreset(preset?.id ?? 'shared');
    return this.replaceGraph(graph, `载入材料：${preset?.title ?? preset?.id ?? 'shared'}`);
  }

  // 用任意图替换工作图（载入材料 / 从历史版本恢复）。
  replaceGraph(graph, reason) {
    const oldRun = this.activeRun;
    const invalidAt = oldRun ? this.captureInvalidAt(oldRun) : null;
    this.graph = reviveGraph(cloneGraph(graph));
    this.graph.rev = (this.graph.rev || 1) + 1;
    if (oldRun) {
      oldRun.superseded = true;
      oldRun.invalidAt = invalidAt;
      oldRun.invalidReason = reason;
    }
    const newRun = this.createRun(reason);
    if (oldRun) {
      oldRun.supersededBy = newRun.id;
      newRun.supersedes = oldRun.id;
    }
    this.activeRunId = newRun.id;
    this.viewRunId = null;
    this.pos = 0;
    this.bpos = 0;
    this.updatedAt = new Date().toISOString();
    return { run: newRun, previous: oldRun };
  }

  // 从某次历史运行的快照恢复图，作为新的当前版本继续编辑。
  restoreRunAsGraph(runId) {
    const run = this.runs.find((r) => r.id === runId);
    if (!run) throw new Error('找不到该运行版本');
    return this.replaceGraph(run.graph, `恢复运行 #${run.seq} 的图版本`);
  }

  viewRun(runId) {
    this.viewRunId = runId;
  }

  backToCurrent() {
    this.viewRunId = null;
  }

  // 纯布局移动：只改坐标，不产生运行版本。
  moveNodeLayout(nodeId, x, y) {
    const n = this.graph.nodes.find((nd) => nd.id === nodeId);
    if (n) {
      n.x = x;
      n.y = y;
      this.updatedAt = new Date().toISOString();
    }
  }

  serialize() {
    return {
      app: STATE_APP,
      format: 1,
      savedAt: new Date().toISOString(),
      tiePolicy: this.tiePolicy,
      graph: this.graph,
      runs: this.runs,
      activeRunId: this.activeRunId,
      viewRunId: this.viewRunId,
      pos: this.pos,
      bpos: this.bpos,
      viewCursors: this.viewCursors,
    };
  }

  static fromJSON(data) {
    if (!data || data.app !== STATE_APP) throw new Error('不是本教学台的保存文件');
    return new Studio(data);
  }
}

function reviveGraph(g) {
  // 保存/导入的图理论上是纯 JSON；这里补全可能缺失的字段，保证旧文件可恢复。
  return {
    rev: Number(g?.rev) || 1,
    nodes: Array.isArray(g?.nodes) ? g.nodes : [],
    edges: Array.isArray(g?.edges) ? g.edges : [],
    outputs: Array.isArray(g?.outputs) ? g.outputs : [],
  };
}

function typeName(type) {
  const names = {
    input: '标量输入', add: '加法', sub: '减法', mul: '乘法',
    div: '除法', square: '平方', exp: '指数', max: '最大值',
  };
  return names[type] ?? type;
}

export { createGraph };
