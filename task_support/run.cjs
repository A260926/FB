const fs = require('node:fs');
const path = require('node:path');
const strict = require('node:assert/strict');
const root = path.resolve(__dirname, '..');
const buildDir = path.join(root, '.task-build');
fs.mkdirSync(buildDir, {recursive:true});
let assertions = 0;
const assert = new Proxy(strict, {
  apply(fn, self, args) { assertions++; return Reflect.apply(fn,self,args); },
  get(obj, key) { const v=obj[key]; return typeof v === 'function' ? (...args)=>{assertions++;return v(...args);} : v; }
});
const {JSDOM} = require('jsdom');
const dom = new JSDOM('<!doctype html><body><div id="app"></div></body>', {url:'http://localhost/'});
for (const key of ['window','document','HTMLElement','Element','SVGElement','Node','MouseEvent','KeyboardEvent','Event']) global[key]=dom.window[key];
process.env.NODE_PATH=path.join(__dirname,'node_modules');require('node:module').Module._initPaths();
const esbuild = require('esbuild');
const modules = new Map();
let coreFile;
function load(relativePath) {
 const input=path.resolve(root,relativePath);
 if(!input.startsWith(root+path.sep)) throw new Error('module outside source root');
 if(modules.has(input)) return modules.get(input);
 const file=path.join(buildDir,require('node:crypto').createHash('sha256').update(input).digest('hex')+'.cjs');
 esbuild.buildSync({entryPoints:[input],outfile:file,bundle:true,platform:'node',format:'cjs',logLevel:'warning',
  nodePaths:[path.join(__dirname,'node_modules')],
  alias:{'@baklavajs/events':path.join(root,'packages/events/src/index.ts'),...(coreFile?{'@baklavajs/core':coreFile}:{})},
  external:['vue','uuid',...(coreFile?[coreFile]:[])]});
 const result=require(file);modules.set(input,result);return result;
}
async function main(){
 const core = load('packages/core/src/index.ts');
 coreFile=path.join(buildDir,require('node:crypto').createHash('sha256').update(path.join(root,'packages/core/src/index.ts')).digest('hex')+'.cjs');
 const vue=require('vue');
 const TestNode=load('packages/core/test/TestNode.ts').default;
 const OutputNode=load('packages/core/test/OutputNode.ts').default;
 const editor=new core.Editor();
 const a=editor.graph.addNode(new TestNode());
 const b=editor.graph.addNode(new OutputNode());
 const c=editor.graph.addNode(new OutputNode());
 const {useCommandHandler}=load('packages/renderer-vue/src/commands/index.ts');
 const history=load('packages/renderer-vue/src/history/index.ts');
 const commands=useCommandHandler();
 const scope=vue.effectScope();
 scope.run(()=>history.useHistory(vue.shallowRef(editor.graph),commands));
 commands.executeCommand(history.START_TRANSACTION_COMMAND);
 const ab=editor.graph.addConnection(a.outputs.b,b.inputs.input);
 const ac=editor.graph.addConnection(a.outputs.b,c.inputs.input);
 commands.executeCommand(history.COMMIT_TRANSACTION_COMMAND);
 assert.equal(editor.graph.connections.length,2);
 assert.equal(a.outputs.b.connectionCount,2);
 assert.equal(b.inputs.input.connectionCount,1);
 assert.equal(c.inputs.input.connectionCount,1);
 assert.equal(editor.graph.addConnection(a.outputs.b,b.inputs.input),undefined);
 assert.equal(editor.graph.connections.length,2);
 commands.executeCommand(history.UNDO_COMMAND);
 assert.equal(editor.graph.connections.length,0);
 assert.equal(a.outputs.b.connectionCount,0);
 commands.executeCommand(history.REDO_COMMAND);
 assert.deepEqual(editor.graph.connections.map(x=>x.id).sort(),[ab.id,ac.id].sort());
 assert.equal(a.outputs.b.connectionCount,2);
 assert.equal(b.inputs.input.connectionCount,1);
 const token=Symbol('normal-guard');
 editor.graph.events.checkConnection.subscribe(token,(_,prevent)=>prevent());
 const d=editor.graph.addNode(new OutputNode());
 assert.equal(editor.graph.addConnection(a.outputs.b,d.inputs.input),undefined);
 assert.equal(d.inputs.input.connectionCount,0);
 editor.graph.events.checkConnection.unsubscribe(token);
 scope.stop();
 console.log(`BASELINE_OK fanout=2 groupedUndo=0 groupedRedo=2 assertions=${assertions}`);
 if(process.argv[2]==='target'){
  const before=assertions;
  const target=load('packages/renderer-vue/test/output-transfer.ts');
  strict.equal(typeof target.run,'function');
  await target.run({assert,core,vue,load});
  strict.ok(assertions>before,'target must execute assertions');
  console.log(`TARGET_OK assertions=${assertions-before}`);
 }
}
main().then(()=>dom.window.close()).catch(e=>{console.error(e);dom.window.close();process.exitCode=1;});
