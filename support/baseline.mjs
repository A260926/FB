import assert from 'node:assert/strict';
import {document,window,autocomplete,flush,closeDOM} from './dom.mjs';
try {
 document.body.innerHTML='<form><select id="single" name="place"><option value="lon" selected>London</option><option value="bri">Bristol</option></select><select id="multi" name="city" multiple><option value="sh-office">上海</option><option value="sh-home" selected>上海</option></select></form>';
 const single=document.querySelector('#single');
 autocomplete.enhanceSelectElement({selectElement:single,autoselect:false});
 const input=document.querySelector('input#single');
 assert.equal(input.value,'London');assert.equal(single.value,'lon');
 input.value='Bri';input.dispatchEvent(new window.Event('input',{bubbles:true}));await flush();
 let options=document.querySelectorAll('#single__listbox [role="option"]');
 assert.equal(options.length,1);assert.equal(options[0].textContent,'Bristol');
 options[0].dispatchEvent(new window.MouseEvent('click',{bubbles:true}));await flush();
 assert.equal(single.value,'bri');
 const multi=document.querySelector('#multi');
 autocomplete.enhanceSelectElement({selectElement:multi,autoselect:false});
 const query=document.querySelector('input#multi');
 assert.equal(multi.selectedOptions.length,1);assert.equal(multi.selectedOptions[0].value,'sh-home');
 query.value='上';query.dispatchEvent(new window.Event('input',{bubbles:true}));await flush();
 options=document.querySelectorAll('#multi__listbox [role="option"]');assert.equal(options.length,2);
 options[1].dispatchEvent(new window.MouseEvent('click',{bubbles:true}));await flush();
 assert.equal(multi.selectedOptions.length,2);
 assert.equal(query.value,'上海');
 assert.equal(query.closest('.autocomplete__wrapper').querySelectorAll('button').length,0);
 const data=new window.FormData(document.querySelector('form'));
 assert.deepEqual(data.getAll('place'),['bri']);
 assert.deepEqual(data.getAll('city'),['sh-office','sh-home']);
 console.log(JSON.stringify({normal:{singleValue:single.value,singleMatches:1},multipleExisting:{requestedSecondButSelectedCount:2,queryIsScalar:true,removalButtons:0,wireValues:data.getAll('city')}}));
} finally {await closeDOM();}
