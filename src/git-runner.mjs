import {spawnSync} from 'node:child_process';
import {mkdtempSync,writeFileSync,readFileSync,mkdirSync,rmSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {tmpdir} from 'node:os';
import {fileURLToPath} from 'node:url';
const env = {PATH:process.env.PATH,LANG:'C',LC_ALL:'C',GIT_CONFIG_NOSYSTEM:'1',GIT_CONFIG_GLOBAL:'/dev/null',GIT_AUTHOR_NAME:'Workbench Fixture',GIT_AUTHOR_EMAIL:'fixture@example.invalid',GIT_COMMITTER_NAME:'Workbench Fixture',GIT_COMMITTER_EMAIL:'fixture@example.invalid',GIT_AUTHOR_DATE:'2024-01-01T12:00:00Z',GIT_COMMITTER_DATE:'2024-01-01T12:00:00Z',GIT_TERMINAL_PROMPT:'0'};
export function git(dir,...args) {
  const r=spawnSync('git',['-c','core.hooksPath=/dev/null','-c','commit.gpgsign=false',...args],{cwd:dir,env,encoding:'utf8'});
  if(r.status!==0) throw new Error('git '+args[0]+': '+r.stderr);
  return r.stdout.trim();
}
export function makeRepository(dir) {
  mkdirSync(dir,{recursive:true}); git(dir,'init','-q','-b','main');
  const commit=(path,body,message)=>{writeFileSync(join(dir,path),body);git(dir,'add','--',path);git(dir,'commit','-q','-m',message);return git(dir,'rev-parse','HEAD');};
  const onto=commit('README.txt','base\n','Base');
  const first=commit('alpha.txt','alpha\n','Add alpha');
  const fix=commit('alpha.txt','alpha\nfixed\n','Extend alpha');
  const tail=commit('tail.txt','tail\n','Add tail');
  git(dir,'checkout','-q','-b','side',onto);
  const side=commit('side.txt','side\n','Add side');
  git(dir,'checkout','-q','main');git(dir,'merge','-q','--no-ff','-m','Join side','side');
  const merge=git(dir,'rev-parse','HEAD');
  return {onto,first,fix,tail,side,merge};
}
export function makeTodo(o) {
  return '# Review the two branches\nlabel onto\npick '+o.first+' Add alpha\nfixup '+o.fix+' Extend alpha\nlabel topic\nreset onto\npick '+o.side+' Add side\nlabel side\nreset topic # return to topic\npick '+o.tail+' Add tail\nmerge -C '+o.merge+' side # Join side\n';
}
export function runTodo(text) {
  // The plain-text workbench already limits subprocess input to non-script commands.
  const allowed=new Set(['pick','p','squash','s','fixup','f','label','l','reset','t','merge','m']);
  for(const line of text.split(/\r?\n/)){const t=line.trim();if(t&&!t.startsWith('#')&&!allowed.has(t.split(/\s/)[0]))throw new Error('unsupported command');}
  const dir=mkdtempSync(join(tmpdir(),'rebase-run-'));
  try {
    const o=makeRepository(dir),todo=join(dir,'proposed.todo');writeFileSync(todo,text);
    const editor=fileURLToPath(new URL('../task_support/sequence-editor.mjs',import.meta.url));
    const quote=s=>"'"+s.replaceAll("'","'\\''")+"'";
    const r=spawnSync('git',['-c','core.hooksPath=/dev/null','-c','commit.gpgsign=false','rebase','-i','--rebase-merges','--force-rebase',o.onto],{cwd:dir,encoding:'utf8',env:{...env,GIT_EDITOR:'true',GIT_SEQUENCE_EDITOR:quote(process.execPath)+' '+quote(editor),WORKBENCH_TODO:todo}});
    if(r.status!==0) throw new Error('rebase failed: '+r.stderr);
    const files={};for(const n of ['alpha.txt','tail.txt','side.txt'])files[n]=readFileSync(join(dir,n),'utf8');
    const graph=git(dir,'log','--format=%H %P%x09%s',o.onto+'..HEAD').split('\n').map(line=>{const [ids,subject]=line.split('\t');const [id,...parents]=ids.split(' ');return {id,parents,subject};});
    return {files,graph,head:git(dir,'rev-parse','HEAD'),version:git(dir,'--version')};
  } finally {rmSync(dir,{recursive:true,force:true});}
}
