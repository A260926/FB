import fs from 'node:fs';if(!fs.readFileSync('src/index.js','utf8').includes('MicroModal'))throw Error('missing production source');
