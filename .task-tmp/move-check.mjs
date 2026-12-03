import assert from "node:assert/strict"
import "./dom-shim.mjs"
import { transformPositionForMove } from "../.task-build/src/trix/models/position_transform.js"

// Brute-force unit model: move span [s,e) to post-removal index p.
function brute(N, s, e, p) {
  const U = Array.from({ length: N }, (_, i) => i)
  const moved = U.slice(s, e)
  const R = U.slice(0, s).concat(U.slice(e))
  const F = R.slice(0, p).concat(moved).concat(R.slice(p))
  const newIndex = new Array(N)
  F.forEach((unit, idx) => { newIndex[unit] = idx })

  const right = new Array(N + 1)
  const left = new Array(N + 1)
  for (let pos = 0; pos <= N; pos++) {
    // before: follow right unit; after: follow left unit
    right[pos] = pos < N ? newIndex[pos] : N
    left[pos] = pos > 0 ? newIndex[pos - 1] + 1 : 0
  }
  return { right, left }
}

let cases = 0
for (const N of [1, 2, 3, 5, 8]) {
  for (let s = 0; s < N; s++) {
    for (let e = s + 1; e <= N; e++) {
      const L = e - s
      // every legal post-removal insertion slot
      for (let p = 0; p <= N - L; p++) {
        const { right, left } = brute(N, s, e, p)
        for (let pos = 0; pos <= N; pos++) {
          for (const bias of ["before", "after"]) {
            const got = transformPositionForMove(pos, bias, { start: s, end: e, insertPosition: p })
            const want = bias === "after" ? left[pos] : right[pos]
            assert.equal(got, want, `N=${N} s=${s} e=${e} p=${p} pos=${pos} bias=${bias} got=${got} want=${want}`)
            cases++
          }
        }
      }
    }
  }
}
console.log("MOVE_EXHAUSTIVE_OK:" + cases)
