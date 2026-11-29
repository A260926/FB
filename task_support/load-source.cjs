'use strict';
const fs = require('node:fs');
const path = require('node:path');
const Module = require('node:module');
process.env.NODE_PATH = path.resolve(__dirname, '../vendor/node_modules');
Module._initPaths();
const ts = require('typescript');
for (const key of ['__USE_ALT_AUDIO__','__USE_CMCD__','__USE_CONTENT_STEERING__','__USE_EME_DRM__','__USE_IFRAMES__','__USE_INTERSTITIALS__','__USE_M2TS_ADVANCED_CODECS__','__USE_MEDIA_CAPABILITIES__','__USE_SUBTITLES__','__USE_VARIABLE_SUBSTITUTION__']) globalThis[key] = false;
globalThis.__IN_WORKER__ = false;
globalThis.__VERSION__ = 'source';
globalThis.self = globalThis;
require.extensions['.ts'] = function(mod, name) {
  const text = fs.readFileSync(name, 'utf8');
  const out = ts.transpileModule(text, {fileName:name, compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.CommonJS,esModuleInterop:true}});
  mod._compile(out.outputText, name);
};
module.exports = {root:path.resolve(__dirname, '..')};
