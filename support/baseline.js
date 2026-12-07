import AutoCheckElement from '../src/index.js';
import {assert,equal,delay} from './assert.js';
export default async function () {
  equal(customElements.get('auto-check'),AutoCheckElement,'registered entry');
  const form=document.createElement('form');
  form.innerHTML='<auto-check src="https://example.test/check" http-method="GET" required><input name="account"></auto-check>';
  const events=[],requests=[];
  window.fetch=async(url,options)=>{
    requests.push({url,method:options.method,body:options.body});
    return new Response('ok',{status:200});
  };
  form.addEventListener('auto-check-start',()=>events.push('start'));
  form.addEventListener('auto-check-send',()=>events.push('send'));
  form.addEventListener('auto-check-success',()=>events.push('success'));
  form.addEventListener('auto-check-complete',()=>events.push('complete'));
  document.body.append(form);
  const el=form.querySelector('auto-check'),input=el.input;
  input.value='alice';
  input.dispatchEvent(new Event('input',{bubbles:true}));
  el.triggerValidation();
  await delay(700);
  equal(requests.length,1,'one debounced request');
  equal(new URL(requests[0].url).searchParams.get('value'),'alice','GET value snapshot');
  equal(requests[0].method,'GET');
  equal(requests[0].body,undefined,'GET excludes body');
  equal(events.join(','),'start,send,success,complete','public event order');
  assert(input.checkValidity(),'normal valid native input');
  equal(new FormData(form).get('account'),'alice','legacy form participation');
  assert(!('formStateRestoreCallback' in el),'no managed restoration contract upstream');
  assert(!el.shadowRoot,'legacy light DOM entry');
  form.remove();
  return {marker:'CHECK_BASELINE_OK',requests:requests.length,events,legacyFormValue:'alice',managedMode:'absent'};
}
