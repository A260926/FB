import { stripTypeScriptTypes } from 'node:module'
import { readFileSync, writeFileSync, mkdirSync, existsSync, rmSync } from 'node:fs'
import { resolve, dirname, relative } from 'node:path'

// Node 24+ supplies the TypeScript transformer. No npm packages are loaded.
export function build(sourceRoot = resolve('src'), outputRoot = resolve('.task-build/src')) {
  rmSync(dirname(outputRoot), { recursive: true, force: true })
  const seen = new Set()
  const sourceFor = (file) => {
    for (const candidate of [file, file + '.ts', file + '/index.ts']) {
      if (existsSync(candidate) && candidate.endsWith('.ts')) return candidate
    }
    throw new Error('Missing production module: ' + file)
  }
  function visit(file) {
    file = sourceFor(file)
    if (seen.has(file)) return
    seen.add(file)
    let js = stripTypeScriptTypes(readFileSync(file, 'utf8'), { mode: 'strip' })
    js = js.replace(/(\bfrom\s*|\bimport\s*)(['"])(\.[^'"\n]+)\2/g, (match, prefix, quote, specifier) => {
      const dependency = sourceFor(resolve(dirname(file), specifier))
      visit(dependency)
      let path = relative(dirname(file), dependency).replace(/\.ts$/, '.mjs')
      if (!path.startsWith('.')) path = './' + path
      return prefix + quote + path + quote
    })
    const destination = resolve(outputRoot, relative(sourceRoot, file).replace(/\.ts$/, '.mjs'))
    mkdirSync(dirname(destination), { recursive: true })
    writeFileSync(destination, js)
  }
  for (const entry of ['hono.ts', 'helper/streaming/index.ts', 'utils/stream.ts']) visit(resolve(sourceRoot, entry))
  return [...seen].map(file => relative(sourceRoot, file)).sort()
}

if (process.argv[1] === new URL(import.meta.url).pathname) {
  console.log('BUILD_PRODUCTION_MODULES=' + build().length)
}
