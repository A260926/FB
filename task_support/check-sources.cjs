'use strict';
const fs=require('node:fs'),vm=require('node:vm'),path=require('node:path'),assert=require('node:assert/strict');
for(const name of ['buffer.js','decoder.js','ts.js','mpeg1.js','mp2.js','webaudio.js','player.js']){
 const p=path.join(__dirname,'../src',name),s=fs.readFileSync(p,'utf8');assert.ok(s.trim().length,'empty production file '+name);new vm.Script(s,{filename:p});
}
