import fs from 'node:fs';
import {Window} from 'happy-dom';
import {buildSource} from './build.mjs';
let compiled;
export function openCalendar(options={}){
 const window=new Window({url:'http://calendar.local/',settings:{disableCSSFileLoading:true,disableJavaScriptFileLoading:true}});
 for(const f of ['jquery.js','moment.js'])window.eval(fs.readFileSync(new URL('../assets/'+f,import.meta.url),'utf8'));
 window.eval(compiled??=buildSource());
 const $=window.jQuery;
 const el=$('<div id="calendar"></div>').appendTo(window.document.body);
 // Happy DOM supplies tree/event APIs; the baseline does not claim browser layout or pointer geometry.
 const cal=new window.FullCalendar.Calendar(el,options);
 return {window,$,el,cal,FC:window.FullCalendar,close:()=>window.happyDOM.abort()};
}
