// routing-core.js —— 纯路由逻辑（无 DOM 依赖），浏览器与 Node 校验脚本共用。
//
// 图约定与 Go 端 domain.go 完全一致：
//   routes[seat] = 该席位选择的输入源；值为 'floor'（会场原声）或另一个席位 ID。
//   边的方向是“席位 -> 它的输入源”。
// 环路输出以席位顺序中最靠前的节点规范化起点，并在末尾重复起点，
// 例如 en -> de -> fr -> en 输出 ["en","de","fr","en"]
// （与 fixtures/sample.json 的 expectedCycle 约定相同）。

export const FLOOR = 'floor';

/**
 * 枚举候选路由图中的全部简单环路。
 * @param {Record<string,string>} routes  seat -> source
 * @param {string[]} order 席位固定顺序（用于环路规范化与确定性排序）
 * @returns {string[][]} 每个环路为带闭合重复点的节点数组
 */
export function findCycles(routes, order) {
  const index = new Map(order.map((id, i) => [id, i]));
  const reported = new Set();
  const cycles = [];

  for (const start of order) {
    const trail = [];
    const pos = new Map();
    let cur = start;
    for (;;) {
      const src = routes[cur];
      if (!src || src === FLOOR) break;
      if (pos.has(cur)) {
        const loop = trail.slice(pos.get(cur));
        let minIdx = 0;
        for (let i = 1; i < loop.length; i++) {
          if ((index.get(loop[i]) ?? Number.MAX_SAFE_INTEGER) <
              (index.get(loop[minIdx]) ?? Number.MAX_SAFE_INTEGER)) {
            minIdx = i;
          }
        }
        const rotated = loop.slice(minIdx).concat(loop.slice(0, minIdx));
        const key = rotated.join('|');
        if (!reported.has(key)) {
          reported.add(key);
          cycles.push(rotated.concat(rotated[0]));
        }
        break;
      }
      pos.set(cur, trail.length);
      trail.push(cur);
      cur = src;
    }
  }

  cycles.sort((a, b) => {
    const ia = index.get(a[0]) ?? 9999;
    const ib = index.get(b[0]) ?? 9999;
    if (ia !== ib) return ia - ib;
    return a.join(',') < b.join(',') ? -1 : 1;
  });
  return cycles;
}

/**
 * 计算某个席位的音频流向链路（音频方向：源头 -> … -> 目标席位）。
 * 例如 routes = {ja:'en', en:'floor'}，focus='ja'
 *   => ['floor','en','ja']
 */
export function flowChain(routes, focus) {
  const stored = [focus];
  const seen = new Set();
  let cur = focus;
  for (;;) {
    const src = routes[cur];
    if (!src || src === FLOOR) break;
    if (seen.has(cur)) break;
    seen.add(cur);
    stored.push(src);
    cur = src;
  }
  return [FLOOR, ...stored.reverse()];
}

/** 把草稿修改叠加到服务端当前路由上，得到整单候选方案。 */
export function candidateRoutes(currentRoutes, edits) {
  return { ...currentRoutes, ...edits };
}

/**
 * 冲突后以最新版本为基础合并草稿：保留操作员自己的全部修改，
 * 其余席位采用服务端最新生效路由。返回新的 edits（不变）与 baseRevision。
 */
export function rebaseDraft(edits, latestRevision) {
  return { edits: { ...edits }, baseRevision: latestRevision };
}

/** 把环路数组格式化为可读字符串，如 ["en","de","fr","en"] => "en → de → fr → en"。 */
export function formatCycle(cycle) {
  return cycle.join(' → ');
}

/** 统计草稿相对当前路由真正发生变化的席位。 */
export function diffEdits(currentRoutes, edits) {
  return Object.entries(edits)
    .filter(([seat, source]) => currentRoutes[seat] !== source)
    .map(([seat, source]) => ({ seat, source }));
}
