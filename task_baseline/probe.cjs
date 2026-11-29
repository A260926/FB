const { readFileSync } = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const ctx = vm.createContext({ console, module: {exports: {}}, setTimeout, clearTimeout, setInterval, clearInterval });
ctx.global = ctx;

for (const src of ['timbre.dev.js', 'src/modules/scissor.js', 'src/objects/tape.js']) {
  vm.runInContext(readFileSync(src, 'utf8'), ctx, { filename: src });
}
const sample = vm.runInContext(`
  const s = new timbre.modules.Scissor({
    samplerate: 44100, buffer: [Float32Array.of(0.25, 0.5, 0.75, 1)]
  });
  const stream = new timbre.modules.Scissor.TapeStream(s, 44100);
  stream.fetch(4)[0][1];
`, ctx);
assert.ok(sample > 0);
