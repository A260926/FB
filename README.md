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

## Offline timeline rendering

The fixed-block `Oscillator.generate()` recomputes its table position from the
number of already rendered blocks, so a mid-block frequency change jumps and
the result depends on the block size.  `TimelineOscillator` instead integrates
phase sample by sample and is driven by an event timeline, making offline
renders independent of how the timeline is split into chunks.

```js
var {DSP, TimelineOscillator} = require('./dsp.js');

// envelopeSettings is optional; without it the oscillator runs ungated
var osc = new TimelineOscillator(DSP.SINE, 440, 0.5, 48000, {
  attack: 0.005, decay: 0.01, sustain: 0.6, release: 0.02
});

// Times are integer sample numbers counted from the first frame (sample 0).
// A batch is validated as a whole before it is committed.
osc.scheduleEvents(osc.createEventBatch()
  .frequency(600, 660)                       // instant change at sample 600
  .rampFrequency(1000, 880, 400)             // linear Hz ramp, 400 samples
  .noteOn(100).noteOff(1400).noteOn(1900));  // gate events

// Render all at once, or in any contiguous chunks: the PCM is identical.
var whole = osc.renderTimeline(0, 2400);
```

* Phase advances by integrating the current frequency; changing it only affects
  later steps and never back-computes earlier samples.
* At each sample the order is: frequency events, gate events (frequency first
  when both land on the same frame), level/frequency evaluation, table lookup,
  then phase advance.  Events of the same kind on one frame keep submission
  order.
* Gate events never reset the level: note-on (re)enters attack from the current
  level and note-off enters release from the current level, so re-triggering
  mid-attack or mid-release does not snap to zero or to the sustain level.
* `renderTimeline(startSample, numSamples)` requires contiguous calls; state
  lives on the instance, so chunk boundaries cannot change the output.  Use
  `resetTimeline()` to return to sample zero.
* `TimelineEventBatch` rejects non-integer or negative times, non-positive
  frequencies and invalid ramp durations before anything is committed, and
  refuses events earlier than the next sample to be rendered.

Run the test suite (Node only, no audio device) with:

```
node test/timeline-oscillator.test.cjs
```
