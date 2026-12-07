const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const root = path.resolve(__dirname, '..');
globalThis.sabre = {};
globalThis.external = {};
for (const name of ['util','global-constants','color','style','lib/codepage','text-server','style-override','subtitle-event','subtitle-tags','subtitle-parser','scheduler','shader','font-server','stable-layout','canvas-2d-text-renderer','canvas-2d-shape-renderer','lib/BSpline','lib/earcut','renderer-main']) {
  let source = fs.readFileSync(path.join(root,'src',name+'.js'),'utf8');
  if (name === 'util') {
    // Execute exact upstream CPU utilities; omit browser video/canvas polyfills.
    // No DOM or media API replacement is installed in this Node process.
    const markers = ['//END ONE TIME WARN CODE', 'sabre["setArrayishWithStride"]', '//implement toBlob', 'sabre["totalObjectFreeze"]'];
    for (const marker of markers) if (!source.includes(marker)) throw Error('Upstream utility marker changed: '+marker);
    source = source.slice(0,source.indexOf(markers[0])) + '\n' + source.slice(source.indexOf(markers[1]),source.indexOf(markers[2])) + '\n' + source.slice(source.indexOf(markers[3]));
  }
  vm.runInThisContext('(function(){\n' + source + '\n}).call(globalThis);', {filename: name+'.js'});
}
module.exports = sabre;
