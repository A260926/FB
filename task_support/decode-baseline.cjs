'use strict';
const assert=require('node:assert/strict'),{fixture}=require('./exact-fixture.cjs'),setup=require('./environment.cjs');
const {J,player,rendered}=setup(),f=fixture();
const v=new J.Decoder.MPEG1Video({decodeFirstFrame:false});const frames=[];
v.connect({resize(){},render(y,cr,cb){frames.push([Uint8Array.from(y),Uint8Array.from(cr),Uint8Array.from(cb)]);}});v.write(1,f.video);
let videoCount=0;while(v.decode()){assert.ok(++videoCount<100);}
assert.equal(videoCount,24);for(let n=0;n<24;n++){assert.equal(Math.min(...frames[n][0]),125+Math.floor(n/6)*8);assert.equal(Math.max(...frames[n][0]),131+Math.floor(n/6)*8);if(n%6)assert.deepEqual(frames[n],frames[n-1]);}
const a=new J.Decoder.MP2Audio({streaming:false}),left=[],right=[];
a.connect({enqueuedTime:0,play(rate,l,r){assert.equal(rate,48000);left.push(...l);right.push(...r);}});a.write(1,f.audio);
let audioCount=0;while(a.decode()){assert.ok(++audioCount<100);}
assert.equal(audioCount,40);assert.equal(left.length,46080);assert.ok(left.every(Number.isFinite)&&right.every(Number.isFinite));assert.ok(left.some(x=>Math.abs(x)>1e-5));assert.ok(left.some((x,i)=>x!==right[i]));
let productionVideo=0;while(player.video.decode()){assert.ok(++productionVideo<100);}assert.equal(productionVideo,24);assert.equal(rendered.length,24);for(let n=0;n<24;n++)assert.deepEqual(rendered[n].y,frames[n][0]);
let productionAudio=0;while(player.audio.decode()){assert.ok(++productionAudio<100);}assert.equal(productionAudio,40);
player.seek(0.317);console.log('STARTING_CAPABILITY seekExact='+typeof player.seekExact+' coarse_seek='+player.currentTime.toFixed(6));
console.log('EXACT_INPUT_OK video=24 audio=40 samples=46080 gops=4 pes_multiframe=1');
