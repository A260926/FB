const fs=require('node:fs'),path=require('node:path');
const ts=require('../vendor/typescript/typescript.js');
const root=path.resolve(__dirname,'..');
const baseRoots=['packages/widgets/src/splitpanel.ts','packages/widgets/src/boxengine.ts',
 'packages/messaging/src/index.ts','packages/properties/src/index.ts'];
const extra='packages/widgets/src/splithandlegroup.ts';
function resolve(from,spec) {
 if(spec==='crypto')return 'node:crypto';
 const stem=spec.startsWith('.')?path.posix.join(path.posix.dirname(from),spec):
  spec.startsWith('@lumino/')?'packages/'+spec.slice(8)+'/src/index':null;
 if(!stem)throw Error('unbundled dependency '+spec+' from '+from);
 for(const p of [stem,stem+'.ts',stem+'/index.ts'])if(fs.existsSync(path.join(root,p)))return p;
 throw Error('missing production dependency '+stem);
}
function compile() {
 const graph={}; const visit=(id)=>{
  if(graph[id])return;graph[id]={code:'',deps:{}};
  const source=fs.readFileSync(path.join(root,id),'utf8');
  const out=ts.transpileModule(source,{fileName:id,compilerOptions:{target:ts.ScriptTarget.ES2020,
   module:ts.ModuleKind.CommonJS,esModuleInterop:false},reportDiagnostics:true});
  const errors=(out.diagnostics||[]).filter(x=>x.category===ts.DiagnosticCategory.Error);
  if(errors.length)throw Error(ts.formatDiagnosticsWithColorAndContext(errors,{getCanonicalFileName:x=>x,getCurrentDirectory:()=>root,getNewLine:()=> '\n'}));
  graph[id].code=out.outputText;
  for(const m of out.outputText.matchAll(/require\(["']([^"']+)["']\)/g)){
   const dep=resolve(id,m[1]);graph[id].deps[m[1]]=dep;if(!dep.startsWith('node:'))visit(dep);
  }
 };
 for(const id of baseRoots)visit(id);if(fs.existsSync(path.join(root,extra)))visit(extra);
 return graph;
}
function makeLoad(graph) {
 const cache={};function load(id){if(id.startsWith('node:')){if(typeof require==='function')return require(id);throw Error('Node builtin unavailable in browser '+id);}if(cache[id])return cache[id].exports;
  const row=graph[id];if(!row)throw Error('module not in graph '+id);
  const mod={exports:{}};cache[id]=mod;
  new Function('require','module','exports',row.code)(s=>load(row.deps[s]),mod,mod.exports);
  return mod.exports;
 }return load;
}
function build() {
 const graph=compile();const dest=path.join(root,'.task-build');fs.mkdirSync(dest,{recursive:true});
 const publicCode=`const L={SplitPanel:load('packages/widgets/src/splitpanel.ts').SplitPanel,
 Widget:load('packages/widgets/src/widget.ts').Widget,
 SplitLayout:load('packages/widgets/src/splitlayout.ts').SplitLayout,
 BoxEngine:load('packages/widgets/src/boxengine.ts').BoxEngine,
 BoxSizer:load('packages/widgets/src/boxengine.ts').BoxSizer,
 MessageLoop:load('packages/messaging/src/index.ts').MessageLoop,
 Message:load('packages/messaging/src/index.ts').Message};
 if(graph[${JSON.stringify(extra)}])L.SplitHandleGroup=load(${JSON.stringify(extra)}).SplitHandleGroup;
 globalThis.L=L;`;
 const bundle='(()=>{const graph='+JSON.stringify(graph)+';const load=('+makeLoad.toString()+')(graph);'+publicCode+'})();';
 fs.writeFileSync(path.join(dest,'lumino.js'),bundle);
 fs.writeFileSync(path.join(dest,'build-graph.json'),JSON.stringify(Object.keys(graph).sort(),null,2));
 return {graph,load:makeLoad(graph)};
}
exports.build=build;
if(require.main===module){const {graph}=build();console.log('LUMINO_OFFLINE_BUILD',Object.keys(graph).length);}
