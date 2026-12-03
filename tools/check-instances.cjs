const fs=require('node:fs'),assert=require('node:assert/strict');
const {JSDOM}=require('jsdom');
const dom=new JSDOM('<!doctype html><head><script></script></head><body><section id="one"><article class="slide" data-deck-key="intro"></article><article class="slide" data-deck-key="last"></article></section><section id="two"><article class="slide" data-deck-key="intro"></article><article class="slide" data-deck-key="last"></article></section></body>',{url:'https://local.invalid/',runScripts:'outside-only',pretendToBeVisual:true});
(async()=>{try {
 const w=dom.window;for(const file of ['jquery.min.js','modernizr.custom.js','core/deck.core.js','extensions/status/deck.status.js','extensions/navigation/deck.navigation.js','extensions/menu/deck.menu.js'])w.eval(fs.readFileSync(file,'utf8'));
 const $=w.jQuery;assert.equal(typeof $.deck.create,'function','missing instance production API');
 const a=$.deck.create(w.document.getElementById('one'),{}),b=$.deck.create(w.document.getElementById('two'),{});
 assert.notEqual(a,b);a.go('last');assert.equal(a.getSlide().attr('data-deck-key'),'last');assert.equal(b.getSlide().attr('data-deck-key'),'intro');a.destroy();b.go('last');assert.equal(b.getSlide().attr('data-deck-key'),'last');b.destroy();
 const tests=require('./run-instances.cjs');assert.equal(typeof tests.run,'function');const result=await tests.run();assert(result&&result.passed>0&&result.failed===0&&result.skipped===0,'new tests must execute without skips');console.log('INSTANCE_CONSUMER_AND_TESTS_PASS',result.passed);
}finally{dom.window.close();}})().catch(e=>{console.error(e);process.exitCode=1;});
