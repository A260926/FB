'use strict'
const fs = require('node:fs')
const path = require('node:path')
const root = path.resolve(__dirname, '..')
for (const item of require('../vendor/install-map.json')) {
  const dst = path.join(root, item.destination)
  fs.mkdirSync(path.dirname(dst), { recursive: true })
  fs.cpSync(path.join(root, item.source), dst, { recursive: true })
}
console.log('LOCAL_DEPENDENCIES_COPIED')
