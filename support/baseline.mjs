import assert from 'node:assert/strict';
import {createListDOM} from './dom.mjs';
const env=createListDOM();
const {default:VirtualScroller}=await import('../source/DOM/VirtualScroller.js');
const items=Array.from({length:240},(_,id)=>({id,height:[24,40,56][id%3]}));
let mounts=0,unmounts=0;
const scroller=new VirtualScroller(env.list,items,(item)=>{
  mounts++;const row=document.createElement('div');row.dataset.id=String(item.id);row.dataset.height=String(item.height);
  const input=document.createElement('input');input.value='draft-'+item.id;row.append(input);return row;
},{scrollableContainer:env.viewport,getItemId:item=>item.id,estimatedItemHeight:40,
  onItemUnmount:()=>unmounts++,_delayUnnecessaryRerenderUntilStopsScrolling:false,delayRecursiveRenderUntilNextTick:false});
try {
 const core=scroller.virtualScroller;
 assert.ok(env.list.children.length>0&&env.list.children.length<40);
 const initial=env.list.firstElementChild;assert.equal(initial.dataset.id,'0');
 const previous=core.getState().itemHeights[0]; initial.dataset.height='64';scroller.onItemHeightDidChange(0);
 assert.equal(core.getState().itemHeights[0],64);assert.notEqual(previous,64);
 console.log('NORMAL_VARIABLE_HEIGHT_OK');
 const originalInput=initial.firstElementChild;originalInput.value='unsaved';originalInput.focus();
 env.viewport.scrollTop=6000;env.viewport.dispatchEvent(new env.window.Event('scroll'));core.updateLayout();
 assert.ok(core.getState().firstShownItemIndex>50);assert.ok(env.list.children.length<40);
 assert.equal(initial.isConnected,false);assert.ok(unmounts>0);
 assert.equal(typeof scroller.setRetainedItems,'undefined');
 console.log('CURRENT_OFFSCREEN_ROW_UNMOUNTED');
 console.log(JSON.stringify({firstShown:core.getState().firstShownItemIndex,lastShown:core.getState().lastShownItemIndex,rendered:env.list.children.length,mounts,unmounts,retentionAPI:false}));
 console.log('BASELINE_OK');
} finally {scroller.stop();await env.close();}
