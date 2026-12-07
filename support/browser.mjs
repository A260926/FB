import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';
import {createRequire} from 'node:module';
const {launch}=createRequire(import.meta.url)('./browser-launch.cjs');
import ts from '../vendor/typescript/typescript.cjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const test = process.argv[2];
const expected = process.argv[3] || 'CHECK_BASELINE_OK';
if (!test || !fs.statSync(path.join(root, test)).isFile()) throw Error('A browser test module is required');
const work = fs.mkdtempSync(path.join(os.tmpdir(), 'auto-check-browser-'));
try {
  let chrome=process.env.CHROME_BIN;
  chrome ||= ['/Applications/Google Chrome.app/Contents/MacOS/Google Chrome','/usr/bin/chromium','/usr/bin/chromium-browser','/usr/bin/google-chrome'].find(p=>fs.existsSync(p));
  if(!chrome)throw Error('Set CHROME_BIN to an installed Chromium executable');
  for (const dir of ['src', 'vendor', 'support', 'test']) {
    if (fs.existsSync(path.join(root, dir))) fs.cpSync(path.join(root, dir), path.join(work, dir), {recursive:true});
  }
  function compile(dir) {
    for (const item of fs.readdirSync(dir, {withFileTypes:true})) {
      const p = path.join(dir,item.name);
      if (item.isDirectory()) compile(p);
      else if (item.name.endsWith('.ts') && !item.name.endsWith('.d.ts')) {
        const code = ts.transpileModule(fs.readFileSync(p,'utf8'), {compilerOptions:{target:ts.ScriptTarget.ES2022,module:ts.ModuleKind.ES2022}}).outputText
          .replaceAll("'@github/mini-throttle'", "'../vendor/mini-throttle/index.js'");
        fs.writeFileSync(p.slice(0,-3)+'.js',code);
      }
    }
  }
  compile(path.join(work,'src'));
  const moduleURL = './'+test.replaceAll('\\','/');
  fs.writeFileSync(path.join(work,'index.html'), `<!doctype html><meta charset="utf-8"><pre id="result">RUNNING</pre><script type="module">
const result=document.querySelector('#result');
function fail(e){result.textContent='FAIL '+(e?.stack||e);}
window.addEventListener('error',e=>fail(e.error||e.message));
window.addEventListener('unhandledrejection',e=>fail(e.reason));
try { const m=await import(${JSON.stringify(moduleURL)}); if(typeof m.default!=='function') throw Error('Test must export a default function');
const data=await m.default(); result.textContent='PASS '+JSON.stringify(data); } catch(e) {fail(e);}
</script>`);
  const browser=await launch({root:work, executable:chrome});
  try {
    await browser.navigate('/index.html');
    await browser.until("Boolean(document.querySelector('#result') && /^(PASS|FAIL) /.test(document.querySelector('#result').textContent))", 1000);
    const output=await browser.evaluate("document.querySelector('#result').textContent");
    if (!output.startsWith('PASS ') || !output.includes(expected)) throw Error(output);
    console.log(output);
  } finally {await browser.close();}
} finally { fs.rmSync(work,{recursive:true,force:true}); }
