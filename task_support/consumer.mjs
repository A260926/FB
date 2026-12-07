// MIT. A small consumer of the requested feature, not its implementation.
import assert from 'node:assert/strict';
import Tagify from '../src/tagify.js';
document.body.innerHTML='<textarea id="from"></textarea><textarea id="to"></textarea>';
const opts={mode:'mix',pattern:/@/,structuredClipboard:true,dropdown:{enabled:99}};
const from=new Tagify(document.querySelector('#from'),opts);
const to=new Tagify(document.querySelector('#to'),opts);
try {
 from.loadOriginalValues('hello [[{"value":"A","label":"Alice"}]]!');
 const range=document.createRange();range.selectNodeContents(from.DOM.input);
 window.getSelection().removeAllRanges();window.getSelection().addRange(range);
 const clipboard=new DataTransfer();
 from.DOM.input.dispatchEvent(new ClipboardEvent('copy',{bubbles:true,cancelable:true,clipboardData:clipboard}));
 const data=JSON.parse(clipboard.getData('application/x-tagify-fragment+json'));
 assert.equal(data.version,1);assert.equal(data.parts.filter(p=>p.type==='tag').length,1);
 const end=document.createRange();end.selectNodeContents(to.DOM.input);end.collapse(false);
 window.getSelection().removeAllRanges();window.getSelection().addRange(end);
 to.DOM.input.dispatchEvent(new ClipboardEvent('paste',{bubbles:true,cancelable:true,clipboardData:clipboard}));
 await new Promise(r=>setTimeout(r,300));
 assert.equal(to.value.length,1);assert.equal(to.value[0].value,'A');
 assert.notEqual(to.value[0],from.value[0]);
 console.log('STRUCTURED_CLIPBOARD_CONSUMER_PASS');
} finally {from.destroy();to.destroy();}
