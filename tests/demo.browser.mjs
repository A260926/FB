export default async function(){
 const check=(v,m)=>{if(!v)throw Error(m);};const state=()=>JSON.parse(document.querySelector('#output').textContent);
 let s=state();check(s.language==='ru','initial ru');check(s.ui.res==='2 files'&&s.plugin.res==='2 plugin files','unchanged source global fallback');
 const {i18n,backend}=window.workbench;check(backend.reads.length===4,'initial read pairs');
 document.querySelector('#count').value='1';document.querySelector('#count').dispatchEvent(new Event('input'));s=state();check(s.ui.usedLng==='ru'&&s.ui.res==='1 файл','real browser plural singular');
 const changed=new Promise(resolve=>{const fn=lng=>{if(lng==='ar'){i18n.off('languageChanged',fn);resolve();}};i18n.on('languageChanged',fn);});
 document.querySelector('#language').value='ar';document.querySelector('#language').dispatchEvent(new Event('change'));await changed;
 s=state();check(s.language==='ar'&&s.ui.res==='1 file','native page switch goes through backend');check(backend.reads.includes('ar|ui'),'ar fixture read');
 return ['I18N_BROWSER_DEMO_LOAD','I18N_BROWSER_DEMO_PLURAL_SWITCH'];
}
