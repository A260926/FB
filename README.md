# DSP.js

**NOTE: This project is no longer maintained (and hasnt been for years). I wrote this when I was much younger and experimenting in Audio and DSP. This is no longer much of a passion of mine.**

DSP.js is a digital signal processing library for javascript. 
It includes many functions for signal analysis and generation, including 
Oscillators (sine, saw, square, triangle), Window functions (Hann, Hamming, etc), 
Envelopes (ADSR), IIR Filters (lowpass, highpass, bandpass, notch), FFT and DFT 
transforms, Delays, Reverb.

## Modules

* `DFT(bufferSize, sampleRate)`: Discrete Fourier Transform
  * Usage: 
    ```js
    var dft = new DFT(1024, 44100);
    dft.forward(signal);
    var spectrum = dft.spectrum;
    ```

* `FFT(bufferSize, sampleRate)`: Fast Fourier Transform
  * Usage:
    ```js
    var fft = new FFT(2048, 44100);
    fft.forward(signal);
    var spectrum = fft.spectrum;
    ```

* `Oscillator(waveform, frequency, amplitude, bufferSize, sampleRate)`: Signal Generator
  * Sine wave
  * Square wave
  * Saw wave
  * Triangle wave
  * Usage:
    ```js
    var osc = new Oscillator(SINEWAVE, 440, 1, 2048, 22050);
    osc.generate();
    var signal = osc.signal;
    ```

* `ADSR(attack, decay, sustainLevel, sustain, release, sampleRate)`: Attack-Decay-Sustain-Release Envelope
  * Usage:
    ```js
    var envelope = new ADSR(0.01, 0.1, 0.5, 0.1, 0.2, 44100);
    envelope.process(signal);
    ```

* `TimelineOscillator`: Sample-accurate offline timeline rendering
  * Keeps a running phase and integrates frequency sample by sample, so a
    frequency change only alters how fast the phase advances from that sample
    onward. Rendering the timeline in one block or in arbitrary smaller blocks
    produces bit-identical PCM.
  * Events use integer sample indices counted from the first rendered frame;
    at a shared sample, frequency events are applied before gate events.
  * Optional frequency ramps are linear in Hz per sample. `TimelineEnvelope`
    retriggers attack/release from the current level, never from zero.
  * Usage:
    ```js
    var signal = renderTimeline({
      waveform: DSP.SINE, frequency: 440, amplitude: 0.5, sampleRate: 44100,
      envelope: {attack: 0.01, decay: 0.1, sustainLevel: 0.5, release: 0.2},
      events: [
        {sample: 0,    type: 'noteOn'},
        {sample: 4410, type: 'frequency', frequency: 660},
        {sample: 8820, type: 'noteOff'}
      ],
      sampleCount: 44100,
      blockSize: 128       // optional; never changes the samples
    });
    ```
  * `renderTimeline(options)` and `new TimelineOscillator(options)` accept the
    same options. A `TimelineOscillator` can also render incrementally with
    `render(frameCount)` and schedule events with `schedule(events)`.
  * Frequency ramps: `{sample, type: 'frequency', frequency: target, duration: samples}`
    interpolates linearly and lands exactly on the target;
    `{sample, type: 'frequency', frequency, ramp: hzPerSample}` moves by a fixed
    Hz-per-sample rate. The event's own sample already uses the new frequency,
    and past phase is never recomputed.
  * Per sample the order is: apply events, sample at the current phase and
    envelope level, advance phase, then advance the frequency ramp and envelope.
    Events on the same sample are applied in submission order within a type,
    with frequency events before gate events.
  * Tests: `node --test test/`.

* `IIRFilter(filter, cutoff, sampleRate)`: Infinite Impulse Response Filters
  * Low Pass Filter
  * High Pass Filter
  * Usage:
    ```js
    var filter = IIRFilter(LOWPASS, 200, 44100);
    filter.process(signal);
    ```

* `MultiDelay(maxDelayInSamplesSize, delayInSamples, masterVolume, delayVolume)`: Delay which feeds back its own delayed signal	
  * Usage:
    ```js
    var delay = MultiDelay(44100*5, 44100*1, 1.0, 0.6);
    delay.process(signal);  
    ```

* `Reverb(maxDelayInSamplesSize, delayInSamples, masterVolume, mixVolume, delayVolume, dampFrequency)`: Reverb
  * Usage:
    ```js
    var reverb = Reverb(20000, 6500, 0.8, 0.5, 0.9, 4500);
    reverb.process(signal);
    ```
