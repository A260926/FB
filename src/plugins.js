export function environment(input,controls={}){
 const log=[],counts=new Map(),stableTheme={name:input.theme};
 const next=id=>{const n=(counts.get(id)||0)+1;counts.set(id,n);log.push(['setup',id,n]);return id+'#'+n;};
 function finish(id,services,register,extra={}){
  register(null,{...services,...extra,onDestroy:async()=>{log.push(['destroy',id]);if(services.preview)services.preview.node.remove();}});
 }
 function palette(version){return {packagePath:'plugins/palette',provides:['palette','theme'],consumes:[],version:String(version),setup(options,imports,register){
  const id=next(options.packagePath),provided={palette:{id,color:'v'+version},theme:stableTheme};
  if(controls.paletteGate){controls.paletteGate.wait().then(()=>finish(id,provided,register));}else finish(id,provided,register);
 }};}
 const catalogue=[palette(input.version),
 {packagePath:'plugins/tokens',provides:['tokens'],consumes:['palette'],setup(o,i,r){const id=next(o.packagePath);finish(id,{tokens:{id,text:i.palette.color+'/tokens'}},r);}},
 {packagePath:'plugins/styles',provides:['styles'],consumes:['theme'],setup(o,i,r){const id=next(o.packagePath);finish(id,{styles:{id,text:i.theme.name+'/styles'}},r);}},
 {packagePath:'plugins/preview',provides:['preview'],consumes:['palette','tokens','styles'],setup(o,i,r){
  const id=next(o.packagePath);let binding=i,count=0;const node=document.createElement('article');node.dataset.instance=id;
  const preview={id,node,get count(){return count;},render(){count++;node.textContent=[binding.palette.color,binding.tokens.text,binding.styles.text,'count='+count].join('|');return node.textContent;}};
  const onRebind=async(nextImports,changedNames)=>{
   log.push(['prepare',id,[...changedNames]]);if(controls.rebindGate)await controls.rebindGate.wait();
   if(controls.rejectRebind)throw Error('rebind rejected');if(controls.declineRebind)return false;
   return {commit(){log.push(['commit',id]);binding=nextImports;},async cancel(){log.push(['cancel',id]);}};
  };
  finish(id,{preview},r,{onRebind});
 }},
 {packagePath:'plugins/toolbar',provides:['toolbar'],consumes:['preview'],setup(o,i,r){const id=next(o.packagePath);finish(id,{toolbar:{id,render:()=>input.previewTitle+':'+i.preview.render()}},r);}},
 {packagePath:'plugins/status',provides:['status'],consumes:[],setup(o,i,r){const id=next(o.packagePath);finish(id,{status:{id,text:input.status}},r);}}
 ];
 return {catalogue,log,counts,palette,controls};
}
