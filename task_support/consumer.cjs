'use strict';
const assert=require('node:assert/strict'),blessed=require('../');
const {createScreen,cells,mouse}=require('./screen.cjs');
const fixture=require('../fixtures/support-desk.json');
const io=createScreen(fixture.width,fixture.height);try{
 const s=io.screen;
 const menu=blessed.box({parent:s,left:0,top:0,...fixture.overlay,mouse:true});
 const panel=blessed.layout({parent:s,left:1,top:1,width:25,height:8});
 const items=fixture.items.map(item=>blessed.box({parent:panel,width:item.width,height:item.height,content:item.label,mouse:true}));
 const anchor=items[1];let paints=0,hits=0;const render=anchor.render;
 anchor.render=function(){paints++;return render.apply(this,arguments)};
 menu.on('mousedown',()=>hits++);
 const old=s.anchorOverlay(menu,anchor,{side:'bottom',gap:0});s.render();
 assert.equal(paints,1);assert.equal(menu.lpos.xi,13);assert.equal(menu.lpos.yi,3);
 assert.equal(cells(s)[3].slice(13,20),'ACTIONS');mouse(s,14,3);assert.equal(hits,1);
 panel.width=14;s.render();assert.equal(paints,2);assert.equal(menu.lpos.xi,1);assert.equal(menu.lpos.yi,5);
 assert.equal(cells(s)[3].includes('ACTIONS'),false);mouse(s,2,5);assert.equal(hits,2);
 anchor.hide();s.render();assert.equal(cells(s).join('').includes('ACTIONS'),false);mouse(s,2,5);assert.equal(hits,2);
 anchor.show();s.render();assert.equal(cells(s)[5].slice(1,8),'ACTIONS');
 const newer=s.anchorOverlay(menu,items[0],{side:'top',gap:0});old();s.render();
 assert.equal(menu.lpos.yi,3);assert.equal(menu.lpos.xi,1); // top cannot fit, bottom fits
 newer();newer();s.render();assert.equal(menu.lpos.xi,0);assert.equal(menu.lpos.yi,0);
 console.log('CONSUMER_OK anchor-api layout paint visibility rebind');
}finally{io.close();}
