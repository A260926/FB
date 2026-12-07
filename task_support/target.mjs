import { statSync } from 'node:fs'
import { spawnSync } from 'node:child_process'

const file = 'tests/comment-anchors.test.ts'
if (!statSync(file).isFile() || statSync(file).size === 0) throw new Error('Missing comment anchor integration tests')
const result = spawnSync(process.execPath, ['--import', 'tsx', '--test', '--test-reporter=tap', file], { encoding: 'utf8' })
process.stdout.write(result.stdout ?? '')
process.stderr.write(result.stderr ?? '')
if (result.error) throw result.error
const value = (key) => Number(result.stdout.match(new RegExp(`^# ${key} (\\d+)$`, 'm'))?.[1] ?? -1)
if (result.status !== 0 || value('pass') < 4 || value('fail') !== 0 || value('skipped') !== 0 || value('todo') !== 0) {
  throw new Error('Need at least four passing, non-skipped comment anchor cases')
}
