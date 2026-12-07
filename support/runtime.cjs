const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const esbuild = require('./vendor/esbuild-wasm/lib/main.js');
const root = path.resolve(__dirname, '..');
const build = fs.mkdtempSync(path.join(os.tmpdir(), 'workbench-lexical-'));
process.on('exit', () => fs.rmSync(build, {recursive: true, force: true}));
const lexical = path.join(root, 'packages/lexical/src/index.ts');
for (const [name, entry] of [['lexical','lexical'], ['@lexical/history','lexical-history'],
  ['@lexical/headless','lexical-headless']]) {
  esbuild.buildSync({entryPoints:[path.join(root, 'packages', entry, 'src/index.ts')],
    outfile:path.join(build, 'node_modules', name, 'index.js'), bundle:true,
    platform:'node', format:'cjs', target:'node20', logLevel:'silent', tsconfigRaw:{compilerOptions:{useDefineForClassFields:false}},
    define:{__DEV__:'true'}, external:name==='lexical'?[]:['lexical'],
    alias:{...(name==='lexical'?{lexical}:{}),
      shared:path.join(root,'packages/shared/src'),
      '@lexical/utils':path.join(root,'support/utils-entry.ts')},
    plugins:[]});
}
module.exports = {
 L: require(path.join(build, 'node_modules/lexical')),
 H: require(path.join(build, 'node_modules/@lexical/history')),
 createHeadlessEditor: require(path.join(build, 'node_modules/@lexical/headless')).createHeadlessEditor,
};
