import {init, h, toVNode, propsModule, attributesModule, eventListenersModule} from '../build/index.js';
function check(condition, message) { if (!condition) throw Error(message); }
export function run() {
  const lines=[];
  const patch=init([propsModule,attributesModule,eventListenersModule]);
  const mount=document.createElement('div');document.body.appendChild(mount);
  let hits=0, destroyed=0;
  const child=(key,label)=>h('button',{key,on:{click:()=>hits++},hook:{destroy:()=>destroyed++}},label);
  let tree=patch(mount,h('div',[child('a','A'),child('b','B'),child('c','C')]));
  const refs=tree.children.map(x=>x.elm);
  tree=patch(tree,h('div',[child('c','C2'),child('a','A2'),child('b','B2')]));
  check(tree.elm.textContent==='C2A2B2','keyed order');
  check(tree.children[0].elm===refs[2]&&tree.children[1].elm===refs[0],'keyed identity');
  tree.children[1].elm.click();check(hits===1&&destroyed===0,'event and lifetime');
  lines.push('HTML_KEYED_OK order=C2A2B2 identity=preserved click=1 destroy=0');
  const svg=patch(tree,h('div',[h('svg',[h('g',[h('circle',{attrs:{r:5}})]),h('foreignObject',[h('div','HTML')])])]));
  const s=svg.elm.firstChild;
  check(s.namespaceURI==='http://www.w3.org/2000/svg'&&s.firstChild.firstChild.namespaceURI===s.namespaceURI,'SVG descendants');
  check(s.lastChild.firstChild.namespaceURI==='http://www.w3.org/1999/xhtml','foreignObject HTML');
  lines.push('SVG_NORMAL_OK circle=SVG foreignObject-child=HTML');
  const imported=document.createElement('section');imported.innerHTML='<button data-item="a">old</button>';
  document.body.appendChild(imported);const button=imported.firstChild;
  const taken=patch(toVNode(imported),h('section',[h('button',{dataset:{item:'a'},on:{click:()=>hits++}},'new')]));
  check(taken.elm.firstChild===button&&button.textContent==='new','toVNode takeover');
  button.click();check(hits===2,'takeover event');
  lines.push('TOVNODE_NORMAL_OK HTML-node=preserved click=2');
  const math=patch(document.createElement('div'),h('math',[h('mi','x')]));
  lines.push('CAPABILITY_OBSERVATION math-namespace='+math.elm.namespaceURI+' mi-namespace='+math.elm.firstChild.namespaceURI);
  return lines;
}
