'use strict';
const assert=require('node:assert/strict'),setup=require('./environment.cjs'),{fixture}=require('./exact-fixture.cjs');
const {J,player,rendered,nodes}=setup({audio:false});
assert.equal(typeof player.seekExact,'function','REQUIRED_API_MISSING Player.seekExact');
const control=new J.Decoder.MPEG1Video({decodeFirstFrame:false}),reference=[];
control.connect({resize(){},render(y,cr,cb){reference.push([Uint8Array.from(y),Uint8Array.from(cr),Uint8Array.from(cb)]);}});control.write(1,fixture().video);while(control.decode()){}
for(const target of [0.317,0.077]){
 const before=rendered.length;assert.equal(player.seekExact(target),true,'seekExact must accept a supported loaded video');
 assert.equal(rendered.length,before+1,'only target frame may render');const got=rendered.at(-1),want=reference[Math.floor(target*25)];
 assert.deepEqual([got.y,got.cr,got.cb],want,'seekExact must reconstruct reference pixels');
 assert.ok(Math.abs(player.currentTime-target)<=1e-9,'video-only seek must retain exact playhead');assert.equal(player.paused,true);
}
assert.equal(nodes.length,0);console.log('REQUIRED_EXACT_API_OK targets=2 pixels=real');
