'use strict'
const assert = require('node:assert/strict')
const domMock = require('../test-utils/domMock')
const render = require('../render/render')()
const m = require('../render/hyperscript')
const fragment = require('../render/fragment')
const clock = require('../test-utils/throttleMock')()
const api = require('../api/mount-redraw')(render, clock.schedule, console)
const win = domMock()
const root = win.document.createElement('div')
const server = win.document.createElement('aside')
root.appendChild(server)
let ids = ['a', 'b'], count = 0, empty = true
const lifecycle = []
const Pair = {
  oninit(v) { lifecycle.push('init:' + v.attrs.id) },
  onremove(v) { lifecycle.push('remove:' + v.attrs.id) },
  view(v) { return [m('span', v.attrs.id), m('button', {onclick() { count++ }}, String(count))] }
}
const App = {view() { return [
  m('main', ids.map(id => m(Pair, {key: id, id}))),
  fragment({}, empty ? [] : [m('em', 'now')])
] }}
api.mount(root, App)
assert.ok(!root.childNodes.includes(server))
const main = root.firstChild
const original = main.childNodes.slice()
assert.equal(original.length, 4)
ids.reverse(); api.redraw.sync()
assert.deepEqual(main.childNodes, [original[2],original[3],original[0],original[1]])
assert.deepEqual(lifecycle, ['init:a','init:b'])
original[1].dispatchEvent({type:'click'})
assert.equal(clock.queueLength(), 1)
clock.fire()
assert.equal(count, 1)
assert.equal(original[1].firstChild.nodeValue, '1')
empty = false; api.redraw.sync()
assert.equal(root.childNodes[1].nodeName, 'EM')
api.mount(root, null)
assert.equal(root.childNodes.length, 0)
assert.deepEqual(lifecycle, ['init:a','init:b','remove:b','remove:a'])
console.log('MITHRIL_BASELINE_OK first-mount-clears keyed-multinode-identity event-redraw empty-fragment unmount')
