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
 const Drawflow=load('src/drawflow.js').default;
 const container=document.getElementById('app');
 const editor=new Drawflow(container);editor.start();editor.reroute=true;
 const a=editor.addNode('source',0,2,20,20,'source',{},'<span>source</span>');
 const b=editor.addNode('target',2,0,240,20,'target',{},'<span>target</span>');
 let created=0,removed=0;
 editor.on('connectionCreated',()=>created++);
 editor.on('connectionRemoved',()=>removed++);
 editor.addConnection(a,b,'output_2','input_2');
 editor.addConnection(a,b,'output_2','input_2');
 assert.equal(created,1);
 assert.equal(container.querySelectorAll('svg.connection').length,1);
 assert.deepEqual(editor.getNodeFromId(a).outputs.output_2.connections,[{node:String(b),output:'input_2'}]);
 assert.deepEqual(editor.getNodeFromId(b).inputs.input_2.connections,[{node:String(a),input:'output_2'}]);
 editor.removeNodeOutput(a,'output_1');
 assert.deepEqual(editor.getNodeFromId(a).outputs.output_1.connections,[{node:String(b),output:'input_2'}]);
 assert.equal(editor.getNodeFromId(b).inputs.input_2.connections[0].input,'output_1');
 assert.equal(container.querySelectorAll('svg.connection.output_1.input_2').length,1);
 editor.removeNodeInput(b,'input_1');
 assert.equal(editor.getNodeFromId(a).outputs.output_1.connections[0].output,'input_1');
 assert.equal(container.querySelectorAll('svg.connection.output_1.input_1').length,1);
 const saved=editor.export();editor.import(saved);
 assert.equal(editor.getNodeFromId(b).inputs.input_1.connections.length,1);
 assert.equal(container.querySelectorAll('svg.connection').length,1);
 assert.equal(editor.removeSingleConnection(a,b,'output_1','input_1'),true);
 assert.equal(removed,1);
 assert.equal(editor.getNodeFromId(a).outputs.output_1.connections.length,0);
 assert.equal(editor.getNodeFromId(b).inputs.input_1.connections.length,0);
 assert.equal(container.querySelectorAll('svg.connection').length,0);
 console.log(`BASELINE_OK bidirectional=1 renumbered=1 saveReopen=1 removed=1 assertions=${assertions}`);
 if(process.argv[2]==='target'){
  const before=assertions;
  const target=require(path.join(root,'test/keyed-ports.cjs'));
  strict.equal(typeof target.run,'function');
  await target.run({assert,Drawflow,window:dom.window,document:dom.window.document});
  strict.ok(assertions>before,'target must execute assertions');
  console.log(`TARGET_OK assertions=${assertions-before}`);
 }
}
main().then(()=>dom.window.close()).catch(e=>{console.error(e);dom.window.close();process.exitCode=1;});
