import "./dom-shim.mjs"
const cases = await import("../tests/feature-cases.mjs")
let n = 0
const check = (x, m) => { if (!x) throw new Error(m); n++ }
await cases.run(check)
console.log("FEATURE_MODULE_OK:" + n)
