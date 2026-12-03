import {spawnSync} from 'node:child_process';
import assert from 'node:assert/strict';
function run(command,args){const r=spawnSync(command,args,{encoding:'utf8',env:process.env,maxBuffer:32*1024*1024});process.stdout.write(r.stdout||'');process.stderr.write(r.stderr||'');if(r.error)throw r.error;if(r.status!==0)process.exit(r.status||1);return r.stdout}
const text=run('go',['test','-mod=vendor','-json','-count=1','.','-run','^TestRegionNavigation']);
const passed=new Set(text.split('\n').filter(Boolean).map(x=>JSON.parse(x)).filter(x=>x.Action==='pass').map(x=>x.Test));
for(const name of ['TestRegionNavigationResponses','TestRegionNavigationRedirect','TestRegionNavigationEvents'])assert(passed.has(name),'required executed test missing: '+name);
run('npm',['--prefix','alpinejs-plugin','run','build']);
const browser=run('node',['--test','alpinejs-plugin/test/region-navigation.test.mjs']);
const count=Number(browser.match(/# tests (\d+)/)?.[1]||0);assert(count>=5,'browser file must execute >=5 actual tests');assert(!/# skipped [1-9]/.test(browser),'browser checks cannot be skipped');
run('node',['examples/region-navigation/self-test.mjs']);
