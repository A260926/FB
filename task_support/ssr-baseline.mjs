import {css,extractCss} from '../src/index.js';
export function run(check){const target={data:''};let c=css.call({target},{color:'red'});check(c.startsWith('go'),'SSR class');let text=extractCss(target);check(text.includes('color:red'),'SSR generated CSS');check(target.data==='','existing extraction clears');return {className:c,css:text}}
