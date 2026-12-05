import {readFileSync, writeFileSync, mkdirSync, readdirSync, rmSync, cpSync, existsSync} from 'node:fs';
import {resolve, join, dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
import {createRequire} from 'node:module';
import {spawnSync} from 'node:child_process';
import {randomBytes} from 'node:crypto';
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
process.chdir(root);
const mode = process.argv[2];
if (!['baseline','target'].includes(mode)) throw Error('Use baseline or target');
const ts = createRequire(import.meta.url)('../vendor/typescript/lib/typescript.js');
const out = join(root, '.task-build');
rmSync(out, {recursive:true, force:true});
mkdirSync(join(out,'node_modules'), {recursive:true});
writeFileSync(join(out,'package.json'), JSON.stringify({name:'offline-workspace',type:'module'}));
const packages = [
 ['prosemirror-history','.', 'src/history.js'],
 ['prosemirror-model','vendor/prosemirror-model','src/index.js'],
 ['prosemirror-transform','vendor/prosemirror-transform','src/index.js'],
 ['prosemirror-state','vendor/prosemirror-state','src/index.js'],
 ['rope-sequence','vendor/rope-sequence','index.js'],
 ['orderedmap','vendor/orderedmap','index.js']
];
const files=[];
function collect(dir) { for(const e of readdirSync(dir,{withFileTypes:true})) {
 const path=join(dir,e.name);if(e.isDirectory()) collect(path);
 else if(path.endsWith('.ts')&&!path.endsWith('.d.ts')) files.push(path);
}}
for(const [,source] of packages) if(existsSync(join(root,source,'src'))) collect(join(root,source,'src'));
const paths=Object.fromEntries(packages.map(([name,source,main])=>[name,[join(root,source,main.replace(/\.js$/,'.ts'))]]));
const stage=join(out,'stage');
const program=ts.createProgram(files,{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ESNext,
 moduleResolution:ts.ModuleResolutionKind.Bundler,rootDir:root,outDir:stage,
 baseUrl:root,paths,skipLibCheck:true,noEmitOnError:false});
const syntax=program.getSyntacticDiagnostics();
if(syntax.length) throw Error(ts.formatDiagnosticsWithColorAndContext(syntax,{getCanonicalFileName:x=>x,getCurrentDirectory:()=>root,getNewLine:()=>"\n"}));
program.emit();
function copyCode(source,destination) {
 mkdirSync(destination,{recursive:true});
 for(const e of readdirSync(source,{withFileTypes:true})) {
  const input=join(source,e.name),output=join(destination,e.name);
  if(e.isDirectory()) copyCode(input,output);
  else if(e.name.endsWith('.js')) {
   const text=readFileSync(input,'utf8').replace(/(from\s*|import\s*)(["'])(\.[^"']+)\2/g,
    (whole,lead,quote,spec)=>lead+quote+(/\.[a-z]+$/i.test(spec)?spec:spec+'.js')+quote);
   writeFileSync(output,text);
  }
 }
}
for(const [name,source,main] of packages) {
 const destination=join(out,'node_modules',name);mkdirSync(destination,{recursive:true});
 writeFileSync(join(destination,'package.json'),JSON.stringify({name,type:'module',exports:'./'+main}));
 if(existsSync(join(root,source,'src'))) copyCode(join(stage,source==='.'?'':source,'src'),join(destination,'src'));
 else copyCode(join(root,source),destination);
 // Source package metadata must never replace the isolated runtime manifest.
 writeFileSync(join(destination,'package.json'),JSON.stringify({name,type:'module',exports:'./'+main}));
}
cpSync(join(root,'support/execute.mjs'),join(out,'execute.mjs'));
cpSync(join(root,'support/baseline.mjs'),join(out,'baseline.mjs'));
if(mode==='target') {
 const entry=join(root,'tests/branching-history.mjs');
 if(!existsSync(entry)||!readFileSync(entry,'utf8').trim()) throw Error('Missing or empty tests/branching-history.mjs');
 cpSync(join(root,'tests'),join(out,'tests'),{recursive:true});
}
const token=randomBytes(24).toString('hex');
const r=spawnSync(process.execPath,[join(out,'execute.mjs'),mode,token],{encoding:'utf8',timeout:90000});
process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');
if(r.error || r.status!==0 || !(r.stdout||'').includes('RUN_COMPLETED '+token)) process.exit(1);
console.log('RUN_EXIT 0');
