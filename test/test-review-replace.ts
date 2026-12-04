import {EditorState, Transaction, Plugin} from "prosemirror-state"
import {Node, Schema} from "prosemirror-model"
import {history, undo, redo, undoDepth} from "prosemirror-history"
import {doc, p, img, em, eq, schema, builders} from "prosemirror-test-builder"
import {JSDOM} from "jsdom"
import ist from "ist"

import {
  SearchQuery,
  search,
  setSearchState,
  getSearchState,
  findNext,
  replaceAll,
  reviewReplace,
  getReviewBatch,
  reviewStartCommand,
  toggleReviewCandidateCommand,
  cancelReviewCommand,
  confirmReviewCommand,
  setReviewCandidateChecked,
  cancelReviewBatch,
  confirmReviewBatch,
  ReviewPanel
} from "prosemirror-search"
import type {ReviewBatch, ReviewStartOptions} from "prosemirror-search"

type QueryDoc = Node

interface Driver {
  state: EditorState
  dispatches: Transaction[]
  dispatch(tr: Transaction): void
}

function driver(initial: EditorState): Driver {
  let d: Driver = {
    state: initial,
    dispatches: [],
    dispatch(tr) {
      d.dispatches.push(tr)
      d.state = d.state.apply(tr)
    }
  }
  return d
}

function reviewState(doc: QueryDoc, extraPlugins: Plugin[] = [], withSearch = false): EditorState {
  let plugins: Plugin[] = []
  if (withSearch) plugins.push(search({initialQuery: new SearchQuery({search: "cat"})}))
  plugins.push(reviewReplace())
  plugins.push(...extraPlugins)
  return EditorState.create({doc, plugins})
}

function openBatch(d: Driver, options: ReviewStartOptions): ReviewBatch {
  let ok = reviewStartCommand(options)(d.state, tr => d.dispatch(tr))
  ist(ok, true)
  let batch = getReviewBatch(d.state)
  ist(!!batch, true)
  return batch!
}

function textOf(state: EditorState) {
  return JSON.stringify(state.doc.textBetween(0, state.doc.content.size))
}

function footnoteSchema() {
  let footnoteSchema = new Schema({
    nodes: schema.spec.nodes.addBefore("image", "footnote", {
      group: "inline",
      content: "text*",
      inline: true,
      // The view treats the node as a leaf even though it has content.
      atom: true,
      toDOM: () => ["footnote", 0],
      parseDOM: [{tag: "footnote"}]
    }),
    marks: schema.spec.marks
  })
  return builders(footnoteSchema, {
    p: {nodeType: "paragraph"},
    footnote: {nodeType: "footnote"},
    img: {nodeType: "image", src: "img.png"},
    em: {markType: "em"}
  })
}

describe("review-replace", () => {
  describe("batch identity and freezing", () => {
    it("assigns stable ids and default-checked candidates at opening", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let batch = openBatch(d, {search: "cat", replace: "DOG"})

      ist(batch.candidates.length, 2)
      ist(batch.candidates[0].id, `${batch.id}#c0`)
      ist(batch.candidates[1].id, `${batch.id}#c1`)
      ist(batch.candidates.every(c => c.checked), true)
      ist(batch.query.search, "cat")
      ist(batch.query.replace, "DOG")
      ist(batch.range.from, 0)
      ist(batch.range.to, 9) // doc(p("cat cat")) content size
      ist(batch.candidates[0].initialFrom, 1)
      ist(batch.candidates[0].initialTo, 4)
      ist(batch.candidates[1].initialFrom, 5)
      ist(batch.candidates[1].initialTo, 8)
      ist(batch.candidates[0].matchText, "cat")
    })

    it("freezes query, replace expression and range against active search changes", () => {
      let d = driver(reviewState(doc(p("cat cat")), [], true))
      let batch = openBatch(d, {search: "cat", replace: "DOG", range: {from: 0, to: 9}})

      // The ordinary search plugin keeps its own live query.
      let tr = setSearchState(d.state.tr, new SearchQuery({search: "dog", replace: "X"}))
      d.state = d.state.apply(tr)
      ist(getSearchState(d.state)!.query.search, "dog")

      let current = getReviewBatch(d.state)!
      ist(current.id, batch.id)
      ist(current.query.search, "cat")
      ist(current.query.replace, "DOG")
      ist(current.candidates.length, 2)
    })

    it("fixes the search range for the lifetime of the batch", () => {
      let d = driver(reviewState(doc(p("one two one"))))
      let batch = openBatch(d, {search: "one", range: {from: 0, to: 8}})
      ist(batch.candidates.length, 1)
      ist(batch.candidates[0].from, 1)
      ist(batch.range.to, 8)

      d.state = d.state.apply(d.state.tr.insertText("xxx ", 1))
      let current = getReviewBatch(d.state)!
      ist(current.range.to, 8)
      ist(current.candidates.length, 1)
      ist(current.candidates[0].id, batch.candidates[0].id)
    })

    it("does not let newly appearing hits join an existing batch", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let batch = openBatch(d, {search: "cat", replace: "DOG"})
      let ids = batch.candidates.map(c => c.id).join("|")

      // Collaborator inserts another "cat " in front, through the
      // history plugin's no-history metadata convention.
      let collab = d.state.tr.insertText("cat ", 1).setMeta("addToHistory", false)
      d.state = d.state.apply(collab)

      let current = getReviewBatch(d.state)!
      ist(current.candidates.length, 2)
      ist(current.candidates.map(c => c.id).join("|"), ids)
      ist(textOf(d.state), '"cat cat cat"')
      // The two original identities moved to their new positions.
      ist(current.candidates[0].from, 5)
      ist(current.candidates[0].to, 8)
      ist(current.candidates[1].from, 9)
      ist(current.candidates[1].to, 12)
      // The brand-new leading cat occupies [1, 5) and is not a candidate.
      ist(current.candidates.every(c => c.from !== 1), true)
    })
  })

  describe("position mapping and conflict latching", () => {
    it("moves candidates for insertions exactly at the left endpoint", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat"})
      d.state = d.state.apply(d.state.tr.insertText("X", 1))

      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(textOf(d.state), '"Xcat cat"')
      ist(c0.from, 2)
      ist(c0.to, 5)
      ist(c0.latched, false)
      ist(c0.conflicts.length, 0)
    })

    it("keeps candidates stable for insertions exactly at the right endpoint", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat"})
      d.state = d.state.apply(d.state.tr.insertText("Y", 4))

      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(textOf(d.state), '"catY cat"')
      ist(c0.from, 1)
      ist(c0.to, 4)
      ist(c0.latched, false)
      ist(c0.conflicts.length, 0)
    })

    it("moves candidates when text outside the match is deleted", () => {
      let d = driver(reviewState(doc(p("xx cat cat"))))
      let batch = openBatch(d, {search: "cat"})
      ist(batch.candidates[0].from, 4)
      d.state = d.state.apply(d.state.tr.delete(1, 4))

      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(textOf(d.state), '"cat cat"')
      ist(c0.from, 1)
      ist(c0.to, 4)
      ist(c0.conflicts.length, 0)
    })

    it("permanently conflicts when interior text is edited and later restored", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat"})

      // Insert a character between the first two letters of candidate 0.
      d.state = d.state.apply(d.state.tr.insertText("Z", 2))
      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(c0.latched, true)
      ist(c0.conflicts.some(c => c.code === "internally-edited"), true)

      // Delete the inserted character, rebuilding the exact original text.
      d.state = d.state.apply(d.state.tr.delete(2, 3))
      ist(textOf(d.state), '"cat cat"')
      c0 = getReviewBatch(d.state)!.candidates[0]
      ist(c0.latched, true)
      ist(c0.conflicts.some(c => c.code === "internally-edited"), true)
      // The live query matches again, but the latched conflict remains.
      ist(c0.conflicts.filter(c => c.code !== "internally-edited").length, 0)
    })

    it("marks formatting of candidate interior as a permanent conflict", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat"})
      d.state = d.state.apply(d.state.tr.addMark(1, 4, schema.marks.em.create()))

      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(c0.latched, true)
      ist(c0.conflicts.some(c => c.code === "internally-edited"), true)
      ist(d.state.doc.rangeHasMark(1, 4, schema.marks.em.create()), true)
    })

    it("tracks candidates through a transaction containing multiple steps", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat"})
      let tr = d.state.tr.insertText("Z", 2).insertText("Q", 1)
      ist(tr.steps.length, 2)
      d.state = d.state.apply(tr)

      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(textOf(d.state), '"QcZat cat"')
      ist(c0.latched, true)
      ist(c0.from, 2)
      ist(c0.to, 6)

      // A multi-step transaction whose steps only touch endpoints/outside
      // must not conflict the candidate.
      let d2 = driver(reviewState(doc(p("cat cat"))))
      openBatch(d2, {search: "cat"})
      let tr2 = d2.state.tr.insertText("P", 1).insertText("Q", 2)
      ist(tr2.steps.length, 2)
      d2.state = d2.state.apply(tr2)
      let c0b = getReviewBatch(d2.state)!.candidates[0]
      ist(textOf(d2.state), '"PQcat cat"')
      ist(c0b.latched, false)
      ist(c0b.from, 3)
      ist(c0b.to, 6)
      ist(c0b.conflicts.length, 0)
    })
  })

  describe("pre-confirm re-verification", () => {
    it("flags a lost whole-word boundary and lets the user submit the rest", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let batch = openBatch(d, {search: "cat", wholeWord: true, replace: "DOG"})
      ist(batch.candidates.length, 2)

      // Insert "s" directly after the first candidate -> "cats cat",
      // the whole-word condition for candidate 0 fails.
      d.state = d.state.apply(d.state.tr.insertText("s", 4))
      let current = getReviewBatch(d.state)!
      let c0 = current.candidates[0]
      let c1 = current.candidates[1]
      ist(c0.conflicts.some(c => c.code === "word-boundary"), true)
      ist(c1.conflicts.length, 0)
      ist(c1.from, 6)
      ist(c1.to, 9)

      // Confirming with the conflicted item still checked dispatches nothing.
      let calls: Transaction[] = []
      let blocked = confirmReviewBatch(d.state, current.id, tr => calls.push(tr))
      ist(blocked.ok, false)
      ist(blocked.dispatched, false)
      ist(calls.length, 0)
      ist(!!getReviewBatch(d.state), true)

      // Uncheck the conflicted candidate, then confirm the remaining one.
      let toggles: Transaction[] = []
      let toggleOutcome = setReviewCandidateChecked(
        d.state, current.id, c0.id, false, tr => { toggles.push(tr); d.state = d.state.apply(tr) }
      )
      ist(toggleOutcome.ok, true)
      ist(toggles.length, 1)

      let confirms: Transaction[] = []
      let result = confirmReviewBatch(d.state, current.id, tr => {
        confirms.push(tr)
        d.state = d.state.apply(tr)
      })
      ist(result.ok, true)
      ist(result.replaced, 1)
      ist(confirms.length, 1)
      ist(textOf(d.state), '"cats DOG"')
      ist(getReviewBatch(d.state), null)
    })

    it("re-checks regular-expression context at the mapped position", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "\\bcat\\b", regexp: true, replace: "DOG"})
      ist(getReviewBatch(d.state)!.candidates.length, 2)

      // Adjacent "s" defeats the regex word boundary even though the
      // mapped span still reads "cat".
      d.state = d.state.apply(d.state.tr.insertText("s", 4))
      let c0 = getReviewBatch(d.state)!.candidates[0]
      ist(c0.from, 1)
      ist(c0.to, 4)
      ist(c0.conflicts.some(c => c.code === "no-longer-matches"), true)

      // The second occurrence still matches the frozen regex.
      let c1 = getReviewBatch(d.state)!.candidates[1]
      ist(c1.conflicts.length, 0)
    })
  })

  describe("confirmation", () => {
    it("replaces every checked candidate in one dispatched transaction", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      openBatch(d, {search: "cat", replace: "DOG"})
      let batch = getReviewBatch(d.state)!

      let calls: Transaction[] = []
      let result = confirmReviewBatch(d.state, batch.id, tr => {
        calls.push(tr)
        d.state = d.state.apply(tr)
      })

      ist(result.ok, true)
      ist(result.replaced, 2)
      ist(calls.length, 1)
      ist(calls[0].steps.length, 2)
      ist(d.state.doc, doc(p("DOG DOG")), eq)
      ist(getReviewBatch(d.state), null)
    })

    it("runs the cat-cat collaboration scenario: only the unchecked conflict is skipped", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let batch = openBatch(d, {search: "cat", replace: "DOG"})
      let ids = batch.candidates.map(c => c.id).join("|")

      // Collaborator inserts a new "cat " in front.
      d.state = d.state.apply(d.state.tr.insertText("cat ", 1).setMeta("addToHistory", false))
      batch = getReviewBatch(d.state)!
      ist(batch.candidates.map(c => c.id).join("|"), ids)

      // The original second candidate is rewritten to "dog".
      let second = batch.candidates[1]
      d.state = d.state.apply(d.state.tr.delete(second.from, second.to).insertText("dog", second.from))
      batch = getReviewBatch(d.state)!
      ist(batch.candidates[1].latched, true)
      ist(textOf(d.state), '"cat cat dog"')

      // Both checked (second conflicted): confirm must do nothing and
      // must not consume the batch.
      let blockedCalls: Transaction[] = []
      let blocked = confirmReviewBatch(d.state, batch.id, tr => blockedCalls.push(tr))
      ist(blocked.ok, false)
      ist(blocked.stale, false)
      ist(blocked.dispatched, false)
      ist(blockedCalls.length, 0)
      ist(textOf(d.state), '"cat cat dog"')
      ist(getReviewBatch(d.state)!.id, batch.id)

      // Uncheck the conflicted second item.
      let toggles: Transaction[] = []
      setReviewCandidateChecked(d.state, batch.id, batch.candidates[1].id, false,
        tr => { toggles.push(tr); d.state = d.state.apply(tr) })
      ist(toggles.length, 1)

      // Only the first original candidate is replaced; the collaborator
      // cat and the manually rewritten "dog" are both preserved.
      let confirmCalls: Transaction[] = []
      let result = confirmReviewBatch(d.state, batch.id, tr => {
        confirmCalls.push(tr)
        d.state = d.state.apply(tr)
      })
      ist(result.ok, true)
      ist(result.replaced, 1)
      ist(confirmCalls.length, 1)
      ist(confirmCalls[0].steps.length, 1)
      ist(textOf(d.state), '"cat DOG dog"')
      ist(getReviewBatch(d.state), null)
    })

    it("does not mutate state or consume candidates on dispatch-less command queries", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let batch = openBatch(d, {search: "cat", replace: "DOG"})

      // A no-dispatch start command must not replace the active batch.
      ist(reviewStartCommand({search: "other"})(d.state), true)
      ist(getReviewBatch(d.state)!.id, batch.id)

      // No-dispatch toggle / cancel / confirm are pure queries.
      ist(toggleReviewCandidateCommand(batch.id, batch.candidates[0].id, false)(d.state), true)
      ist(getReviewBatch(d.state)!.candidates[0].checked, true)
      ist(cancelReviewCommand(batch.id)(d.state), true)
      ist(!!getReviewBatch(d.state), true)
      ist(confirmReviewCommand(batch.id)(d.state), true)
      ist(!!getReviewBatch(d.state), true)

      // Only the original start transaction was dispatched.
      ist(d.dispatches.length, 1)
    })

    it("ignores delayed actions from a previous batch after a new batch opens", () => {
      let d = driver(reviewState(doc(p("cat cat"))))
      let first = openBatch(d, {search: "cat"})
      let firstId = first.id
      let second = openBatch(d, {search: "dog"}) // no matches, still a valid batch
      let secondId = getReviewBatch(d.state)!.id
      ist(firstId !== secondId, true)
      ist(second.id, secondId)

      let staleCalls: Transaction[] = []
      let spy = (tr: Transaction) => { staleCalls.push(tr); d.state = d.state.apply(tr) }

      ist(toggleReviewCandidateCommand(firstId, `${firstId}#c0`, false)(d.state, spy), false)
      ist(cancelReviewCommand(firstId)(d.state, spy), false)
      ist(confirmReviewCommand(firstId)(d.state, spy), false)
      ist(confirmReviewBatch(d.state, firstId, spy).stale, true)
      ist(cancelReviewBatch(d.state, firstId, spy).stale, true)
      ist(staleCalls.length, 0)

      // The new batch is still active and its own actions work.
      ist(getReviewBatch(d.state)!.id, secondId)
      ist(cancelReviewCommand(secondId)(d.state, spy), true)
      ist(staleCalls.length, 1)
      ist(getReviewBatch(d.state), null)
    })

    it("coexists with the classic search plugin commands and highlights", () => {
      let state = EditorState.create({
        doc: doc(p("one one")),
        plugins: [
          search({initialQuery: new SearchQuery({search: "one", replace: "two"})}),
          reviewReplace()
        ]
      })
      let d = driver(state)
      openBatch(d, {search: "one", replace: "two"})
      let batchId = getReviewBatch(d.state)!.id

      let calls: Transaction[] = []
      let ok = findNext(d.state, tr => { calls.push(tr); d.state = d.state.apply(tr) })
      ist(ok, true)
      ist(calls.length, 1)
      // Selection-only movement does not touch the frozen batch.
      ist(getReviewBatch(d.state)!.id, batchId)
      ist(getReviewBatch(d.state)!.candidates.every(c => c.conflicts.length === 0), true)

      // The classic replaceAll still works through the search plugin.
      let replaceCalls: Transaction[] = []
      let replaced = replaceAll(d.state, tr => { replaceCalls.push(tr); d.state = d.state.apply(tr) })
      ist(replaced, true)
      ist(replaceCalls.length, 1)
      ist(d.state.doc, doc(p("two two")), eq)
    })
  })

  describe("rich-text capture groups", () => {
    it("preserves marks inside a captured group when reviewing", () => {
      let d = driver(reviewState(doc(p("(", em("hi"), ") (x)"))))
      let batch = openBatch(d, {search: "\\((.*?)\\)", regexp: true, replace: "[$1]"})
      ist(batch.candidates.length, 2)

      // Submit only the first match, leave "(x)" untouched.
      setReviewCandidateChecked(d.state, batch.id, batch.candidates[1].id, false,
        tr => d.dispatch(tr))
      let calls: Transaction[] = []
      let result = confirmReviewBatch(d.state, batch.id, tr => {
        calls.push(tr)
        d.state = d.state.apply(tr)
      })
      ist(result.ok, true)
      ist(calls.length, 1)
      ist(d.state.doc, doc(p("[", em("hi"), "] (x)")), eq)
      ist(d.state.doc.rangeHasMark(2, 4, schema.marks.em.create()), true)
    })

    it("preserves image leaf nodes copied by capture groups", () => {
      let d = driver(reviewState(doc(p("(", img(), ") (x)"))))
      let batch = openBatch(d, {search: "\\((.*?)\\)", regexp: true, replace: "[$1]"})
      ist(batch.candidates.length, 2)

      setReviewCandidateChecked(d.state, batch.id, batch.candidates[1].id, false,
        tr => d.dispatch(tr))
      let result = confirmReviewBatch(d.state, batch.id, tr => d.dispatch(tr))
      ist(result.ok, true)
      ist(d.state.doc, doc(p("[", img(), "] (x)")), eq)
      let images = 0
      d.state.doc.descendants(n => { if (n.type.name === "image") images++ })
      ist(images, 1)
    })

    it("does not flatten non-leaf atom content", () => {
      let b = footnoteSchema()
      let d = driver(reviewState(b.p("text ", b.footnote("This is the note"))))
      let batch = openBatch(d, {search: "note", replace: "NOTE"})
      ist(batch.candidates.length, 1)

      let calls: Transaction[] = []
      let result = confirmReviewBatch(d.state, batch.id, tr => {
        calls.push(tr)
        d.state = d.state.apply(tr)
      })
      ist(result.ok, true)
      ist(calls.length, 1)
      ist(d.state.doc, b.p("text ", b.footnote("This is the NOTE")), eq)

      let footnotes = 0
      d.state.doc.descendants(n => { if (n.type.name === "footnote") footnotes++ })
      ist(footnotes, 1)
    })
  })

  describe("history integration", () => {
    it("makes confirmation one undo step that reverts local replacement but keeps collaboration content", () => {
      let state = EditorState.create({
        doc: doc(p("cat cat")),
        plugins: [history(), reviewReplace()]
      })
      let d = driver(state)
      let batch = openBatch(d, {search: "cat", replace: "DOG"})

      // Collaborative insertion, explicitly excluded from history.
      d.state = d.state.apply(d.state.tr.insertText("cat ", 1).setMeta("addToHistory", false))
      batch = getReviewBatch(d.state)!

      let confirmCalls: Transaction[] = []
      let result = confirmReviewBatch(d.state, batch.id, tr => {
        confirmCalls.push(tr)
        d.state = d.state.apply(tr)
      })
      ist(result.ok, true)
      ist(confirmCalls.length, 1)
      ist(textOf(d.state), '"cat DOG DOG"')
      ist(undoDepth(d.state) >= 1, true)

      let undoCalls: Transaction[] = []
      let undone = undo(d.state, tr => { undoCalls.push(tr); d.state = d.state.apply(tr) })
      ist(undone, true)
      ist(undoCalls.length, 1)
      // The two local replacements are undone...
      ist(textOf(d.state), '"cat cat cat"')

      let redoCalls: Transaction[] = []
      let redone = redo(d.state, tr => { redoCalls.push(tr); d.state = d.state.apply(tr) })
      ist(redone, true)
      ist(redoCalls.length, 1)
      ist(textOf(d.state), '"cat DOG DOG"')
    })
  })

  describe("ReviewPanel DOM", () => {
    let dom: JSDOM
    let container: HTMLElement
    let savedDocument: PropertyDescriptor | undefined

    before(() => {
      dom = new JSDOM("<!doctype html><html><body></body></html>", {url: "https://review-check.invalid/"})
      savedDocument = Object.getOwnPropertyDescriptor(globalThis, "document")
      Object.defineProperty(globalThis, "document", {value: dom.window.document, configurable: true, writable: true})
    })

    after(() => {
      if (savedDocument) Object.defineProperty(globalThis, "document", savedDocument)
      else delete (globalThis as any).document
      dom.window.close()
    })

    beforeEach(() => {
      container = dom.window.document.createElement("div")
      dom.window.document.body.appendChild(container)
    })

    afterEach(() => {
      container.remove()
    })

    it("drives opening, toggling, conflict display and confirmation through real DOM events", () => {
      let state = EditorState.create({doc: doc(p("cat cat")), plugins: [reviewReplace()]})
      let listeners = new Set<() => void>()
      let dispatchCount = 0
      let host = {
        getState: () => state,
        dispatch(tr: Transaction) {
          dispatchCount++
          state = state.apply(tr)
          for (let listener of [...listeners]) listener()
        },
        subscribe(listener: () => void) {
          listeners.add(listener)
          return () => { listeners.delete(listener) }
        }
      }

      let panel = new ReviewPanel(container, host)
      let root = panel.root
      ist(!!root.querySelector(".pm-review-form"), true)

      // Drive the start form with real input + submit events.
      ;(root.querySelector(".pm-review-search") as HTMLInputElement).value = "cat"
      ;(root.querySelector(".pm-review-replace") as HTMLInputElement).value = "DOG"
      root.querySelector(".pm-review-form")!.dispatchEvent(
        new dom.window.Event("submit", {bubbles: true, cancelable: true})
      )
      ist(root.querySelectorAll(".pm-review-candidate").length, 2)
      ist(root.querySelectorAll(".pm-review-candidate-check:checked").length, 2)
      let startDispatches = dispatchCount
      ist(startDispatches, 1)

      // A collaborator edits the interior of candidate #1 through the host.
      host.dispatch(state.tr.insertText("Z", 2))
      let rows = root.querySelectorAll(".pm-review-candidate")
      ist(rows[0].className.includes("pm-review-candidate-conflict"), true)
      ist((rows[0].querySelector(".pm-review-candidate-reasons")!.textContent || "").includes("永久"), true)

      // Confirm while the conflicted row is still checked: blocked, no dispatch.
      ;(root.querySelector(".pm-review-confirm") as HTMLButtonElement).click()
      ist(dispatchCount, startDispatches + 1) // only the collab host dispatch counted
      let message = root.querySelector(".pm-review-message")!
      ist(message.className.includes("pm-review-message-error"), true)
      ist((message.textContent || "").includes("冲突"), true)
      ist(textOf(state), '"cZat cat"')

      // Uncheck the conflicted first row via a real change event.
      // Re-query because the blocked confirm re-rendered the list.
      let currentRows = root.querySelectorAll(".pm-review-candidate")
      let checkbox = currentRows[0].querySelector(".pm-review-candidate-check") as HTMLInputElement
      checkbox.checked = false
      checkbox.dispatchEvent(new dom.window.Event("change", {bubbles: true}))
      ist(dispatchCount, startDispatches + 2) // toggle dispatch

      // Confirm again: exactly one confirmation dispatch and success.
      ;(root.querySelector(".pm-review-confirm") as HTMLButtonElement).click()
      ist(dispatchCount, startDispatches + 3) // confirm dispatch
      ist(textOf(state), '"cZat DOG"')
      ist(root.querySelectorAll(".pm-review-candidate").length, 0)
      ist(root.querySelector(".pm-review-message")!.className.includes("pm-review-message-success"), true)

      panel.destroy()
      ist(container.querySelector(".pm-review-panel"), null)
    })
  })
})
