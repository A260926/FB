import assert from 'node:assert/strict';
import {window, settle, input, rows, selectedId, press} from './dom.mjs';
await import('../dist/ninja-keys.js');
let calls=0;
const palette=document.createElement('ninja-keys');
palette.noAutoLoadMdIcons=true;
palette.data=[
  {id:'projects',title:'Projects',children:['edit','deploy']},
  {id:'edit',title:'Edit',parent:'projects',hotkey:'ctrl+e',handler:()=>{calls++;return {keepOpen:true};}},
  {id:'deploy',title:'Deploy',parent:'projects',children:['ship']},
  {id:'ship',title:'Ship',parent:'deploy'},
  {id:'help',title:'Help'},
  {id:'secret',title:'Secret',when:()=>false}
];
document.body.append(palette);
await settle(palette);
palette.open();
await settle(palette);
assert.equal(palette.visible,true);
assert.deepEqual(rows(palette).map(r=>r.action.id),['projects','help','secret']);
assert.equal(selectedId(palette),'projects');
await input(palette,'Ship');
assert.deepEqual(rows(palette).map(r=>r.action.id),['ship']);
console.log('BASELINE_GLOBAL_SEARCH_OK');
await input(palette,'Projects');
rows(palette)[0].click();
await settle(palette);
assert.deepEqual(rows(palette).map(r=>r.action.id),['edit','deploy']);
assert.equal(selectedId(palette),'edit');
press('ArrowDown','ArrowDown',40);
await settle(palette);
assert.equal(selectedId(palette),'deploy');
press('ArrowDown','ArrowDown',40);
await settle(palette);
assert.equal(selectedId(palette),'edit');
press('Enter','Enter',13);
await settle(palette);
assert.equal(calls,1);
assert.equal(palette.visible,true);
await input(palette,'Edit');
assert.deepEqual(rows(palette).map(r=>r.action.id),['edit']);
palette.shadowRoot.querySelector('ninja-header').shadowRoot.querySelector('.breadcrumb').click();
await settle(palette);
const restored=palette.shadowRoot.querySelector('ninja-header').shadowRoot.querySelector('input').value;
assert.equal(restored,'');
assert.equal(rows(palette).some(r=>r.action.id==='secret'),true);
assert.equal('context' in palette,false);
console.log('BASELINE_NAVIGATION_HANDLER_OK',calls);
console.log('BASELINE_GAPS_OBSERVED',JSON.stringify({restoredRootQuery:restored,predicateIgnored:true,contextAPI:false}));
palette.close();
await settle(palette);
press('e','KeyE',69,{ctrlKey:true});
assert.equal(calls,2);
console.log('BASELINE_CLOSED_HOTKEY_OK',calls);
palette.remove();
window.close();
