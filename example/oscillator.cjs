const assert = require('node:assert/strict');
const {DSP, Oscillator} = require('../dsp.js');
const osc = new Oscillator(DSP.SINE, 1000, 0.5, 48, 48000);
const buffer = Array.from(osc.generate());
assert(Math.abs(buffer[12] - 0.5) < 1e-8);
assert(Math.abs(buffer[36] + 0.5) < 1e-8);
assert(Math.abs(osc.generate()[0]) < 1e-8);
console.log('oscillator samples=48 peak=0.5 cycle_boundary=zero');
