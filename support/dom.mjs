import './register.mjs';
import { Window } from '../vendor/node_modules/happy-dom/lib/index.js';
export const window = new Window({url:'http://forms.local/'});
export const document = window.document;
for(const key of ['window','document','HTMLElement','Element','Node','Event','CustomEvent','MutationObserver'])
  globalThis[key]=key==='window'?window:key==='document'?document:window[key];
export const hyperform = (await import('../src/hyperform.js')).default;
export const closeDOM = () => window.happyDOM.close();
