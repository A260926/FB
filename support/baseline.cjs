'use strict'
const assert = require('node:assert/strict')
require('./register.cjs')
const frames = []
global.window = {devicePixelRatio:1, requestAnimationFrame(fn) { frames.push(fn) }}
Object.defineProperty(globalThis, 'navigator', {value:{userAgent:'node-baseline'}, configurable:true})
globalThis.__VERSION__ = require('../package.json').version
const WebAudio = require('../src/webaudio.js').default
const WaveSurfer = require('../src/wavesurfer.js').default
const starts=[], stops=[], sources=[]
const node = () => ({connect(){},disconnect(){},gain:{value:1}})
const ac = {
  currentTime:10, state:'running', destination:{}, sampleRate:100,
  createGain:node, createAnalyser:node,
  createBufferSource() {
    const s = {...node(), playbackRate:{setValueAtTime(value,when){s.rate={value,when}}},
      start(...args){starts.push(args)}, stop(...args){stops.push(args)}}
    sources.push(s); return s
  }
}
const backend = new WebAudio({audioContext:ac, audioRate:1})
backend.init()
const pcm = Float32Array.from({length:1000},(_,i) => i/1000)
backend.load({duration:10, length:1000, sampleRate:100, numberOfChannels:1,getChannelData(){return pcm}})
const events=[]
backend.on('play',()=>events.push('play'))
backend.on('pause',()=>events.push('pause'))
const publicPlayer = Object.create(WaveSurfer.prototype)
publicPlayer.params = {ignoreSilenceMode:false}
publicPlayer.backend = backend
publicPlayer.isDestroyed = false
publicPlayer.fireEvent = function() {}
publicPlayer.play(1,2)
assert.deepEqual(starts.at(-1), [0,1])
assert.equal(backend.scheduledPause,2)
ac.currentTime=10.5
assert.equal(publicPlayer.getCurrentTime(),1.5)
assert.equal(backend.isPaused(),false)
// With animation callbacks withheld, production has no audio-clock stop scheduled.
ac.currentTime=11.5
assert.equal(publicPlayer.getCurrentTime(),2.5)
assert.equal(stops.length,0)
assert.equal(frames.length,1)
frames.shift()()
assert.equal(backend.isPaused(),true)
assert.equal(stops.length,1)
assert.equal(backend.getCurrentTime(),2.5)
assert.deepEqual(events,['play','pause'])
console.log('WAVESURFER_BASELINE_OK public-play backend-load seek-clock frame-stop')
console.log('OBSERVED start=[0,1] scheduledPause=2 held-RAF-position=2.5 stop-before-RAF=0 after-RAF=1')
