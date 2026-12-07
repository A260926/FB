import assert from 'node:assert/strict';
import fs from 'node:fs';
import mod from '../.task-build/src/index.js';
import {inspect} from './inspect.mjs';
import {loadRecording,configs,submit} from './input.mjs';
const {Muxer,ArrayBufferTarget,StreamTarget}=mod,f=loadRecording();
function verify(bytes,mode){const result=inspect(bytes);assert.equal(result.tracks.length,2);assert.equal(result.movieTimescale,1000);
 for(let i=0;i<2;i++){const track=result.tracks[i],source=i?f.audio:f.video,first=source.samples[0].dtsUs;assert.equal(track.samples.length,6);assert.equal(track.edits.length,0);
  for(let j=0;j<source.samples.length;j++){const actual=track.samples[j],sample=source.samples[j];
   assert.equal(actual.dts,Math.round((sample.dtsUs-first)*track.timescale/1e6));assert.equal(actual.pts,Math.round((sample.ptsUs-first)*track.timescale/1e6));assert.equal(actual.duration,Math.round(sample.durationUs*track.timescale/1e6));
   assert.deepEqual(actual.payload,Buffer.from(sample.data,'base64'));assert(result.top.some(b=>b.type==='mdat'&&actual.position>=b.data&&actual.position+actual.size<=b.end));
  }
 }
 if(mode!==false)assert(result.top.findIndex(b=>b.type==='moov')<result.top.findIndex(b=>b.type==='mdat'));
 assert.equal(result.tracks[0].movieDuration,320);assert.equal(result.tracks[1].movieDuration,192);
 return result;
}
for(const fastStart of [false,'in-memory',{expectedVideoChunks:6,expectedAudioChunks:6}]){
 const target=new ArrayBufferTarget(),mux=new Muxer({target,...configs(f),fastStart,firstTimestampBehavior:'offset'});submit(mux,f);mux.finalize();verify(new Uint8Array(target.buffer),fastStart);
 fs.writeFileSync('.task-build/baseline.mp4',Buffer.from(target.buffer));
}
console.log('BASELINE_RAW_AVC_AAC_TABLES_PAYLOADS');
const writes=[];const target=new StreamTarget({onData:(data,position)=>writes.push({data:data.slice(),position})});
const mux=new Muxer({target,...configs(f),fastStart:'in-memory',firstTimestampBehavior:'offset'});submit(mux,f);mux.finalize();assert(writes.length>0);
const bytes=Buffer.alloc(Math.max(...writes.map(x=>x.position+x.data.length)));for(const x of writes)bytes.set(x.data,x.position);verify(bytes,'in-memory');
console.log('BASELINE_STREAM_TARGET_REAL_WRITES');
const strict=new Muxer({target:new ArrayBufferTarget(),video:configs(f).video,fastStart:'in-memory'});
const first=f.video.samples[0];assert.throws(()=>strict.addVideoChunkRaw(Uint8Array.from(Buffer.from(first.data,'base64')),first.type,first.ptsUs,first.durationUs,{decoderConfig:{codec:'avc1.64000a',description:Uint8Array.from(Buffer.from(f.video.description,'base64')).buffer}},first.ptsUs-first.dtsUs),/first chunk.*timestamp of 0/);
console.log('BASELINE_NEGATIVE_DTS_OFFSET_OBSERVED');
