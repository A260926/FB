import {renderFixture,parseAndApply} from './fixture.mjs';
for(const kind of ['span','row','option']){
 const {html}=await renderFixture(kind);const {dom,document,errors}=await parseAndApply(html);
 const host=document.querySelector('#host');
 console.log(JSON.stringify({kind,host:host.outerHTML,loaded:document.querySelector('#loaded')?.outerHTML??null,errors}));dom.window.close();
}
