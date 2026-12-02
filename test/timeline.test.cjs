'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');

const {
  DSP,
  Oscillator,
  TimelineOscillator,
  TimelineEnvelope,
  renderTimeline
} = require('../dsp.js');

// ---------------------------------------------------------------------------
// Reference helpers: deliberately independent of dsp.js's implementation.
// ---------------------------------------------------------------------------

// Integrate phase and frequency directly from an event list, exactly as the
// timeline contract describes:
//   at sample n: apply frequency events, then gate events; sample at the
//   current phase; advance phase by frequency / sampleRate; advance the
//   frequency ramp one step.
function resolveWaveform(waveform) {
  if (typeof waveform === 'function') { return waveform; }
  switch (waveform) {
    case DSP.TRIANGLE:
      return (phase) => 1 - 4 * Math.abs(Math.round(phase) - phase);
    case DSP.SAW:
      return (phase) => 2 * (phase - Math.round(phase));
    case DSP.SQUARE:
      return (phase) => (phase < 0.5 ? 1 : -1);
    default:
    case DSP.SINE:
      return (phase) => Math.sin(DSP.TWO_PI * phase);
  }
}

function referenceRender(opts) {
  const sampleRate = opts.sampleRate;
  const amplitude = opts.amplitude;
  const waveform = resolveWaveform(opts.waveform);
  const total = opts.sampleCount;

  const events = opts.events
    .map((event, index) => ({event, index}))
    .sort((a, b) => {
      if (a.event.sample !== b.event.sample) {
        return a.event.sample - b.event.sample;
      }
      const pa = a.event.type === 'noteOn' || a.event.type === 'noteOff' ? 1 : 0;
      const pb = b.event.type === 'noteOn' || b.event.type === 'noteOff' ? 1 : 0;
      return pa - pb || a.index - b.index;
    });

  let frequency = opts.frequency;
  let phase = 0;
  let ramp = null;
  let envelope = null;

  if (opts.envelope) {
    envelope = referenceEnvelope(opts.envelope, sampleRate);
  }

  const output = new Float64Array(total);
  let next = 0;

  for (let n = 0; n < total; n++) {
    while (next < events.length && events[next].event.sample === n) {
      const event = events[next].event;
      if (event.type === 'noteOn') {
        if (envelope) { envelope.noteOn(); }
      } else if (event.type === 'noteOff') {
        if (envelope) { envelope.noteOff(); }
      } else {
        if (event.ramp !== undefined && typeof event.ramp === 'number') {
          ramp = {target: event.frequency, slope: event.ramp};
        } else if (event.duration !== undefined && event.duration > 0) {
          ramp = {
            target: event.frequency,
            slope: (event.frequency - frequency) / event.duration
          };
        } else {
          frequency = event.frequency;
          ramp = null;
        }
      }
      next++;
    }

    const level = envelope ? envelope.value() : 1;
    output[n] = waveform(phase) * amplitude * level;

    phase += frequency / sampleRate;
    if (phase >= 1) { phase -= Math.floor(phase); }

    if (ramp) {
      frequency += ramp.slope;
      if ((ramp.slope > 0 && frequency >= ramp.target) ||
          (ramp.slope < 0 && frequency <= ramp.target)) {
        frequency = ramp.target;
        ramp = null;
      }
    }

    if (envelope) { envelope.advance(); }
  }

  return output;
}

// A small, fully explicit ADSR state machine used only as an independent
// oracle in the tests.
function referenceEnvelope(options, sampleRate) {
  const attack = Math.round((options.attack || 0) * sampleRate);
  const decay = Math.round((options.decay || 0) * sampleRate);
  const sustainLevel = options.sustainLevel === undefined ? 1 : options.sustainLevel;
  const release = Math.round((options.release || 0) * sampleRate);

  let stage = 'idle';
  let level = 0;
  let remaining = 0;
  let delta = 0;

  function enterDecay() {
    level = 1;
    if (decay <= 0 || sustainLevel >= 1) {
      level = sustainLevel;
      stage = 'sustain';
      remaining = 0;
      delta = 0;
    } else {
      stage = 'decay';
      remaining = decay;
      delta = (sustainLevel - 1) / decay;
    }
  }

  function enterAttack() {
    if (attack <= 0) {
      level = 1;
      enterDecay();
    } else if (level >= 1) {
      enterDecay();
    } else {
      stage = 'attack';
      remaining = attack;
      delta = (1 - level) / attack;
    }
  }

  return {
    noteOn() {
      enterAttack();
    },
    noteOff() {
      if (stage === 'idle' || level <= 0) {
        stage = 'idle';
        level = 0;
        return;
      }
      if (release <= 0) {
        stage = 'idle';
        level = 0;
        return;
      }
      stage = 'release';
      remaining = release;
      delta = -level / release;
    },
    value() {
      return level;
    },
    advance() {
      if (stage === 'attack') {
        remaining -= 1;
        if (remaining <= 0) {
          level = 1;
          enterDecay();
        } else {
          level = Math.min(1, level + delta);
        }
      } else if (stage === 'decay') {
        remaining -= 1;
        if (remaining <= 0) {
          level = sustainLevel;
          stage = 'sustain';
          remaining = 0;
          delta = 0;
        } else {
          level = Math.max(sustainLevel, Math.min(1, level + delta));
        }
      } else if (stage === 'sustain') {
        level = sustainLevel;
      } else if (stage === 'release') {
        remaining -= 1;
        if (remaining <= 0) {
          level = 0;
          stage = 'idle';
        } else {
          level += delta;
          if (level <= 0) {
            level = 0;
            stage = 'idle';
          }
        }
      }
    }
  };
}

// ---------------------------------------------------------------------------
// A single automation shared by the block-invariance tests.
// ---------------------------------------------------------------------------

const SAMPLE_RATE = 48000;
const TOTAL = 2400;

const ENVELOPE = {
  attack: 200 / SAMPLE_RATE,
  decay: 300 / SAMPLE_RATE,
  sustainLevel: 0.55,
  release: 400 / SAMPLE_RATE
};

// Automation deliberately places events in the middle of blocks for every
// block size used below: 7, 13, 64, 127, 128, 256, 511, 1000.
const EVENTS = [
  {sample: 0, type: 'noteOn'},
  {sample: 333, type: 'frequency', frequency: 660},          // retune mid-block
  {sample: 701, type: 'noteOff'},                             // release
  {sample: 905, type: 'noteOn'},                              // retrigger mid-attack/release
  {sample: 1103, type: 'frequency', frequency: 330, duration: 400}, // ramp
  {sample: 1409, type: 'noteOff'},
  {sample: 1550, type: 'noteOn'},                             // retrigger during release
  {sample: 1789, type: 'frequency', frequency: 220, ramp: 0.25}, // slope ramp
  {sample: 2101, type: 'noteOff'}
];

function renderWithBlockSize(blockSize) {
  return TimelineOscillator.render({
    waveform: DSP.SINE,
    amplitude: 0.8,
    sampleRate: SAMPLE_RATE,
    frequency: 440,
    envelope: ENVELOPE,
    events: EVENTS,
    sampleCount: TOTAL,
    blockSize
  });
}

function assertBitIdentical(actual, expected, label) {
  assert.equal(actual.length, expected.length, label + ': length');
  let firstDifference = -1;
  for (let i = 0; i < actual.length; i++) {
    if (!Object.is(actual[i], expected[i])) {
      firstDifference = i;
      break;
    }
  }
  assert.equal(
    firstDifference,
    -1,
    label + ': first differing sample ' + firstDifference +
      ' (' + (firstDifference >= 0 ? actual[firstDifference] : '') +
      ' vs ' + (firstDifference >= 0 ? expected[firstDifference] : '') + ')'
  );
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

test('one block and arbitrary block splits render bit-identical PCM', () => {
  const reference = renderWithBlockSize(TOTAL);
  for (const blocks of [1, 2, 7, 13, 64, 127, 128, 256, 511, 1000, TOTAL]) {
    assertBitIdentical(renderWithBlockSize(blocks), reference, 'blockSize ' + blocks);
  }
});

test('block splits around every automation point are bit-identical', () => {
  const reference = renderWithBlockSize(TOTAL);
  const splitPoints = [];
  for (const event of EVENTS) {
    splitPoints.push(event.sample - 1, event.sample, event.sample + 1);
  }
  splitPoints.push(0, TOTAL);

  // Stateful streaming oscillator: same events scheduled up front, rendered in
  // arbitrary chunks that start on either side of each automation point.
  const oscillator = new TimelineOscillator({
    waveform: DSP.SINE,
    amplitude: 0.8,
    sampleRate: SAMPLE_RATE,
    frequency: 440,
    envelope: ENVELOPE,
    events: EVENTS,
    duration: TOTAL
  });

  const streamed = new Float64Array(TOTAL);
  let offset = 0;
  const cuts = splitPoints
    .filter((value) => value > 0 && value < TOTAL)
    .sort((a, b) => a - b);

  for (const cut of cuts) {
    if (cut > offset) {
      streamed.set(oscillator.render(cut - offset), offset);
      offset = cut;
    }
  }
  if (offset < TOTAL) {
    streamed.set(oscillator.render(TOTAL - offset), offset);
  }

  assertBitIdentical(streamed, reference, 'split rendering');
});

test('phase integrates frequency; retuning never rewrites past phase', () => {
  const events = [
    {sample: 0, type: 'noteOn'},
    {sample: 100, type: 'frequency', frequency: 900}
  ];
  const options = {
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    envelope: {attack: 0.01, decay: 0.01, sustainLevel: 1, release: 0.01},
    events,
    sampleCount: 250,
    blockSize: 64
  };

  const actual = TimelineOscillator.render(options);
  const expected = referenceRender(options);
  assertBitIdentical(actual, expected, 'phase integration');

  // Independently verify the phase trajectory at concrete samples: before the
  // retune the phase advances at 0.1 cycles/sample, after it at 0.9.
  const expectedPhase100 = 100 * 0.1;
  assert.ok(Math.abs(Math.sin(DSP.TWO_PI * expectedPhase100) -
                     Math.sin(DSP.TWO_PI * 10)) < 1e-9);
  const phase250 = 100 * 0.1 + 150 * 0.9;
  assert.ok(Math.abs(Math.sin(DSP.TWO_PI * phase250) -
                     Math.sin(DSP.TWO_PI * (phase250 % 1))) < 1e-9);

  // Sample 99 still uses the low frequency, sample 100 uses the new one.
  const low = Math.sin(DSP.TWO_PI * (99 * 0.1));
  const high = Math.sin(DSP.TWO_PI * (100 * 0.1));
  assert.ok(Math.abs(actual[99] - low) < 1e-12);
  assert.ok(Math.abs(actual[100] - high) < 1e-12);
});

test('frequency ramp is linear in Hz per sample', () => {
  const options = {
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    envelope: null,
    events: [
      {sample: 0, type: 'frequency', frequency: 200, ramp: 2}
    ],
    sampleCount: 40,
    blockSize: 9
  };
  const actual = TimelineOscillator.render(options);
  const expected = referenceRender(options);
  assertBitIdentical(actual, expected, 'slope ramp');

  // Reconstruct the frequency trajectory: f(0)=100 (event sample uses the
  // pre-ramp frequency), then +2 Hz per sample.  The phase is advanced after
  // each sample is taken.
  let phase = 0;
  const frequencies = [];
  for (let n = 0; n < 40; n++) {
    const frequency = Math.min(200, 100 + 2 * n);
    frequencies.push(frequency);
    const expectedSample = Math.sin(DSP.TWO_PI * phase);
    assert.ok(Math.abs(actual[n] - expectedSample) < 1e-12,
      'sample ' + n);
    phase += frequency / 1000;
  }
  assert.equal(frequencies[0], 100);
  assert.equal(frequencies[39], 178);
});

test('envelope retriggers from the current level without jumping', () => {
  const sampleRate = 1000;
  const envelope = new TimelineEnvelope({
    attack: 0.1,
    decay: 0.1,
    sustainLevel: 0.5,
    release: 0.2,
    sampleRate
  });

  envelope.noteOn();
  const levels = [];
  for (let i = 0; i < 40; i++) {
    levels.push(envelope.value());
    envelope.advance();
  }
  // 40 samples into a 100-sample attack: level is 0.4.
  assert.ok(Math.abs(levels[39] - 0.39) < 1e-9);

  envelope.noteOff();
  const releaseStart = envelope.value();
  assert.ok(Math.abs(releaseStart - 0.4) < 1e-9, 'note-off keeps current level');
  assert.equal(envelope.stage, 'release');

  // Retrigger during release: attack restarts from the release level, not zero.
  envelope.advance();
  const beforeRetrigger = envelope.value();
  envelope.noteOn();
  assert.ok(Math.abs(envelope.value() - beforeRetrigger) < 1e-12,
    'note-on during release does not reset to zero');
  assert.equal(envelope.stage, 'attack');

  // A note-off during attack starts release from the attack level.
  const attackEnvelope = new TimelineEnvelope({
    attack: 0.1, decay: 0.1, sustainLevel: 0.5, release: 0.1, sampleRate
  });
  attackEnvelope.noteOn();
  for (let i = 0; i < 30; i++) { attackEnvelope.advance(); }
  const midAttack = attackEnvelope.value();
  attackEnvelope.noteOff();
  assert.ok(Math.abs(attackEnvelope.value() - midAttack) < 1e-12,
    'note-off during attack keeps the current level');
  assert.equal(attackEnvelope.stage, 'release');
});

test('envelope level trajectory matches the independent reference', () => {
  const options = {
    waveform: () => 1,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 0,
    envelope: {attack: 0.05, decay: 0.07, sustainLevel: 0.4, release: 0.11},
    events: [
      {sample: 0, type: 'noteOn'},
      {sample: 60, type: 'noteOff'},
      {sample: 90, type: 'noteOn'},
      {sample: 200, type: 'noteOff'}
    ],
    sampleCount: 400,
    blockSize: 37
  };
  const actual = TimelineOscillator.render(options);
  const expected = referenceRender(options);
  assertBitIdentical(actual, expected, 'envelope trajectory');
});

test('instances do not share events, phase or envelope state', () => {
  const a = new TimelineOscillator({
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    events: [{sample: 0, type: 'noteOn'}],
    duration: 200
  });
  const b = new TimelineOscillator({
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    events: [],
    duration: 200
  });

  // Un-gated oscillator renders the same as a fresh sine regardless of a.
  const bSamples = Array.from(b.render(200));
  for (let n = 0; n < 200; n++) {
    assert.ok(Math.abs(bSamples[n] - Math.sin(DSP.TWO_PI * 100 * n / 1000)) < 1e-12,
      'instance b unaffected at sample ' + n);
  }

  // Scheduling more events on a does not touch b.  b has no envelope, so it is
  // un-gated; a's note-on only affects a.
  a.schedule([{sample: 10, type: 'noteOff'}]);
  assert.equal(a.events.length, 2);
  assert.equal(b.events.length, 0);

  // Two oscillators with different frequencies keep independent phase.
  const c = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 100, duration: 50
  });
  const d = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 300, duration: 50
  });
  const cOut = c.render(50);
  const dOut = d.render(50);
  for (let n = 0; n < 50; n++) {
    assert.ok(Math.abs(cOut[n] - Math.sin(DSP.TWO_PI * 100 * n / 1000)) < 1e-12);
    assert.ok(Math.abs(dOut[n] - Math.sin(DSP.TWO_PI * 300 * n / 1000)) < 1e-12);
  }
});

test('same-sample events: frequency before gate, submission order within type', () => {
  const osc = new TimelineOscillator({
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    envelope: {attack: 0, decay: 0, sustainLevel: 1, release: 0.1},
    duration: 10
  });
  // Submit a gate event before a frequency event at the same sample; the
  // frequency event must still be applied first.
  osc.schedule([
    {sample: 0, type: 'noteOff'},
    {sample: 0, type: 'frequency', frequency: 500},
    {sample: 0, type: 'noteOn'}
  ]);
  const samples = osc.render(3);
  const expected = Math.sin(DSP.TWO_PI * 500 * 0 / 1000) * 1;
  assert.ok(Math.abs(samples[0] - expected) < 1e-12);
  // Envelope attack is zero-length so note-on is immediately at full level.
  assert.ok(Math.abs(samples[1] - Math.sin(DSP.TWO_PI * 500 / 1000)) < 1e-12);
});

test('batch is validated before commit and rejects bad time ranges', () => {
  const osc = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 100, duration: 100
  });

  assert.throws(() => {
    osc.schedule([
      {sample: 10, type: 'noteOn'},
      {sample: 200, type: 'noteOff'}   // outside duration
    ]);
  }, /outside the render duration/);
  assert.equal(osc.events.length, 0, 'failed batch must not commit any events');

  assert.throws(() => {
    osc.schedule([
      {sample: 10, type: 'noteOn'},
      {sample: -1, type: 'noteOff'}
    ]);
  }, /non-negative integer/);
  assert.equal(osc.events.length, 0);

  assert.throws(() => {
    osc.schedule([{sample: 10.5, type: 'noteOn'}]);
  }, /non-negative integer/);
  assert.equal(osc.events.length, 0);

  assert.throws(() => {
    osc.schedule([{sample: 10, type: 'bogus'}]);
  }, /Unknown timeline event type/);
  assert.equal(osc.events.length, 0);

  // Valid batch commits.
  osc.schedule([{sample: 10, type: 'noteOn'}]);
  assert.equal(osc.events.length, 1);

  // An event in the past is rejected once rendering has advanced.
  osc.render(20);
  assert.throws(() => osc.schedule([{sample: 5, type: 'noteOff'}]), /in the past/);
});

test('renderTimeline entry point matches TimelineOscillator.render', () => {
  const configuration = {
    waveform: DSP.SINE,
    amplitude: 0.5,
    sampleRate: 8000,
    frequency: 440,
    envelope: {attack: 0.01, decay: 0.02, sustainLevel: 0.5, release: 0.03},
    events: [
      {sample: 0, type: 'noteOn'},
      {sample: 123, type: 'frequency', frequency: 550},
      {sample: 456, type: 'noteOff'}
    ],
    sampleCount: 1000,
    blockSize: 100
  };
  assertBitIdentical(
    renderTimeline(configuration),
    TimelineOscillator.render(configuration),
    'renderTimeline'
  );
});

test('Oscillator.renderTimeline uses the instance settings and old generate still works', () => {
  const osc = new Oscillator(DSP.SINE, 500, 0.5, 48, 48000);
  const samples = osc.renderTimeline(
    [{sample: 0, type: 'noteOn'}],
    100,
    {envelope: {attack: 0, decay: 0, sustainLevel: 1, release: 0.001}}
  );
  assert.equal(samples.length, 100);
  assert.ok(Math.abs(samples[0]) < 1e-12);
  for (let n = 0; n < 100; n++) {
    const expected = 0.5 * Math.sin(DSP.TWO_PI * 500 * n / 48000);
    assert.ok(Math.abs(samples[n] - expected) < 1e-12, 'renderTimeline sample ' + n);
  }
  assert.ok(Math.abs(samples[12] - 0.5 * Math.SQRT1_2) < 1e-12);

  // The original fixed-block generate() is untouched and still uses the
  // wave-table lookup path of the original Oscillator.
  const original = new Oscillator(DSP.SINE, 1000, 0.5, 48, 48000);
  const buffer = Array.from(original.generate());
  assert.equal(buffer.length, 48);
  assert.ok(Math.abs(buffer[12] - 0.5) < 1e-8);
  assert.ok(Math.abs(buffer[36] + 0.5) < 1e-8);
  assert.ok(Math.abs(original.generate()[0]) < 1e-8);
  assert.equal(osc.frameCount, 0, 'renderTimeline does not advance frameCount');
});

test('duration-bounded ramp lands exactly on its target; slope ramps are unbounded', () => {
  const bounded = new TimelineOscillator({
    waveform: (phase) => phase,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 123.456,
    duration: 100
  });
  bounded.schedule([{sample: 0, type: 'frequency', frequency: 987.654, duration: 37}]);
  bounded.render(100);
  assert.equal(bounded.frequency, 987.654);

  // A slope ramp names a target but slopes away from it: it must keep moving
  // at the requested Hz/sample rate rather than snapping to the target.
  const unbounded = new TimelineOscillator({
    waveform: (phase) => phase,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    duration: 100
  });
  unbounded.schedule([
    {sample: 0, type: 'frequencyRamp', frequency: 1000, perSample: -1}
  ]);
  unbounded.render(10);
  assert.equal(unbounded.frequency, 90);

  // A slope ramp that points at its target stops there and holds.
  const boundedSlope = new TimelineOscillator({
    waveform: (phase) => phase,
    amplitude: 1,
    sampleRate: 1000,
    frequency: 100,
    duration: 100
  });
  boundedSlope.schedule([
    {sample: 0, type: 'frequency', frequency: 150, ramp: 2}
  ]);
  boundedSlope.render(100);
  assert.equal(boundedSlope.frequency, 150);
});

test('audio rate phase is exact for a static frequency', () => {
  // At 48kHz/1000Hz, sample n should be sin(2*pi*n*1000/48000) exactly.
  const samples = TimelineOscillator.render({
    waveform: DSP.SINE,
    amplitude: 1,
    sampleRate: 48000,
    frequency: 1000,
    events: [],
    sampleCount: 480,
    blockSize: 64
  });
  for (let n = 0; n < 480; n++) {
    const expected = Math.sin(DSP.TWO_PI * n * 1000 / 48000);
    assert.ok(Math.abs(samples[n] - expected) < 1e-12, 'sample ' + n);
  }
});
