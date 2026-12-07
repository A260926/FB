import {createInstance} from '/src/index.js';
import HttpBackend from './http-backend.js';
const backend=new HttpBackend();const i18n=createInstance();window.workbench={i18n,backend};
const language=document.querySelector('#language'),count=document.querySelector('#count'),output=document.querySelector('#output'),reads=document.querySelector('#reads');
const render=()=>{const n=Number(count.value);output.textContent=JSON.stringify({language:i18n.language,ui:i18n.t('ui:files',{count:n,returnDetails:true}),plugin:i18n.t('plugin:files',{count:n,returnDetails:true})},null,2);reads.textContent=backend.reads.join('\n');};
document.addEventListener('backend-read',()=>reads.textContent=backend.reads.join('\n'));
i18n.on('languageChanged',render);
await i18n.use(backend).init({lng:'ru',fallbackLng:['en'],ns:['ui','plugin'],defaultNS:'ui',initAsync:false,load:'languageOnly',fallbackLngByNS:{ui:['en'],plugin:['de','en']}});
count.oninput=render;language.onchange=async()=>{await i18n.changeLanguage(language.value);render();};render();window.demoReady=true;
