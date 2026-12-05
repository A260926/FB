/*!
 * texture.js — 可复现的合成灰度纹理 + Canvas 绘制
 *
 * 每块纹理 = 一个由会话种子派生的确定性“空间偏移场”（低频斑块 + 高频颗粒），
 * 左右两块共用同一场、只平移平均灰度，因此唯一的实验变量就是亮度差。
 * 不加载任何图片、不发起网络请求；同一 trialSeed 永远生成同一像素。
 */
(function (root, factory) {
  'use strict';
  var Rng = (typeof require === 'function') ? require('./rng.js') : root.PsychDemo.Rng;
  var Engine = (typeof require === 'function') ? require('./engine.js') : root.PsychDemo.Engine;
  var api = factory(Rng, Engine);
  if (typeof module === 'object' && module.exports) module.exports = api;
  if (root) {
    root.PsychDemo = root.PsychDemo || {};
    root.PsychDemo.Texture = api;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (Rng, Engine) {
  'use strict';

  /**
   * 生成确定性偏移场，长度 w*h，取值约 [-1,1]。
   * 低频部分：(gridN+1)^2 个随机格点做双线性插值，形成斑块纹理；
   * 高频部分：逐像素确定性颗粒。两者按固定比例混合并归一。
   */
  function generatePattern(seed, width, height, opts) {
    opts = opts || {};
    var w = width || 256, h = height || 256;
    var gridN = opts.gridN || 7;
    var coarseMix = opts.coarseMix == null ? 0.72 : opts.coarseMix;
    var rnd = Rng.mulberry32(seed >>> 0);

    var gw = gridN + 1, gh = gridN + 1;
    var grid = new Float64Array(gw * gh);
    for (var i = 0; i < grid.length; i++) grid[i] = rnd() * 2 - 1;

    var field = new Float32Array(w * h);
    var cellW = w / gridN, cellH = h / gridN;
    for (var y = 0; y < h; y++) {
      var gy = y / cellH;
      var y0 = Math.min(gridN - 1, Math.floor(gy));
      var fy = gy - y0;
      fy = fy * fy * (3 - 2 * fy); // smoothstep
      for (var x = 0; x < w; x++) {
        var gx = x / cellW;
        var x0 = Math.min(gridN - 1, Math.floor(gx));
        var fx = gx - x0;
        fx = fx * fx * (3 - 2 * fx);

        var g00 = grid[y0 * gw + x0];
        var g10 = grid[y0 * gw + x0 + 1];
        var g01 = grid[(y0 + 1) * gw + x0];
        var g11 = grid[(y0 + 1) * gw + x0 + 1];
        var top = g00 + (g10 - g00) * fx;
        var bot = g01 + (g11 - g01) * fx;
        var coarse = top + (bot - top) * fy;

        var fine = rnd() * 2 - 1;
        var off = coarse * coarseMix + fine * (1 - coarseMix);
        field[y * w + x] = Math.max(-1, Math.min(1, off * 1.15));
      }
    }
    return { seed: seed >>> 0, width: w, height: h, offsets: field };
  }

  /** 把偏移场按平均灰度 mean 与幅度 amp（灰度级）渲染成 RGBA 字节。 */
  function buildImageData(pattern, mean, amp) {
    var w = pattern.width, h = pattern.height;
    var data = new Uint8ClampedArray(w * h * 4);
    var offs = pattern.offsets;
    for (var i = 0, p = 0; i < offs.length; i++, p += 4) {
      var g = Math.round(mean + offs[i] * amp);
      if (g < 0) g = 0; else if (g > 255) g = 255;
      data[p] = g; data[p + 1] = g; data[p + 2] = g; data[p + 3] = 255;
    }
    return { width: w, height: h, data: data };
  }

  /**
   * 由试次记录（trial.texture + trial.sideBright）生成左右两块图像。
   * 左右共用同一偏移场，仅平均灰度不同。
   */
  function renderPair(trial) {
    var t = trial.texture;
    var pattern = generatePattern(t.seed, t.width, t.height, { gridN: 7 });
    var leftMean = trial.sideBright === 'L' ? t.meanBright : t.meanDark;
    var rightMean = trial.sideBright === 'R' ? t.meanBright : t.meanDark;
    return {
      pattern: pattern,
      left: buildImageData(pattern, leftMean, t.patternAmp),
      right: buildImageData(pattern, rightMean, t.patternAmp)
    };
  }

  /** 把 {width,height,data} 画到 canvas（使用 ctx.createImageData，便于测试替身）。 */
  function paintToCanvas(canvas, image) {
    if (!canvas || !canvas.getContext) return false;
    var ctx = canvas.getContext('2d');
    if (!ctx) return false;
    canvas.width = image.width;
    canvas.height = image.height;
    var img = ctx.createImageData ? ctx.createImageData(image.width, image.height) : null;
    if (img && img.data) {
      img.data.set(image.data);
      ctx.putImageData(img, 0, 0);
    } else if (typeof ImageData !== 'undefined') {
      ctx.putImageData(new ImageData(new Uint8ClampedArray(image.data), image.width, image.height), 0, 0);
    }
    return true;
  }

  /** 统计图像灰度均值（测试与自检用）。 */
  function meanLuminance(image) {
    var sum = 0, n = image.width * image.height;
    for (var i = 0; i < image.data.length; i += 4) sum += image.data[i];
    return sum / n;
  }

  return {
    generatePattern: generatePattern,
    buildImageData: buildImageData,
    renderPair: renderPair,
    paintToCanvas: paintToCanvas,
    meanLuminance: meanLuminance
  };
});
