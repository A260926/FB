// 确定性伪随机数（mulberry32），让测试可复现。
export function mulberry32(seed) {
  let a = seed >>> 0;
  return function () {
    a |= 0; a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

// 在 [lo, hi] 内取均匀随机数
export const uniform = (rng, lo, hi) => lo + (hi - lo) * rng();
