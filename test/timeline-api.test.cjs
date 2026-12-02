'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');

const {
  DSP,
  ADSR,
  TimelineOscillator,
  TimelineEnvelope
} = require('../dsp.js');

test('TimelineEnvelope zero-length segments resolve immediately', () => {
  const envelope = new TimelineEnvelope({
    attack: 0, decay: 0, sustainLevel: 0.7, release: 0, sampleRate: 1000
  });
  assert.equal(envelope.value(), 0);
  envelope.noteOn();
  assert.equal(envelope.value(), 0.7);
  assert.equal(envelope.stage, 'sustain');
  envelope.noteOff();
  assert.equal(envelope.value(), 0);
  assert.equal(envelope.stage, 'idle');
});

test('noteOff while idle is a no-op', () => {
  const envelope = new TimelineEnvelope({
    attack: 0.01, decay: 0.01, sustainLevel: 0.5, release: 0.01, sampleRate: 1000
  });
  envelope.noteOff();
  assert.equal(envelope.value(), 0);
  assert.equal(envelope.stage, 'idle');
});

test('processSample mirrors ADSR and does not advance', () => {
  const envelope = new TimelineEnvelope({
    attack: 0, decay: 0, sustainLevel: 0.5, release: 0.1, sampleRate: 1000
  });
  envelope.noteOn();
  assert.equal(envelope.value(), 0.5);
  assert.equal(envelope.processSample(2), 1);
  assert.equal(envelope.value(), 0.5);
});

test('render boundaries: exact duration allowed, overshoot rejected, zero is a no-op', () => {
  const oscillator = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 100, duration: 5
  });
  assert.equal(oscillator.render(0).length, 0);
  assert.equal(oscillator.position, 0);
  oscillator.render(5);
  assert.equal(oscillator.position, 5);
  assert.throws(() => oscillator.render(1), /exceed the configured duration/);
});

test('static render handles a zero-length timeline', () => {
  const output = TimelineOscillator.render({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 100,
    events: [], sampleCount: 0
  });
  assert.equal(output.length, 0);
});

test('constructor validates sample rate, amplitude, frequency and waveform', () => {
  assert.throws(() => new TimelineOscillator({sampleRate: 0}), /sampleRate/);
  assert.throws(() => new TimelineOscillator({sampleRate: 44100, amplitude: NaN}), /amplitude/);
  assert.throws(() => new TimelineOscillator({sampleRate: 44100, frequency: -1}), /frequency/);
  assert.throws(() => new TimelineOscillator({sampleRate: 44100, waveform: 'bogus'}), /waveform/);
});

test('Oscillator-compatible positional constructor', () => {
  const oscillator = new TimelineOscillator(DSP.SINE, 1000, 0.5, 48000);
  assert.equal(oscillator.frequency, 1000);
  assert.equal(oscillator.amplitude, 0.5);
  assert.equal(oscillator.sampleRate, 48000);
  const output = oscillator.render(13);
  assert.ok(Math.abs(output[0]) < 1e-12);
  // 48 samples per cycle: sample 12 is a quarter cycle (peak).
  assert.ok(Math.abs(output[12] - 0.5) < 1e-12);
});

test('options-object constructor supports all built-in waveforms', () => {
  const square = new TimelineOscillator({
    waveform: DSP.SQUARE, frequency: 10, amplitude: 0.25, sampleRate: 1000
  });
  const output = square.render(100);
  assert.ok(Math.abs(output[0] - 0.25) < 1e-12);
  assert.ok(Math.abs(output[60] + 0.25) < 1e-12);

  const saw = new TimelineOscillator({
    waveform: 'saw', frequency: 10, amplitude: 1, sampleRate: 1000
  });
  const sawOut = saw.render(100);
  assert.ok(Math.abs(sawOut[5] - (2 * (0.05 - Math.round(0.05)))) < 1e-12);
});

test('an ADSR instance is converted to a TimelineEnvelope', () => {
  const adsr = new ADSR(0.01, 0.02, 0.5, 0.1, 0.03, 1000);
  const oscillator = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 0,
    envelope: adsr, duration: 100
  });
  assert.ok(oscillator.envelope instanceof TimelineEnvelope);
  oscillator.schedule([{sample: 0, type: 'noteOn'}]);
  const output = oscillator.render(100);
  assert.ok(output[0] === 0);
  // attack=10 + decay=20 samples, so the envelope is sustaining by sample 100.
  assert.equal(oscillator.envelope.stage, 'sustain');
  assert.ok(Math.abs(oscillator.envelope.value() - 0.5) < 1e-12);
});

test('convenience scheduling helpers append events', () => {
  const oscillator = new TimelineOscillator({
    waveform: DSP.SINE, amplitude: 1, sampleRate: 1000, frequency: 100, duration: 50
  });
  oscillator.noteOnAt(0);
  oscillator.frequencyAt(10, 200);
  oscillator.noteOffAt(20);
  assert.equal(oscillator.events.length, 3);
  assert.deepEqual(oscillator.events.map((event) => event.sample), [0, 10, 20]);
  assert.deepEqual(oscillator.events.map((event) => event.kind),
    ['noteOn', 'frequency', 'noteOff']);
});
