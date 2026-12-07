'use strict'
const {registerHooks} = require('node:module')
const {existsSync, statSync} = require('node:fs')
const {fileURLToPath, pathToFileURL} = require('node:url')
const {resolve} = require('node:path')
const root = resolve(__dirname, '..')
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier === 'debounce') return {url:pathToFileURL(resolve(__dirname,'vendor/debounce/index.js')).href, shortCircuit:true}
    if (specifier.startsWith('.') && context.parentURL?.startsWith(pathToFileURL(root + '/src/').href)) {
      const url = new URL(specifier, context.parentURL)
      const path = fileURLToPath(url)
      if (existsSync(path) && statSync(path).isDirectory()) url.pathname += '/index.js'
      else if (!existsSync(path) && existsSync(path + '.js')) url.pathname += '.js'
      return nextResolve(url.href, context)
    }
    return nextResolve(specifier, context)
  },
  load(url, context, nextLoad) {
    if (url.startsWith(pathToFileURL(root + '/src/').href) && url.endsWith('.js')) return nextLoad(url, {...context,format:'module'})
    return nextLoad(url, context)
  }
})
