const {install}=appRequire('/src/index.ts');
const demo=document.getElementById('demo'),out=document.getElementById('actions');
function log(message){out.textContent+=message+'\n';}
const globalButton=document.createElement('button');globalButton.textContent='全局 J';demo.before(globalButton);globalButton.addEventListener('click',()=>log('Document global J'));install(globalButton,'Control+j');
function panel(label,root){
 const box=document.createElement('section');box.innerHTML='<h2>'+label+'</h2><textarea id="editor"></textarea><button data-hotkey-scope="editor">局部 K</button><button data-hotkey-scope="editor">序列 g i</button><slot></slot>';
 root.append(box);const buttons=box.querySelectorAll('button');
 for(const [i,button] of [...buttons].entries()){button.addEventListener('click',()=>log(label+' '+(i?'g i':'K')));button.addEventListener('hotkey-fire',e=>log(label+' path='+e.detail.path.join(' ')));install(button,i?'g i':'Control+k');}
}
panel('Document',demo);
for(const [index,label] of ['Shadow A','Shadow B'].entries()){const host=document.createElement('div');demo.append(host);const root=host.attachShadow({mode:'open'});panel(label,root);const input=document.createElement('textarea');input.id='light-'+index;input.placeholder='slotted light DOM editor';host.append(input);const button=document.createElement('button');button.textContent='Document slot '+index;button.setAttribute('data-hotkey-scope',input.id);button.addEventListener('click',()=>log('Document slotted '+index));demo.before(button);install(button,'Control+k');}
