// 确定性伪随机源：mulberry32（32 位整数种子，全程离线、无外部输入）。
// 同一个种子在浏览器与 Node 中产生完全相同的比特流，保证课堂结果可复现。

export function mulberry32(seed) {
  let a = seed >>> 0;
  return function next() {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

// 生成 n 个二进制极性符号（+1 / -1）。
// 阈值固定为 0.5，不依赖 Math.random，不依赖系统时间。
export function polarSymbols(n, seed) {
  const rand = mulberry32(seed);
  const out = new Array(n);
  for (let i = 0; i < n; i++) out[i] = rand() < 0.5 ? -1 : 1;
  return out;
}
