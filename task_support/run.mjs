import { build } from './build.mjs'
import { existsSync } from 'node:fs'
import { spawnSync } from 'node:child_process'

const mode = process.argv[2]
if (!['baseline', 'target'].includes(mode)) throw new Error('Use baseline or target')
const target = 'test/cancellation-contract.test.mjs'
if (mode === 'target' && !existsSync(target)) throw new Error('Missing ' + target)
console.log('BUILD_PRODUCTION_MODULES=' + build().length)
const files = ['test/existing-streams.test.mjs']
if (mode === 'target') files.push(target)
const result = spawnSync(process.execPath, ['--test', ...files], { stdio: 'inherit' })
if (result.error) throw result.error
process.exit(result.status ?? 1)
