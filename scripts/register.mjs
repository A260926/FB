// Resolve the workspace packages straight from their `dev/` sources, plus the
// few third-party modules vendored under `vendor/`, so the repo runs without
// an `npm install`:
//   node --import ./scripts/register.mjs <script>
import {existsSync} from 'node:fs'
import {registerHooks} from 'node:module'
import path from 'node:path'
import {fileURLToPath, pathToFileURL} from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const vendor = {
  devlop: 'vendor/devlop/lib/default.js',
  debug: 'vendor/debug/index.js',
  'decode-named-character-reference':
    'vendor/decode-named-character-reference/index.js',
  'character-entities': 'vendor/character-entities/index.js'
}

function locate(specifier) {
  if (Object.hasOwn(vendor, specifier)) return path.join(root, vendor[specifier])
  if (specifier === 'micromark/stream')
    return path.join(root, 'packages/micromark/dev/stream.js')
  if (specifier === 'micromark' || specifier.startsWith('micromark-')) {
    const dir = path.join(root, 'packages', specifier)
    for (const file of ['dev/index.js', 'index.js', 'lib/default.js']) {
      if (existsSync(path.join(dir, file))) return path.join(dir, file)
    }
  }
}

registerHooks({
  resolve(specifier, context, nextResolve) {
    const file = locate(specifier)
    if (file) {
      return {url: pathToFileURL(file).href, format: 'module', shortCircuit: true}
    }
    return nextResolve(specifier, context)
  }
})
