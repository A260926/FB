(async function () {
  const assert=window.check;
  const pending={};
  const host=document.createElement('div');document.body.append(host);
  $(host).fancytree({checkbox:true,selectMode:3,extensions:['multi'],debugLevel:0,toggleEffect:false,
    source:[{key:'p',title:'Editable branch',expanded:true,children:[{key:'a',title:'A'},{key:'b',title:'B'}]},
      {key:'group',title:'Group',expanded:true,children:[{key:'lock',title:'Unselectable root',unselectable:true,expanded:true,children:[{key:'inner',title:'Inner leaf'}]}, {key:'lazy',title:'Lazy branch',lazy:true}]}],
    lazyLoad:(event,data)=>{pending[data.node.key]=$.Deferred();data.result=pending[data.node.key].promise();}
  });
  const tree=$.ui.fancytree.getTree(host), n=k=>tree.getNodeByKey(k);
  n('a').setSelected(true);
  assert(n('p').partsel&&!n('p').selected,'PASS leaf selection makes parent partial');
  assert(n('p').span.classList.contains('fancytree-partsel'),'PASS partial state reaches real DOM');
  n('b').setSelected(true);
  assert(n('p').selected&&n('p').span.classList.contains('fancytree-selected'),'PASS all leaves make parent selected');
  n('p').setSelected(false);
  assert(!n('a').selected&&!n('b').selected&&!n('p').partsel,'PASS ancestor deselection propagates');
  n('lock').setSelected(true);
  assert(!n('lock').selected&&!n('inner').selected,'PASS direct unselectable node is unchanged');
  n('group').setSelected(true);
  window.observe('default ancestor propagation into unselectable subtree',!!n('inner').selected);
  const promise=n('lazy').load();
  assert(n('lazy').isLoading(),'PASS real deferred lazy load enters loading state');
  pending.lazy.resolve([{key:'late',title:'Loaded leaf',selected:true}]);
  await new Promise((resolve,reject)=>promise.done(resolve).fail(reject));
  await new Promise((resolve,reject)=>n('lazy').setExpanded(true,{noAnimation:true}).done(resolve).fail(reject));
  assert(n('late')&&n('late').selected,'PASS lazy response installs real selected child');
  assert(n('late').span.classList.contains('fancytree-selected'),'PASS loaded state reaches real DOM');
  tree.destroy();window.done();
})().catch(window.fail);
