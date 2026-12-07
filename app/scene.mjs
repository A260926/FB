export function mountScene(root,{outerHeight=300,innerHeight=220,panelHeight=100,anchorTop=360,innerTop=220}={}){
  const host=document.createElement('section');
  host.innerHTML=`<div class="outer" data-name="outer"><div class="outer-content"><div class="inner" data-name="inner"><div class="inner-content"><button class="anchor">条目 18 · 查看详情</button></div></div></div></div>`;
  root.append(host);
  const outer=host.querySelector('.outer'),inner=host.querySelector('.inner'),anchor=host.querySelector('.anchor');
  Object.assign(outer.style,{height:outerHeight+'px'});Object.assign(inner.style,{height:innerHeight+'px',top:innerTop+'px'});
  anchor.style.top=anchorTop+'px';
  const panel=document.createElement('aside');panel.className='panel';panel.hidden=true;panel.style.height=panelHeight+'px';
  panel.textContent='条目详情：负责人、变更记录与下一步操作';document.body.append(panel);
  return {host,outer,inner,anchor,panel,containers:[{element:inner,insetTop:8,insetBottom:8},{element:outer,insetTop:8,insetBottom:8}],destroy(){host.remove();panel.remove();}};
}
