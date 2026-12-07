import test from 'node:test';
import assert from 'node:assert/strict';
import {compile,serialize,stringify,middleware,prefixer,rulesheet} from '../index.js';
const css = input => serialize(compile(input),stringify);
test('normal nested selectors and sibling restoration',()=>{
 const actual=css('.card,.panel{color:red;&:hover{color:blue}& .icon{width:2px}}.tail{color:black}');
 assert.equal(actual,'.card,.panel{color:red;}.card:hover,.panel:hover{color:blue;}.card .icon,.panel .icon{width:2px;}.tail{color:black;}');
 console.log('BASELINE selectors and sibling scope PASS');
});
test('normal conditional nesting',()=>{
 assert.equal(css('.card{@media (min-width:1px){& .icon{width:2px}}}'),'@media (min-width:1px){.card .icon{width:2px;}}');
 console.log('BASELINE conditional nesting PASS');
});
test('prefixer and rulesheet output agree',()=>{
 const chunks=[];
 const result=serialize(compile('.card{display:flex;&:hover{user-select:none}}'),middleware([prefixer,stringify,rulesheet(x=>chunks.push(x))]));
 assert.equal(chunks.join(''),result);
 assert.ok(result.includes('display:-webkit-box;'));
 assert.ok(result.includes('-webkit-user-select:none;'));
 console.log('BASELINE prefixer rulesheet agreement PASS');
});
