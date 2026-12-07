const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const {randomBytes} = require('node:crypto');
const root = path.resolve(__dirname, '..');
const mode = process.argv[2];
const suite = require('./suites.json')[mode];
if (!suite) throw new Error('expected baseline or target');
const file = path.join(root,suite.file);
if (!fs.existsSync(file) || fs.statSync(file).size === 0) throw new Error('missing or empty suite '+suite.file);
if (process.argv[3] !== '--child') {
  const token = randomBytes(16).toString('hex');
  const result = spawnSync(process.execPath,[__filename, mode, '--child', token],{cwd:root,encoding:'utf8',timeout:30000,maxBuffer:2*1024*1024});
  process.stdout.write(result.stdout || '');
  process.stderr.write(result.stderr || '');
  const marker = 'SUITE_COMPLETE '+token+' '+suite.groups.join(',');
  if (result.error || result.status !== 0 || !String(result.stdout).split('\n').includes(marker)) {
    console.error('suite failed or did not finish all assertion groups'); process.exitCode=1;
  }
} else {
  (async () => {
    const loaded = await import(require('node:url').pathToFileURL(file).href);
    const cases = loaded.default || loaded;
    for (const group of suite.groups) {
      assert.equal(typeof cases[group],'function','missing group '+group);
      let count=0;
      let active=true;
      const c={};
      for(const name of ['ok','equal','notEqual','deepEqual','notDeepEqual','throws','rejects','match']) {
        c[name]=(...args)=>{assert.ok(active,'assertion after group completed');count++;return assert[name](...args);};
      }
      await cases[group](Object.freeze(c));
      active=false;
      assert.ok(count>0,'no assertions in '+group);
      console.log('GROUP_OK '+group+' assertions='+count);
    }
    console.log('SUITE_COMPLETE '+process.argv[4]+' '+suite.groups.join(','));
  })().catch(error=>{console.error(error);process.exitCode=1;});
}
