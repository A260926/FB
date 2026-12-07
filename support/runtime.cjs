const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const {JSDOM} = require('./tools/node_modules/jsdom');
const esbuild = require('./tools/node_modules/esbuild-wasm');
const dom = new JSDOM('<!doctype html><html><body></body></html>',{pretendToBeVisual:true});
for (const name of ['window','document','navigator','Node','Text','Element','HTMLElement','HTMLParagraphElement','MutationObserver','DOMParser','File','FileReader','Blob','Range','Selection']) {
  Object.defineProperty(globalThis,name,{value:dom.window[name],configurable:true});
}
globalThis.getComputedStyle=dom.window.getComputedStyle.bind(dom.window);
const build = fs.mkdtempSync(path.join(os.tmpdir(),'workbench-quill-'));
process.on('exit',()=>fs.rmSync(build,{recursive:true,force:true}));
esbuild.buildSync({entryPoints:[path.join(__dirname,'entry.ts')],outfile:path.join(build,'quill.cjs'),
  bundle:true,platform:'node',format:'cjs',target:'node20',logLevel:'silent',
  nodePaths:[path.join(__dirname,'tools/node_modules')],
  tsconfigRaw:{compilerOptions:{useDefineForClassFields:false}}});
module.exports = {...require(path.join(build,'quill.cjs')),dom};
