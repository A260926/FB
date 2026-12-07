const fs = require('node:fs');
const {transform} = require('../vendor/node_modules/sucrase');
require.extensions['.ts'] = (module, filename) => {
  const source = fs.readFileSync(filename, 'utf8');
  module._compile(transform(source, {transforms:['typescript','imports'], filePath:filename}).code, filename);
};
