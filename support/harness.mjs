import Swup from '../src/Swup.js';
import * as fixture from './fixture.mjs';
const result=document.querySelector('#result'),lines=[];
const check=(condition,message)=>{if(!condition)throw Error(message);lines.push('ASSERT '+message);};
try{const mode=new URL(location.href).searchParams.get('mode');history.replaceState({business:'preserve'},'', '/a');const {default:run}=await import(mode==='target'?'/tests/deferred-scroll.mjs':'/support/baseline.mjs');if(typeof run!=='function')throw Error('Test module must export default async function');await run({Swup,check,fixture});if(lines.length<1)throw Error('No assertions executed');lines.push(mode==='target'?'DEFERRED_SCROLL_TARGET_PASS':'SWUP_BASELINE_HISTORY_DOM_SCROLL_PASS');result.dataset.status='pass';result.textContent=lines.join('\n');}catch(e){result.dataset.status='fail';result.textContent=lines.concat(e.stack||e).join('\n');}
