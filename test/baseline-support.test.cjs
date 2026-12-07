const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const {PassThrough,Writable} = require('node:stream');
const blessed = require('../lib/blessed');

class ControlledOutput extends Writable {
 constructor(){super({highWaterMark:1});this.isTTY=true;this.columns=24;this.rows=8;this.hold=false;this.pending=[];this.chunks=[];this.attempts=0;this.completed=0;}
 write(chunk,encoding,callback){this.attempts++;return super.write(chunk,encoding,callback);}
 _write(chunk,encoding,callback){this.chunks.push(Buffer.from(chunk));const done=()=>{this.completed++;callback();};if(this.hold)this.pending.push(done);else done();}
 release(){this.hold=false;for(const done of this.pending.splice(0))done();}
}
function setup(t){
 const input=new PassThrough();input.isTTY=true;input.setRawMode=()=>{};
 const output=new ControlledOutput();
 const screen=blessed.screen({input,output,terminal:path.resolve(__dirname,'../usr/xterm'),smartCSR:false,fullUnicode:true,resizeTimeout:0});
 const box=blessed.box({parent:screen,left:0,top:0,width:12,height:3,content:'FIRST'});
 screen.render();screen.program.flush();
 t.after(()=>{output.release();screen.destroy();input.destroy();output.destroy();});
 return {input,output,screen,box};
}
function row(screen,y=0){return screen.lines[y].map(cell=>cell[1]).join('');}

test('existing real Screen performs synchronous diff suppression',t=>{
 const {screen,box,output}=setup(t);assert.match(row(screen),/^FIRST/);
 const n=output.attempts;screen.render();screen.program.flush();assert.equal(output.attempts,n);
 box.setContent('SECOND');screen.render();screen.program.flush();assert.match(row(screen),/^SECOND/);assert.ok(output.attempts>n);
 assert.equal(screen.olines[0][0][1],'S');assert.ok(Buffer.concat(output.chunks).includes(Buffer.from('SECOND')));
 console.log('BASELINE_SCREEN_DIFF_AND_CONTENT=ok');
});

test('existing Program keeps writing after Writable reports backpressure',t=>{
 const {screen,box,output}=setup(t);output.hold=true;
 const start=output.attempts,complete=output.completed;
 for(let i=0;i<12;i++){box.setContent('FRAME'+i);screen.render();screen.program.flush();}
 assert.equal(output.attempts-start,12);assert.equal(output.completed,complete);assert.equal(output.pending.length,1);
 assert.ok(output.writableLength>0);assert.equal(screen.olines[0][0][1],'F');assert.match(row(screen),/^FRAME11/);
 console.log('BASELINE_WRITES_WITH_CALLBACK_BLOCKED='+String(output.attempts-start)+' completed=0 latest_grid=FRAME11');
});

test('existing resize updates grid while previous output remains pending',t=>{
 const {screen,box,output}=setup(t);output.hold=true;
 box.setContent('BEFORE');screen.render();screen.program.flush();
 const complete=output.completed;
 output.columns=18;output.rows=6;output.emit('resize');
 box.setContent('AFTER');screen.render();screen.program.flush();
 assert.equal(screen.width,18);assert.equal(screen.height,6);assert.match(row(screen),/^AFTER/);
 assert.equal(output.completed,complete);assert.equal(output.pending.length,1);
 console.log('BASELINE_RESIZE_PENDING_OUTPUT=18x6 latest_grid=AFTER');
});
