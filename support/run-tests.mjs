import {readFile} from 'node:fs/promises';
import {spawnSync} from 'node:child_process';
const files=process.argv.slice(2);
if(!files.length)throw new Error('Pass browser test files');
for(const file of files){const text=await readFile(file,'utf8');if(!text.trim())throw new Error('Empty target test');if(file.endsWith('carousel-sync.test.ts')&&(!/\bit\s*\(/.test(text)||/\b(?:it|describe)\.(?:skip|only)\s*\(/.test(text)))throw new Error('New sync tests must execute without skipping or selecting only a subset');}
const result=spawnSync(process.execPath,['node_modules/@web/test-runner/dist/bin.js','--config','support/browser-tests.config.mjs','--files',...files],{stdio:'inherit'});
if(result.error)throw result.error;
process.exitCode=result.status??1;
