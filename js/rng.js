/*!
 * rng.js — 可复现随机种子工具（无依赖，浏览器经典脚本 / Node CommonJS 共用）
 *
 * 教学演示要求“可复现随机种子”：同一个种子必须产生同一条试次序列、
 * 同一块合成纹理。这里使用：
 *   - mulberry32：单状态 uint32 伪随机数发生器，可保存/恢复状态；
 *   - xmur3(hashSeed)：把任意文本种子（如 "PSY-2026-A"）哈希成 uint32。
 */
(function (root, factory) {
  'use strict';
  var api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) {
    root.PsychDemo = root.PsychDemo || {};
    root.PsychDemo.Rng = api;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  /** mulberry32：返回 [0,1) 浮点随机函数；附带 getState/setState。 */
  function mulberry32(seed) {
    var a = (seed >>> 0) || 0x9e3779b9;
    function next() {
      a |= 0;
      a = (a + 0x6D2B79F5) | 0;
      var t = Math.imul(a ^ (a >>> 15), 1 | a);
      t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    }
    next.getState = function () { return a >>> 0; };
    next.setState = function (s) { a = s >>> 0; };
    return next;
  }

  /** xmur3 字符串哈希 → uint32（同输入同输出）。 */
  function hashSeed(text) {
    var str = String(text);
    var h = 1779033703 ^ str.length;
    for (var i = 0; i < str.length; i++) {
      h = Math.imul(h ^ str.charCodeAt(i), 3432918353);
      h = (h << 13) | (h >>> 19);
    }
    h = Math.imul(h ^ (h >>> 16), 2246822507);
    h = Math.imul(h ^ (h >>> 13), 3266489909);
    return (h ^ (h >>> 16)) >>> 0;
  }

  /** 把任意种子输入（数字或文本）归一为 uint32。 */
  function seedFromText(seed) {
    if (typeof seed === 'number' && Number.isFinite(seed)) return seed >>> 0;
    return hashSeed(String(seed == null ? '' : seed));
  }

  /** 由会话种子 + 试次序号 + 阶梯号派生该试次专用种子（试次可独立复现）。 */
  function trialSeed(sessionSeed, trialIndex, staircaseId) {
    return hashSeed(sessionSeed + '|trial|' + trialIndex + '|' + staircaseId);
  }

  /** 两个 uint32 混合，用于纹理图案等二级派生。 */
  function mix32(a, b) {
    var h = (a >>> 0) ^ Math.imul((b >>> 0) + 0x9e3779b9, 0x85ebca6b);
    h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35);
    return (h ^ (h >>> 16)) >>> 0;
  }

  return {
    mulberry32: mulberry32,
    hashSeed: hashSeed,
    seedFromText: seedFromText,
    trialSeed: trialSeed,
    mix32: mix32
  };
});
