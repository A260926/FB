import fs from 'node:fs';
export function loadRecording(path='fixtures/recording.json'){return JSON.parse(fs.readFileSync(path,'utf8'));}
export function configs(f){return {video:{codec:'avc',width:f.video.width,height:f.video.height},audio:{codec:'aac',sampleRate:f.audio.sampleRate,numberOfChannels:f.audio.numberOfChannels}};}
export function submit(muxer,fixture){
 const events=[...fixture.video.samples.map((s,i)=>({s,i,track:'video'})),...fixture.audio.samples.map((s,i)=>({s,i,track:'audio'}))].sort((a,b)=>a.s.dtsUs-b.s.dtsUs||(a.track==='video'?-1:1));
 for(const {s,i,track} of events){const data=Uint8Array.from(Buffer.from(s.data,'base64'));
  const meta=i===0?{decoderConfig:track==='video'?{codec:'avc1.64000a',codedWidth:fixture.video.width,codedHeight:fixture.video.height,description:Uint8Array.from(Buffer.from(fixture.video.description,'base64')).buffer}:{codec:'mp4a.40.2',sampleRate:fixture.audio.sampleRate,numberOfChannels:fixture.audio.numberOfChannels,description:Uint8Array.from(Buffer.from(fixture.audio.description,'base64')).buffer}}:undefined;
  if(track==='video')muxer.addVideoChunkRaw(data,s.type,s.ptsUs,s.durationUs,meta,s.ptsUs-s.dtsUs);
  else muxer.addAudioChunkRaw(data,s.type,s.ptsUs,s.durationUs,meta);
 }
}
