import {readFileSync,writeFileSync,readdirSync} from 'node:fs';
const glob=dir=>readdirSync(dir).filter(n=>n.endsWith('.js')).sort().map(n=>dir+'/'+n);
// Same unminified concatenation order as upstream Gruntfile.js.
const files=['src/hammer.prefix.js','src/utils.js','src/input.js',...glob('src/input'),'src/touchaction.js','src/recognizer.js',...glob('src/recognizers'),'src/hammer.js','src/manager.js','src/expose.js','src/hammer.suffix.js'];
writeFileSync('hammer.js',files.map(f=>readFileSync(f,'utf8')).join('\n').replaceAll('{{PKG_VERSION}}','2.0.8'));
console.log('BUILD_SOURCE_MODULES '+files.length);
