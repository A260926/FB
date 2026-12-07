'use strict';
const assert=require('node:assert/strict'),blessed=require('../');
const {createScreen,cells,mouse}=require('./screen.cjs');
const io=createScreen();try{
 const p=blessed.layout({parent:io.screen,left:1,top:1,width:25,height:8,layout:'inline'});
 const a=blessed.box({parent:p,width:12,height:2,content:'alpha'});
 const b=blessed.box({parent:p,width:12,height:2,content:'beta',mouse:true});
 let hit=0;b.on('mousedown',()=>hit++);io.screen.render();
 assert.equal(a.lpos.yi,b.lpos.yi);assert.equal(b.lpos.xi,13);
 mouse(io.screen,14,1);assert.equal(hit,1);assert.ok(cells(io.screen)[1].includes('alpha'));
 p.width=14;io.screen.render();assert.equal(b.lpos.xi,1);assert.equal(b.lpos.yi,3);
 mouse(io.screen,2,3);assert.equal(hit,2);b.hide();io.screen.render();mouse(io.screen,2,3);assert.equal(hit,2);
 b.show();io.screen.render();assert.ok(cells(io.screen)[3].includes('beta'));
 console.log('BASELINE_OK layout=(13,1)->(1,3) mouse=2 hide=excluded');
}finally{io.close();}
