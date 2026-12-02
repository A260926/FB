'use strict';
// Standalone differential fuzz check (not part of the test suite).
const {TimelineOscillator: TO, DSP} = require('../dsp.js');
const wf = (p) => Math.sin(DSP.TWO_PI * p);

function ref(opts) {
  const sr = opts.sampleRate, amp = opts.amplitude, total = opts.sampleCount;
  const ev = opts.events.map((e, i) => ({e, i})).sort((a, b) => {
    if (a.e.sample !== b.e.sample) return a.e.sample - b.e.sample;
    const pa = (a.e.type === 'noteOn' || a.e.type === 'noteOff') ? 1 : 0;
    const pb = (b.e.type === 'noteOn' || b.e.type === 'noteOff') ? 1 : 0;
    return pa - pb || a.i - b.i;
  });
  let f = opts.frequency, ph = 0, ramp = null, next = 0;
  const env = opts.envelope;
  let stage = 'idle', lvl = 0, rem = 0, del = 0;
  const A = (env.attack || 0) * sr, D = (env.decay || 0) * sr, R = (env.release || 0) * sr, S = env.sustainLevel;
  function dec() { lvl = 1; if (D <= 0 || S >= 1) { lvl = S; stage = 'sustain'; } else { stage = 'decay'; rem = D; del = (S - 1) / D; } }
  function atk() { if (A <= 0) { lvl = 1; dec(); } else if (lvl >= 1) { dec(); } else { stage = 'attack'; rem = A; del = (1 - lvl) / A; } }
  function off() { if (stage === 'idle' || lvl <= 0) { stage = 'idle'; lvl = 0; return; } if (R <= 0) { stage = 'idle'; lvl = 0; return; } stage = 'release'; rem = R; del = -lvl / R; }
  const out = new Float64Array(total);
  for (let n = 0; n < total; n++) {
    while (next < ev.length && ev[next].e.sample === n) {
      const e = ev[next].e;
      if (e.type === 'noteOn') atk();
      else if (e.type === 'noteOff') off();
      else if (typeof e.ramp === 'number' && e.ramp !== 0) {
        ramp = {t: null, s: e.ramp, left: null};
        if ((e.frequency - f) * e.ramp > 0) ramp.t = e.frequency;
      } else if (e.duration !== undefined && e.duration > 0) {
        ramp = {t: e.frequency, s: (e.frequency - f) / e.duration, left: e.duration};
      } else { f = e.frequency; ramp = null; }
      next++;
    }
    out[n] = wf(ph) * amp * lvl;
    ph += f / sr; if (ph >= 1) ph -= Math.floor(ph);
    if (ramp) {
      if (ramp.left !== null) {
        ramp.left -= 1;
        if (ramp.left <= 0) { f = ramp.t; ramp = null; }
      }
      if (ramp) {
        f += ramp.s;
        if (ramp.t !== null && ((ramp.s > 0 && f >= ramp.t) || (ramp.s < 0 && f <= ramp.t))) { f = ramp.t; ramp = null; }
        if (f < 0) { f = 0; ramp = null; }
      }
    }
    if (stage === 'attack') { rem--; if (rem <= 0) { lvl = 1; dec(); } else { lvl += del; if (lvl > 1) lvl = 1; } }
    else if (stage === 'decay') { rem--; if (rem <= 0) { lvl = S; stage = 'sustain'; } else { lvl += del; if (lvl < S) lvl = S; if (lvl > 1) lvl = 1; } }
    else if (stage === 'sustain') lvl = S;
    else if (stage === 'release') { rem--; if (rem <= 0) { lvl = 0; stage = 'idle'; } else { lvl += del; if (lvl <= 0) { lvl = 0; stage = 'idle'; } } }
  }
  return out;
}

function rng(seed) { return () => { seed = (seed * 48271) % 2147483647; return seed / 2147483647; }; }
const r = rng(7);
let fails = 0;
for (let trial = 0; trial < 500; trial++) {
  const sr = 100 + (r() * 3000 | 0);
  const total = 50 + Math.floor(r() * 500);
  const events = []; let s = 0;
  while (s < total) {
    s += Math.floor(r() * 30); if (s >= total) break; const k = r();
    if (k < 0.4) events.push({sample: s, type: 'frequency', frequency: Math.floor(r() * 800)});
    else if (k < 0.55) events.push({sample: s, type: 'frequency', frequency: Math.floor(r() * 800), duration: Math.floor(r() * 40) + 1});
    else if (k < 0.7) events.push({sample: s, type: 'frequency', frequency: Math.floor(r() * 800), ramp: (r() - 0.5) * 3});
    else if (k < 0.85) events.push({sample: s, type: 'noteOn'});
    else events.push({sample: s, type: 'noteOff'});
  }
  const opts = {
    waveform: DSP.SINE, amplitude: 0.5 + r() * 0.5, sampleRate: sr,
    frequency: Math.floor(r() * 500),
    envelope: {attack: r() * 0.01, decay: r() * 0.01, sustainLevel: r(), release: r() * 0.01},
    events, sampleCount: total, blockSize: 1 + Math.floor(r() * 64)
  };
  const a = TO.render(opts);
  const b = ref(opts);
  for (let i = 0; i < total; i++) {
    if (Math.abs(a[i] - b[i]) > 1e-12) { console.log('FAIL trial', trial, 'sample', i, a[i], b[i]); fails++; break; }
  }
}
console.log('fuzz done, fails', fails);
