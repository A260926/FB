'use strict';

// Offline timeline rendering tests.  Runs under plain Node without any audio
// device:  node test/timeline-oscillator.test.cjs

const assert = require('node:assert/strict');
const {DSP, Oscillator, ADSR, TimelineOscillator} = require('../dsp.js');

const SR = 48000;
const TABLE = 2048;
const N = 2400;

// Shared automation.  Times are integer sample numbers counted from frame 0.
//   - transposition lands in the middle of a held note (sample 600)
//   - a frequency ramp starts at 1000, crossing the note-off at 1400
//   - note-off at 1400 enters release; note-on at 1900 re-triggers mid-release
function buildAutomation(osc) {
  const batch = osc.createEventBatch()
    .frequency(600, 660)
    .rampFrequency(1000, 880, 400)
    .frequency(1600, 550)
    .noteOn(100)
    .noteOff(1400)
    .noteOn(1900)
    .noteOff(2200);

  osc.scheduleEvents(batch);
  return osc;
}

function newOsc() {
  return buildAutomation(new TimelineOscillator(
    DSP.SINE, 440, 0.5, SR,
    {attack: 0.005, decay: 0.01, sustain: 0.6, release: 0.02}
  ));
}

function concat(chunks) {
  const total = chunks.reduce((len, c) => len + c.length, 0);
  const out = new Float64Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    out.set(chunk, offset);
    offset += chunk.length;
  }
  return out;
}

// Independent reference: its own phase integration, frequency trajectory and
// envelope state machine.  The oscillator under test reads a 2048-entry sine
// table at a rounded phase, so the reference quantizes the same way rather
// than evaluating a raw sine.
function referencePCM(length) {
  const attackSamples = 240;   // 0.005 s
  const decaySamples = 480;    // 0.01 s
  const sustainLevel = 0.6;
  const releaseSamples = 960;  // 0.02 s

  const sineTable = new Float64Array(TABLE);
  for (let i = 0; i < TABLE; i++) {
    sineTable[i] = Math.sin(DSP.TWO_PI * i / TABLE);
  }

  let segment = 'idle';
  let segmentStart = 0;
  let startLevel = 0;
  let level = 0;
  const levelTrace = new Float64Array(length);

  function gateAt(n) {
    if (n === 100 || n === 1900) return 'noteOn';
    if (n === 1400 || n === 2200) return 'noteOff';
    return null;
  }

  function freqAt(n) {
    if (n < 600) return 440;
    if (n < 1000) return 660;
    if (n < 1400) return 660 + (880 - 660) * ((n - 1000) / 400);
    if (n < 1600) return 880;
    return 550;
  }

  let phase = 0;
  const pcm = new Float64Array(length);

  for (let n = 0; n < length; n++) {
    const gate = gateAt(n);
    if (gate === 'noteOn') {
      startLevel = level;
      segment = 'attack';
      segmentStart = n;
    } else if (gate === 'noteOff') {
      startLevel = level;
      segment = 'release';
      segmentStart = n;
    }

    for (;;) {
      const elapsed = n - segmentStart;
      if (segment === 'idle') {
        level = 0;
        break;
      }
      if (segment === 'attack') {
        if (elapsed >= attackSamples) {
          segment = 'decay';
          segmentStart = n;
          startLevel = 1;
          continue;
        }
        level = startLevel + (1 - startLevel) * (elapsed / attackSamples);
        break;
      }
      if (segment === 'decay') {
        if (elapsed >= decaySamples) {
          segment = 'sustain';
          segmentStart = n;
          startLevel = sustainLevel;
          continue;
        }
        level = 1 + (sustainLevel - 1) * (elapsed / decaySamples);
        break;
      }
      if (segment === 'sustain') {
        level = sustainLevel;
        break;
      }
      // release
      if (elapsed >= releaseSamples) {
        segment = 'idle';
        segmentStart = n;
        startLevel = 0;
        level = 0;
        break;
      }
      level = startLevel - startLevel * (elapsed / releaseSamples);
      break;
    }

    levelTrace[n] = level;

    const f = freqAt(n);
    pcm[n] = sineTable[Math.round(phase) % TABLE] * 0.5 * level;
    phase = (phase + TABLE * f / SR) % TABLE;
  }

  return {pcm, levelTrace, phase};
}

const reference = referencePCM(N);
const probes = [0, 99, 100, 240, 339, 340, 599, 600, 601, 820,
                 999, 1000, 1200, 1399, 1400, 1401, 1599, 1600,
                 1899, 1900, 1901, 2199, 2200, 2201, 2399];

// ---------------------------------------------------------------------------
// 1. One-block render matches an independently integrated reference exactly.
// ---------------------------------------------------------------------------
const whole = newOsc();
const wholePCM = whole.renderTimeline(0, N);

assert.equal(wholePCM.length, N);
for (const n of probes) {
  assert.ok(
    Math.abs(wholePCM[n] - reference.pcm[n]) < 1e-12,
    'sample ' + n + ' differs from independent reference'
  );
}
assert.ok(Math.abs(whole.getPhase() - reference.phase) < 1e-9);

// ---------------------------------------------------------------------------
// 2. Chunked renders are bit-identical to the one-block render.  Chunk points
//    sit immediately before and after the transposition, note-off and the
//    mid-release re-trigger.
// ---------------------------------------------------------------------------
const boundaries = [
  599, 600, 601,        // around transposition
  999, 1000, 1001,      // around ramp start
  1399, 1400, 1401,     // around note-off
  1599, 1600, 1601,     // around second frequency change
  1899, 1900, 1901,     // around mid-release re-trigger
  2199, 2200, 2201      // around second note-off
];

const chunked = newOsc();
const chunks = [];
let cursor = 0;
for (const boundary of boundaries) {
  chunks.push(chunked.renderTimeline(cursor, boundary - cursor));
  cursor = boundary;
}
chunks.push(chunked.renderTimeline(cursor, N - cursor));
const chunkedPCM = concat(chunks);

assert.deepEqual(Array.from(chunkedPCM), Array.from(wholePCM));
assert.equal(chunked.getPhase(), whole.getPhase());
assert.equal(chunked.getEnvelopeLevel(), whole.getEnvelopeLevel());

// A second, unrelated chunking (including size-1 and prime-sized blocks) must
// produce the same PCM as well: block size must not gate the result.
const oddSizes = [7, 1, 13, 29, 1, 37, 101, 1, 53, 17, 31, 1, 43,
                  61, 1, 71, 83, 1, 97, 11, 13, 1, 999, 727];
assert.equal(oddSizes.reduce((a, b) => a + b, 0), N);

const odd = newOsc();
const oddChunks = [];
let oddCursor = 0;
for (const size of oddSizes) {
  oddChunks.push(odd.renderTimeline(oddCursor, size));
  oddCursor += size;
}
assert.deepEqual(Array.from(concat(oddChunks)), Array.from(wholePCM));

// Renders must be contiguous; jumping backwards or skipping samples is rejected.
const jumpy = newOsc();
jumpy.renderTimeline(0, 10);
assert.throws(() => jumpy.renderTimeline(12, 5), /Non-contiguous/);
assert.throws(() => jumpy.renderTimeline(5, 5), /Non-contiguous/);

// ---------------------------------------------------------------------------
// 3. Frequency changes only affect future phase steps; no back-computation.
//    The phase accumulated up to the event sample is untouched, and the ramp
//    interpolates linearly in Hz per sample.
// ---------------------------------------------------------------------------
const rampOsc = newOsc();
rampOsc.renderTimeline(0, 1001);
const phaseAtRampStart = rampOsc.getPhase();
const before = newOsc();
before.renderTimeline(0, 1001);
assert.equal(before.getPhase(), phaseAtRampStart);

assert.equal(rampOsc._frequencyAt(1000), 660);
assert.ok(Math.abs(rampOsc._frequencyAt(1200) - 770) < 1e-9);
assert.ok(Math.abs(rampOsc._frequencyAt(1399) - 879.45) < 1e-9);
assert.equal(rampOsc._frequencyAt(1400), 880);

// Continue past the second frequency change before it can be observed.
rampOsc.renderTimeline(1001, 600);
assert.equal(rampOsc._frequencyAt(1600), 550);

// The transposition does not reset phase: across sample 600 the table position
// keeps advancing by one step, and the new step size applies only afterwards.
const stepOsc = newOsc();
stepOsc.renderTimeline(0, 601);
const refPhase599 = (() => {
  let phase = 0;
  for (let n = 0; n < 600; n++) {
    phase = (phase + TABLE * 440 / SR) % TABLE;
  }
  return phase;
})();
assert.ok(Math.abs(stepOsc.getPhase() -
  (refPhase599 + TABLE * 660 / SR) % TABLE) < 1e-9);

// ---------------------------------------------------------------------------
// 4. Envelope transitions start from the current level: no jump to zero or to
//    the default sustain level.  A square wave's table entries are always +/-1,
//    so |PCM| of a unit-amplitude render is exactly the envelope level and no
//    zero-crossing can hide the level.
// ---------------------------------------------------------------------------
const levelUnitOsc = buildAutomation(new TimelineOscillator(
  DSP.SQUARE, 440, 1, SR,
  {attack: 0.005, decay: 0.01, sustain: 0.6, release: 0.02}
));
const levelUnitPCM = levelUnitOsc.renderTimeline(0, N);
const levelAt = n => Math.abs(levelUnitPCM[n]);

// note-on at 100: the gate was idle before it, and attack starts at level zero
// with elapsed 0, so the first gated sample stays at the previous level.
assert.equal(levelAt(99), 0);
assert.equal(levelAt(100), 0);
assert.ok(levelAt(101) > levelAt(100));

// note-off at 1400: release begins from the held sustain level, with no level
// discontinuity across the gate event.
assert.ok(Math.abs(levelAt(1400) - levelAt(1399)) < 1e-12);
assert.ok(levelAt(1401) < levelAt(1400));

// re-trigger at 1900 while release is still running: attack restarts from the
// current release level instead of snapping to zero.
assert.ok(Math.abs(levelAt(1900) - levelAt(1899)) < 1e-12);
assert.ok(levelAt(1901) > levelAt(1900));

// Explicit per-sample level check against the independent envelope trajectory.
for (const n of probes) {
  assert.ok(
    Math.abs(levelAt(n) - reference.levelTrace[n]) < 1e-12,
    'envelope level mismatch at sample ' + n
  );
}

// ---------------------------------------------------------------------------
// 5. Same-frame ordering: frequency events before gate events; same-kind events
//    keep submission order.  A second frequency event on the same sample wins,
//    and a note-off then note-on leaves the envelope in attack at that sample.
// ---------------------------------------------------------------------------
const order = new TimelineOscillator(DSP.SINE, 440, 1, SR,
  {attack: 0.002, decay: 0, sustain: 1, release: 0.002});
order.scheduleEvents(order.createEventBatch()
  .frequency(50, 220)
  .frequency(50, 330)   // later submission at the same sample wins
  .noteOff(50)
  .noteOn(50));         // gate order: close then reopen -> attack from level
order.renderTimeline(0, 51);
assert.equal(order._frequencyAt(50), 330);
assert.equal(order.envelope.segment, 'attack');

// ---------------------------------------------------------------------------
// 6. Batch validation happens before anything commits, and checks time range
//    and parameters for the whole batch.
// ---------------------------------------------------------------------------
const validated = new TimelineOscillator(DSP.SINE, 440, 1, SR);
validated.renderTimeline(0, 100);

function rejected(build) {
  const osc = new TimelineOscillator(DSP.SINE, 440, 1, SR);
  osc.renderTimeline(0, 100);
  assert.throws(() => osc.scheduleEvents(build(osc.createEventBatch())));
  assert.equal(osc.frequencyEvents.length, 0);
  assert.equal(osc.gateEvents.length, 0);
  // The rejected batch left the instance fully usable.
  osc.scheduleEvents(osc.createEventBatch().noteOn(100));
  const pcm = osc.renderTimeline(100, 2);
  assert.equal(pcm.length, 2);
}

rejected(b => b.frequency(-1, 880));
rejected(b => b.frequency(1.5, 880));
rejected(b => b.frequency(100, 0));
rejected(b => b.frequency(100, NaN));
rejected(b => b.rampFrequency(100, 880, 0));
rejected(b => b.rampFrequency(100, 880, 2.5));
rejected(b => b.noteOn(50));                 // earlier than next rendered sample
rejected(b => b.noteOn(200).frequency(50, 880)); // one bad event poisons the batch

assert.throws(() => new TimelineOscillator(DSP.SINE, 0, 1, SR));
assert.throws(() => new TimelineOscillator(DSP.SINE, 440, 2, SR));
assert.throws(() => new TimelineOscillator(
  DSP.SINE, 440, 1, SR, {attack: -1, decay: 0, sustain: 1, release: 0}));

// ---------------------------------------------------------------------------
// 7. Instances do not share events: automation on one oscillator never leaks
//    into another, even though they share the waveform lookup table.
// ---------------------------------------------------------------------------
const isolated = new TimelineOscillator(DSP.SINE, 220, 0.7, SR);
const isolatedPCM = isolated.renderTimeline(0, N);

const isoSineTable = new Float64Array(TABLE);
for (let i = 0; i < TABLE; i++) {
  isoSineTable[i] = Math.sin(DSP.TWO_PI * i / TABLE);
}
let isoPhase = 0;
for (let n = 0; n < N; n++) {
  const expected = isoSineTable[Math.round(isoPhase) % TABLE] * 0.7;
  assert.ok(Math.abs(isolatedPCM[n] - expected) < 1e-12);
  isoPhase = (isoPhase + TABLE * 220 / SR) % TABLE;
}
assert.equal(isolated.frequencyEvents.length, 0);
assert.equal(isolated.gateEvents.length, 0);

// A second instance with its own automation is unaffected by the first one.
const other = buildAutomation(new TimelineOscillator(DSP.SINE, 440, 0.5, SR,
  {attack: 0.005, decay: 0.01, sustain: 0.6, release: 0.02}));
const otherPCM = other.renderTimeline(0, N);
for (const n of probes) {
  assert.ok(Math.abs(otherPCM[n] - wholePCM[n]) < 1e-12);
}
assert.ok(Math.abs(isolatedPCM[600] - otherPCM[600]) > 1e-6);

// resetTimeline clears all committed events and state.
const reset = newOsc();
reset.renderTimeline(0, 100);
reset.resetTimeline();
assert.equal(reset.nextSample, 0);
assert.equal(reset.getPhase(), 0);
assert.equal(reset.frequencyEvents.length, 0);
assert.equal(reset.gateEvents.length, 0);
assert.equal(reset.getEnvelopeLevel(), 0);

// ---------------------------------------------------------------------------
// 8. The legacy fixed-block API and the original ADSR keep working unchanged.
// ---------------------------------------------------------------------------
const legacy = new Oscillator(DSP.SINE, 1000, 0.5, 48, 48000);
const legacyBuffer = Array.from(legacy.generate());
assert.ok(Math.abs(legacyBuffer[12] - 0.5) < 1e-8);
assert.ok(Math.abs(legacyBuffer[36] + 0.5) < 1e-8);
assert.ok(Math.abs(legacy.generate()[0]) < 1e-8);

const legacyAdsr = new ADSR(0.01, 0.1, 0.5, 0.1, 0.2, 48000);
legacyAdsr.noteOn();
assert.ok(legacyAdsr.value() >= 0);
legacyAdsr.noteOff();
assert.ok(legacyAdsr.isActive());

console.log('timeline renderer: ' + N + ' samples, ' + probes.length +
            ' reference probes, chunk-identical PCM and isolated instances OK');
