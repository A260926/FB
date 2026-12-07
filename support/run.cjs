'use strict'
const fs = require('node:fs')
const path = require('node:path')
const { spawnSync } = require('node:child_process')
const root = path.resolve(__dirname, '..')
process.chdir(root)
const mode = process.argv[2]
if (!['baseline', 'target'].includes(mode)) throw Error('usage: node support/run.cjs baseline|target')
const file = mode === 'baseline' ? 'support/existing.test.cjs' : 'test/negotiation-vary.test.cjs'
if (!fs.statSync(file).isFile() || fs.readFileSync(file, 'utf8').trim().length === 0) throw Error('missing/empty test: ' + file)
const result = spawnSync(process.execPath, ['--test', '--test-reporter=tap', file], { cwd: root, encoding: 'utf8' })
const output = result.stdout + result.stderr
process.stdout.write(output)
if (result.status !== 0) process.exit(result.status || 1)
if (mode === 'target') {
  for (const group of ['dependency-recording', 'header-lifecycle', 'commit-barrier', 'request-isolation']) {
    if (!new RegExp('^ok \\d+ - ' + group + '$', 'm').test(output)) throw Error('missing passing group: ' + group)
  }
  if (!/^# skipped 0$/m.test(output) || !/^# todo 0$/m.test(output)) throw Error('skipped/todo tests are not allowed')
  console.log('NEGOTIATION_VARY_CONTRACT_PASS')
}
