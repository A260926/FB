import fs from 'node:fs';import path from 'node:path';import {createRequire} from 'node:module';
const ts=createRequire(import.meta.url)('../vendor/typescript/typescript.cjs');
function files(p){return fs.readdirSync(p,{withFileTypes:true}).flatMap(e=>e.isDirectory()?files(path.join(p,e.name)):e.name.endsWith('.ts')&&!e.name.endsWith('.d.ts')?[path.join(p,e.name)]:[])}
export function build(){fs.rmSync('.build',{recursive:true,force:true});const program=ts.createProgram(files('src'),{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ESNext,moduleResolution:ts.ModuleResolutionKind.Bundler,rootDir:'src',outDir:'.build/src',noEmitOnError:false,skipLibCheck:true,declaration:false});if(program.emit().emitSkipped)throw Error('TypeScript emit skipped')}
