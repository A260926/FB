import Swup from '../src/Swup.js';
import {resizeContent} from '../support/fixture.mjs';
let release;
window.swup=new Swup({animationSelector:false,animateHistoryBrowsing:true,scrollRestoration:'deferred',scrollReady:visit=>visit.history.popstate?new Promise(r=>{release=r}):Promise.resolve()});
document.querySelector('#grow').onclick=()=>resizeContent();
document.querySelector('#ready').onclick=()=>{release?.();release=undefined;};
swup.hooks.on('page:view',()=>document.querySelector('#status').textContent=location.pathname);
