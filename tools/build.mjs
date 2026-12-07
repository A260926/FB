import fs from 'node:fs';
import path from 'node:path';
const clean = code => code.split('\n').filter(line => !/^\s*(?:var\s+log\s*=|log\.(?:trace|debug|info|warn|error|fatal|time|timeEnd|group|groupEnd))/.test(line)).join('\n').replace(/%%build:([^%]+)%%/g, (_, key) => ({version:'1.3.2', year:'2024', date:'source build'}[key] ?? key)).replace(/\/\*\s?build:replaceWith\((.*?)\)\s?\*\/.*?\*\s?build:replaceEnd\s?\*\//g,'$1');
fs.mkdirSync('.task-build', {recursive:true});
let core = fs.readFileSync('src/core/core.js','utf8').replace(/\/\*\s?build:includeCoreModule\((.*?)\)\s?\*\//g, (_, file) => fs.readFileSync(path.join('src/core',file),'utf8'));
fs.writeFileSync('.task-build/rangy-core.js', clean(core));
for (const file of fs.readdirSync('src/modules').filter(f=>f.endsWith('.js'))) {
  let code = fs.readFileSync('src/modules/'+file,'utf8').replace(/\/\*\s?build:modularizeWithRangyDependency\s?\*\/([\s\S]*?)\/\*\s?build:modularizeEnd\s?\*\//gm, (_, body) => '(function(rangy){'+body+'})(window.rangy);');
  fs.writeFileSync('.task-build/'+file, clean(code));
}
console.log('SOURCE_BUILD_OK');
