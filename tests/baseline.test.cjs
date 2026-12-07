const {test}=require('node:test');
const assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process');
const fs=require('node:fs');
const path=require('node:path');
require('../tools/register.cjs');
const React=require('../vendor/node_modules/react');
const {renderToStaticMarkup}=require('../vendor/node_modules/react-dom/server');
const WindowScroller=require('../source/WindowScroller/WindowScroller').default;
const List=require('../source/List/List').default;
function render(height,width){
 let observed;
 const html=renderToStaticMarkup(React.createElement(WindowScroller,{scrollElement:null,serverHeight:height,serverWidth:width},params=>{
   observed={height:params.height,width:params.width,scrollTop:params.scrollTop,scrollLeft:params.scrollLeft,isScrolling:params.isScrolling};
   assert.equal(typeof params.onChildScroll,'function');assert.equal(typeof params.registerChild,'function');
   return React.createElement(List,{autoHeight:true,height:params.height,width:params.width,scrollTop:params.scrollTop,
     rowCount:100,rowHeight:30,overscanRowCount:0,
     rowRenderer:({index,key,style})=>React.createElement('div',{key,style,'data-row':index},'row-'+index)});
 }));
 return {html,observed};
}
test('SSR viewport 120x320 drives real List and Grid visible range',()=>{
 const {html,observed}=render(120,320);
 assert.deepEqual(observed,{height:120,width:320,scrollTop:0,scrollLeft:0,isScrolling:false});
 assert.ok(html.includes('data-row="0"'));assert.ok(html.includes('data-row="3"'));assert.ok(!html.includes('data-row="99"'));
 assert.ok(html.includes('width:320px'));
 console.log('OBS SSR viewport=120x320 first-range-includes=0,3 excludes=99 scroll=0,0 idle=true');
});
test('independent SSR viewport sizes do not share initial range',()=>{
 const small=render(60,240);const large=render(180,480);
 assert.equal(small.observed.height,60);assert.equal(large.observed.height,180);
 assert.ok(large.html.includes('data-row="5"'));assert.ok(!small.html.includes('data-row="5"'));
 assert.ok(small.html.includes('width:240px'));assert.ok(large.html.includes('width:480px'));
 console.log('OBS SSR independent ranges height=60 excludes=5 height=180 includes=5 widths=240,480');
});
test('offline browser app compiles with bundled production dependencies',()=>{
 const out=execFileSync(process.execPath,['tools/build.cjs'],{cwd:path.resolve(__dirname,'..'),encoding:'utf8'});
 assert.ok(out.includes('OBS offline browser bundle built from unchanged production modules'));
 assert.ok(fs.statSync(path.resolve(__dirname,'../.demo-build/bundle.js')).size>1000);
 console.log(out.trim());
});
