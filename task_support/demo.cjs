const blessed=require('../');
const {content,policies}=require('../fixtures/width-policies.json');
const screen=blessed.screen({fullUnicode:true,forceUnicode:true,terminal:'xterm-256color'});
blessed.box({parent:screen,top:0,height:1,content:'Width policies: Ctrl-Q exits; add Ctrl-W policy toggle'});
const text=blessed.textarea({parent:screen,top:1,left:0,width:'100%',height:'90%',
 border:'line',padding:1,keys:true,scrollbar:{ch:' '},value:content});
screen.key('C-q',()=>screen.destroy());text.focus();screen.render();text.readInput(()=>{});
