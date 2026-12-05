import assert from 'node:assert/strict';
import {document,hyperform,closeDOM} from './dom.mjs';
try {
 document.body.innerHTML='<form id="f"><input id="a" type="radio" name="choice" required><input id="b" type="radio" name="choice" required></form>';
 const f=document.querySelector('form'), a=document.querySelector('#a'), b=document.querySelector('#b');
 const wrapper=hyperform(f,{revalidate:'never'});
 let invalid=0;f.addEventListener('invalid',()=>invalid++,true);
 assert.equal(f.checkValidity(),false);
 assert.equal(f.reportValidity(),false);
 assert.equal(document.querySelectorAll('.hf-warning').length,1);
 const warning=document.querySelector('.hf-warning');
 assert.ok(warning.textContent.length>0);
 assert.equal(a.getAttribute('aria-errormessage'),warning.id);
 assert.equal(b.getAttribute('aria-errormessage'),warning.id);
 b.checked=true;
 assert.equal(f.reportValidity(),true);
 assert.equal(document.querySelectorAll('.hf-warning').length,0);
 b.checked=false;assert.equal(f.reportValidity(),false);
 const original=document.querySelector('.hf-warning');
 a.remove();assert.equal(f.reportValidity(),false);
 const warnings=document.querySelectorAll('.hf-warning');
 assert.equal(warnings.length,2);
 assert.ok(original.isConnected);
 assert.equal(typeof wrapper.refresh,'undefined');
 console.log(JSON.stringify({normal:{invalidEvents:invalid,validAfterChecked:true,staticWarnings:1},
  dynamic:{warningsAfterRemovingFirst:warnings.length,staleWarningConnected:original.isConnected},refreshPresent:false}));
 wrapper.destroy();
} finally {await closeDOM();}
