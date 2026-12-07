const assert=require('node:assert/strict');
const {createDesktop}=require('./platform.cjs');
const desktop=createDesktop(), r=desktop.realm();
const c=(title,isClosable=true)=>({type:'component',componentType:'editor',title,isClosable,componentState:{title}});
r.layout.loadLayout({root:{type:'row',content:[{type:'stack',content:[c('A'),c('B')]},{type:'stack',content:[c('C'),c('D',false)]}]}});
const [left,right]=r.layout.rootItem.contentItems;const [a,b]=left.contentItems,[cItem,d]=right.contentItems;
assert.equal(r.bound.length,4);a.focus();assert.equal(r.layout.focusedComponentItem,a);
b.focus();assert.equal(left.getActiveComponentItem(),b);assert.equal(r.layout.focusedComponentItem,b);
cItem.focus();assert.equal(right.getActiveComponentItem(),cItem);assert.equal(r.layout.focusedComponentItem,cItem);
assert.equal(b.focused,false);assert.equal(cItem.focused,true);
// An unclosable container ignores ordinary close(); this must remain intact.
d.container.close();assert.equal(right.contentItems.includes(d),true);
cItem.close();assert.equal(right.contentItems.length,1);assert.equal(right.getActiveComponentItem(),d);
assert.equal(left.contentItems.length,2);assert.equal(r.layout.saveLayout().root.content.length,2);
console.log('BASELINE_OK stacks=2 bound=4 uniqueFocus=1 closeFallback=D unclosable=retained');
a.focus();const e=r.key(a.container.element,'keydown',{key:'`',code:'Backquote',ctrlKey:true,altKey:false,shiftKey:false,isComposing:false});
assert.equal(r.layout.focusedComponentItem,a);assert.equal(e.defaultPrevented,false);
console.log('GAP_OBSERVED keydown does not start MRU preview');
r.layout.destroy();desktop.tick();console.log('CLEANUP_OK layout.destroy');
