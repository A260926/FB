// 详情整体显露控制器：调用时测量并求出完整计划，下一动画帧原子提交。
// 只纵向滚动调用方给定的容器链（由内向外传入），面板仍由 inspector 既有定位器贴在条目下方。
const GAP = 8;
const EPS = 1;
const clamp = (value, min, max) => Math.min(max, Math.max(min, value));
const nearEqual = (a, b) => Math.abs(a - b) <= EPS;
const intersect = (a, b) => ({lo: Math.max(a.lo, b.lo), hi: Math.min(a.hi, b.hi)});
const empty = interval => interval.lo > interval.hi + EPS;

// 逐层求累计滚动量 D_i（层 i 及其内层所有 scrollTop 增量之和）的可行区间。
// 任一层区间为空即整笔不可行：返回 null，绝不试滚。
function buildIntervals(snapshot) {
  const {layers, anchor, panel, viewport} = snapshot;
  const span = anchor.height + GAP + panel.height;
  const intervals = new Array(layers.length);

  for (let i = layers.length - 1; i >= 0; i--) {
    const layer = layers[i];
    const q = anchor.top - layer.fromTop; // 条目相对该层 client 上缘的当前偏移
    // 安全带：insetTop <= q - D_i <= clientHeight - insetBottom - span
    const band = {lo: q - (layer.clientHeight - layer.insetBottom - span), hi: q - layer.insetTop};
    const range = {lo: -layer.scrollTop, hi: layer.maxScroll - layer.scrollTop}; // Δs_i 自身范围
    let feasible;
    if (i < layers.length - 1) {
      // 最内层 D = 自身 Δs；其余层 D_i = Δs_i + D_{i+1}，可行域为 Minkowski 和。
      const inner = intervals[i + 1];
      feasible = intersect(band, {lo: range.lo + inner.lo, hi: range.hi + inner.hi});
    } else {
      feasible = intersect(band, range);
    }
    if (i === 0) {
      // 视口安全带约束总累计量 D_0。
      const view = {lo: anchor.top + span - viewport.bottom, hi: anchor.top - viewport.top};
      feasible = intersect(feasible, view);
    }
    if (empty(feasible)) return null;
    intervals[i] = feasible;
  }
  return intervals;
}

// 从最外层到最内层贪心：先最小化本层相对当前 scrollTop 的移动距离，
// 同距离取较小最终 scrollTop；外层定案后才在内层剩余可行域中继续。
function chooseSteps(snapshot, intervals) {
  const {layers} = snapshot;
  const deltas = new Array(layers.length);
  let allowed = intervals[0]; // 当前层累计量 D_i 的剩余可行域

  for (let i = 0; i < layers.length; i++) {
    const layer = layers[i];
    const range = {lo: -layer.scrollTop, hi: layer.maxScroll - layer.scrollTop}; // Δs_i 自身范围
    const next = i + 1 < layers.length ? intervals[i + 1] : {lo: 0, hi: 0};
    // 存在 innerD ∈ next 使 Δ + innerD ∈ allowed：Δ ∈ allowed ⊖ next（区间减法）。
    const feasible = intersect(range, {lo: allowed.lo - next.hi, hi: allowed.hi - next.lo});
    if (empty(feasible)) return null;
    // 最小化 |Δ|；同距离时较小最终 scrollTop 即较小 Δ。
    const delta = feasible.lo >= 0 ? feasible.lo : feasible.hi <= 0 ? feasible.hi : 0;
    deltas[i] = delta;
    // 定案本层 Δ 后，内层累计量的剩余可行域。
    allowed = intersect(next, {lo: allowed.lo - delta, hi: allowed.hi - delta});
    if (empty(allowed)) return null;
  }

  return layers.map((layer, i) => ({
    layer,
    finalTop: clamp(layer.scrollTop + deltas[i], 0, layer.maxScroll),
  }));
}

// 纯规划：输入与 measure() 同构的测量快照，输出每层最终 scrollTop（外→内）或 null。
export function computePlan(snapshot) {
  const intervals = buildIntervals(snapshot);
  if (!intervals) return null;
  return chooseSteps(snapshot, intervals);
}

export function createRevealController({inspector, containers, viewportInsets = {top: 8, bottom: 8}}) {
  const vpTop = viewportInsets.top ?? 8;
  const vpBottomInset = viewportInsets.bottom ?? 8;
  let disposed = false;
  let active = null; // 等待下一帧提交的请求；同一时刻只保留最新请求

  function cancelActive() {
    const req = active;
    active = null;
    if (req) {
      cancelAnimationFrame(req.raf);
      req.resolve({status: 'cancelled'});
    }
  }

  function measure() {
    // containers 由内向外；规划与提交从最外层开始，故反转。
    const layers = containers.map(entry => {
      const element = entry.element;
      const rect = element.getBoundingClientRect();
      const scrollTop = element.scrollTop;
      const clientHeight = element.clientHeight;
      const scrollHeight = element.scrollHeight;
      return {
        element,
        insetTop: Math.max(0, entry.insetTop),
        insetBottom: Math.max(0, entry.insetBottom),
        fromTop: rect.top + element.clientTop, // 计 clientTop，border 不算可见内容
        clientHeight,
        scrollHeight,
        scrollTop,
        maxScroll: Math.max(0, scrollHeight - clientHeight),
      };
    }).reverse();

    const anchorElement = inspector.anchor;
    const panelElement = inspector.panel;
    const anchorRect = anchorElement.getBoundingClientRect();
    const panelRect = panelElement.getBoundingClientRect();
    const anchorChain = [];
    for (let node = anchorElement.parentElement; node; node = node.parentElement) anchorChain.push(node);

    return {
      layers,
      anchor: {element: anchorElement, top: anchorRect.top, bottom: anchorRect.bottom, height: anchorRect.height},
      panel: {element: panelElement, height: panelRect.height},
      viewport: {top: vpTop, bottom: window.innerHeight - vpBottomInset, innerHeight: window.innerHeight},
      anchorChain,
    };
  }

  function sameAncestry(snapshot) {
    const chain = [];
    for (let node = snapshot.anchor.element.parentElement; node; node = node.parentElement) chain.push(node);
    return chain.length === snapshot.anchorChain.length && chain.every((entry, i) => entry === snapshot.anchorChain[i]);
  }

  // 提交前复核：外部滚动、client 区域、scrollHeight、祖先关系、anchor 矩形、panel 尺寸或连接状态、
  // inspector.opened 任一与测量时不同即放弃，不重新争夺用户位置。
  function stillValid(snapshot, steps) {
    if (disposed || !inspector.opened) return false;
    const panel = snapshot.panel.element;
    if (inspector.panel !== panel || !panel.isConnected || !snapshot.anchor.element.isConnected) return false;
    if (!sameAncestry(snapshot)) return false;
    const anchorRect = snapshot.anchor.element.getBoundingClientRect();
    if (!nearEqual(anchorRect.top, snapshot.anchor.top) || !nearEqual(anchorRect.bottom, snapshot.anchor.bottom)) return false;
    if (!nearEqual(panel.getBoundingClientRect().height, snapshot.panel.height)) return false;
    if (!nearEqual(window.innerHeight, snapshot.viewport.innerHeight)) return false;
    for (const step of steps) {
      const {layer} = step;
      const element = layer.element;
      if (!element.isConnected) return false;
      const rect = element.getBoundingClientRect();
      if (!nearEqual(rect.top + element.clientTop, layer.fromTop)) return false;
      if (!nearEqual(element.clientHeight, layer.clientHeight)) return false;
      if (!nearEqual(element.scrollHeight, layer.scrollHeight)) return false;
      if (!nearEqual(element.scrollTop, layer.scrollTop)) return false;
    }
    return true;
  }

  function reveal() {
    if (disposed) return Promise.resolve({status: 'cancelled'});
    cancelActive(); // 新请求取代旧请求
    if (!inspector.opened) return Promise.resolve({status: 'cancelled'});

    const snapshot = measure();
    const steps = computePlan(snapshot);
    if (!steps) return Promise.resolve({status: 'blocked'});

    return new Promise(resolve => {
      const req = {resolve, raf: 0};
      req.raf = requestAnimationFrame(() => {
        if (active !== req) return; // 已被 cancel/dispose/更新的请求取代
        active = null;
        if (!stillValid(snapshot, steps)) {
          resolve({status: 'cancelled'});
          return;
        }
        // 原子提交：从最外层到最内层依次写入，随后只做既有定位。
        for (const step of steps) step.layer.element.scrollTop = step.finalTop;
        resolve((async () => {
          await inspector.position();
          return {status: 'revealed'};
        })());
      });
      active = req;
    });
  }

  function cancel() {
    if (disposed) return;
    cancelActive();
  }

  function dispose() {
    if (disposed) return;
    disposed = true;
    cancelActive();
  }

  return {reveal, cancel, dispose};
}
