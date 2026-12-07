"use strict"
const assert = require("node:assert/strict")
const m = require("../render/hyperscript")
const makeDOM = require("../test-utils/domMock")
const makeRender = require("../render/render")

// A public consumer of the requested behavior, independent of authored tests.
module.exports = async function () {
  const window = makeDOM(), render = makeRender()
  const root = window.document.createElement("main")
  let finish, cancelCount = 0, initCount = 0, removeCount = 0
  const finished = new Promise(resolve => { finish = resolve })
  const Component = {
    oninit() { this.identity = {}; initCount++ },
    onbeforeremove() {
      return {finished, cancel() { cancelCount++ }}
    },
    onremove() { removeCount++ },
    view(vnode) { return [m("i", vnode.attrs.label), m("b", "tail")] }
  }
  const first = m(Component, {key: "panel", label: "before"})
  render(root, [first])
  const oldState = first.state
  const oldNodes = Array.from(root.childNodes)
  assert.equal(oldNodes.length, 2)
  render(root, [])
  const second = m(Component, {key: "panel", label: "after"})
  render(root, [second])
  assert.equal(cancelCount, 1, "Restoring a cancellable departure must cancel it once")
  assert.equal(initCount, 1, "Restoring must not construct another component")
  assert.strictEqual(second.state, oldState, "Component state identity must survive")
  assert.equal(root.childNodes.length, 2)
  oldNodes.forEach((node, i) => assert.strictEqual(root.childNodes[i], node))
  assert.equal(root.firstChild.firstChild.nodeValue, "after")
  finish()
  await new Promise(resolve => setImmediate(resolve))
  assert.equal(removeCount, 0, "An obsolete completion must not remove the restored instance")
  oldNodes.forEach((node, i) => assert.strictEqual(root.childNodes[i], node))
  console.log("PUBLIC_CONSUMER case_7dfde9c2 OK")
}
