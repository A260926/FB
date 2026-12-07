const {Schema, Fragment, Slice} = require("../.task-build/node_modules/prosemirror-model")
const {
  Transform, MoveStep, Step, Mapping, StepMap, ReplaceStep
} = require("../.task-build/src")

const schema = new Schema({
  nodes: {
    doc: {content: "paragraph+"},
    paragraph: {content: "text*"},
    text: {}
  }
})

const orderedSchema = new Schema({
  nodes: {
    doc: {content: "heading paragraph*"},
    heading: {content: "text*"},
    paragraph: {content: "text*"},
    text: {}
  }
})

function p(text) { return schema.nodes.paragraph.create(null, schema.text(text)) }
function docOf(s, ...texts) { return s.nodes.doc.create(null, texts.map(t => s.nodes.paragraph.create(null, s.text(t))) ) }
function D(...texts) { return docOf(schema, ...texts) }
function insertionMap(pos, text) {
  return new Mapping([new ReplaceStep(pos, pos, new Slice(Fragment.from(p(text)), 0, 0)).getMap()])
}
function deletionMap(from, to) {
  return new Mapping([new ReplaceStep(from, to, Slice.empty).getMap()])
}

// The harness's assert helpers pass a message to node:assert, which requires
// one to be a string or function. Supply a generic message when a case omits
// it, so assertions stay terse.
function withMessages(c) {
  const wrap = (name) => (...args) => {
    if (args.length < (name === "check" ? 2 : 3)) args.push("assertion failed")
    return c[name](...args)
  }
  return {check: wrap("check"), equal: wrap("equal"), same: wrap("same"), different: wrap("different")}
}

exports.normal = (raw) => {
  const c = withMessages(raw)
  // Moving a single complete sibling block to the end and back.
  let doc = D("a", "b", "c")
  let forward = new MoveStep(0, 3, 9)
  let applied = forward.apply(doc)
  c.equal(applied.failed, null)
  c.equal(applied.doc.textContent, "bca")
  c.same(forward.from, 0)
  c.same(forward.to, 3)
  c.same(forward.target, 9)

  let inverse = forward.invert(doc)
  c.equal(inverse.from, 6)
  c.equal(inverse.to, 9)
  c.equal(inverse.target, 0)
  let restored = inverse.apply(applied.doc)
  c.equal(restored.failed, null)
  c.check(restored.doc.eq(doc))

  let tr = new Transform(doc)
  tr.moveRange(0, 3, 9)
  c.equal(tr.steps.length, 1)
  c.check(tr.doc.eq(applied.doc))
  c.check(tr.steps[0] instanceof MoveStep)
  let trBack = new Transform(doc)
  trBack.moveRange(3, 6, 0)
  c.equal(trBack.doc.textContent, "bac")
  c.check(trBack.steps[0].invert(doc).apply(trBack.doc).doc.eq(doc))

  // Moving a multi-block range towards the right and towards the left.
  let four = D("a", "b", "c", "d")
  let right = new MoveStep(0, 6, 12).apply(four)
  c.equal(right.failed, null)
  c.equal(right.doc.textContent, "cdab")
  let left = new MoveStep(6, 12, 0).apply(four)
  c.equal(left.failed, null)
  c.equal(left.doc.textContent, "cdab")
  c.check(new MoveStep(0, 6, 12).invert(four).apply(right.doc).doc.eq(four))
  c.check(new MoveStep(6, 12, 0).invert(four).apply(left.doc).doc.eq(four))

  // Moving to one of the source's own edges is a no-op.
  let sameDoc = new MoveStep(0, 3, 0).apply(doc)
  c.equal(sameDoc.failed, null)
  c.check(sameDoc.doc.eq(doc))
  c.check(new MoveStep(0, 3, 3).apply(doc).doc.eq(doc))
  c.check(new MoveStep(0, 3, 0).getMap() === StepMap.empty)
  let noopTr = new Transform(doc)
  noopTr.moveRange(0, 3, 3)
  c.equal(noopTr.steps.length, 0)
  c.check(noopTr.doc.eq(doc))

  // JSON round-trip through the registered step type.
  let step = new MoveStep(3, 6, 12)
  let json = step.toJSON()
  c.equal(json.stepType, "move")
  c.equal(json.from, 3)
  let recreated = Step.fromJSON(schema, json)
  c.check(recreated instanceof MoveStep)
  c.check(recreated.apply(four).doc.eq(step.apply(four).doc))

  // Chained moves within one transform and their accumulated history.
  let chained = new Transform(four)
  chained.moveRange(0, 3, 12)
  c.equal(chained.doc.textContent, "bcda")
  chained.moveRange(3, 6, 0)
  c.equal(chained.doc.textContent, "cbda", "second chained move")
  c.equal(chained.steps.length, 2)
  c.check(chained.steps[1].invert(chained.docs[1]).apply(chained.doc).doc.eq(chained.docs[1]))
  c.check(chained.steps[0].invert(chained.docs[0]).apply(chained.docs[1]).doc.eq(chained.docs[0]))
}

exports.interaction = (raw) => {
  const c = withMessages(raw)
  // A move to the right: positions inside the source follow the content,
  // positions between source and target shift by the moved size, and
  // positions after the target do not move.
  let doc = D("a", "b", "c", "d", "e")
  let move = new MoveStep(3, 6, 12)
  let map = move.getMap()

  c.same(map.map(4), 10)
  c.same(map.map(5), 11)
  c.same(map.map(7), 4)
  c.same(map.map(8), 5)
  c.same(map.map(9), 6)
  c.same(map.map(10), 7)
  c.same(map.map(11), 8)
  c.same(map.map(13), 13)
  c.same(map.map(14), 14)

  // Interior positions are not deletions.
  for (let pos = 4; pos <= 5; pos++) {
    let result = map.mapResult(pos)
    c.same(result.deleted, false)
    c.same(result.deletedBefore, false)
    c.same(result.deletedAfter, false)
    c.same(result.deletedAcross, false)
  }

  // Boundary positions follow the content on the side selected by assoc,
  // so the two associations stay apart.
  for (let [pos, before, after] of [[3, 3, 9], [6, 12, 3], [12, 9, 12]]) {
    c.same(map.map(pos, -1), before)
    c.same(map.map(pos, 1), after)
    c.different(map.map(pos, -1), map.map(pos, 1))
  }

  // The same thing moving to the left.
  let leftStep = new MoveStep(6, 9, 0)
  let leftMap = leftStep.getMap()
  c.same(leftMap.map(1), 4)
  c.same(leftMap.map(2), 5)
  c.same(leftMap.map(3), 6)
  c.same(leftMap.map(7), 1)
  c.same(leftMap.map(8), 2)
  for (let [pos, before, after] of [[0, 0, 3], [6, 9, 0], [9, 3, 9]]) {
    c.same(leftMap.map(pos, -1), before)
    c.same(leftMap.map(pos, 1), after)
    c.different(leftMap.map(pos, -1), leftMap.map(pos, 1))
  }

  // The map composes with the existing Mapping class.
  let mapping = new Mapping([map])
  c.same(mapping.map(4, 1), 10)
  c.same(mapping.map(7, 1), 4)
  c.same(mapping.map(3, -1), 3)
  c.same(mapping.map(3, 1), 9)
  c.same(mapping.mapResult(4, 1).deleted, false)

  // ... and inverts through both StepMap.invert and Mapping.invert.
  let inverted = map.invert()
  c.same(inverted.map(10, 1), 4)
  c.same(inverted.map(4, 1), 7)
  c.same(inverted.map(9, -1), 12)
  c.same(inverted.map(9, 1), 3)
  let inverseMapping = mapping.invert()
  for (let pos of [1, 2, 4, 5, 7, 8, 10, 11]) {
    let there = mapping.map(pos, 1)
    c.same(inverseMapping.map(there, 1), pos)
  }
  // Boundary positions also round-trip when mapped with the same assoc.
  for (let pos of [3, 6, 12]) {
    for (let assoc of [-1, 1]) {
      c.same(inverseMapping.map(mapping.map(pos, assoc), assoc), pos)
    }
  }
  c.same(inverseMapping.map(9, -1), 12)
  c.same(inverseMapping.map(9, 1), 3)
  c.same(inverseMapping.mapResult(10, 1).deleted, false)

  // Composing with an ordinary insertion outside of the moved range
  // remaps the step and still applies to the changed document.
  let insertDoc = D("x", "a", "b", "c", "d", "e")
  let remapped = move.map(insertionMap(0, "x"))
  c.check(remapped instanceof MoveStep)
  c.same(remapped.from, 6)
  c.same(remapped.to, 9)
  c.same(remapped.target, 15)
  let remappedResult = remapped.apply(insertDoc)
  c.equal(remappedResult.failed, null)
  c.equal(remappedResult.doc.textContent, "xacdbe", "remapped move applies")

  // Deletion information from other steps is still reported when the
  // mapping is composed.
  let deleting = new Mapping([map, new ReplaceStep(9, 12, Slice.empty).getMap()])
  c.same(deleting.mapResult(4, -1).deleted, true, "deletion survives composition")
  c.same(deleting.mapResult(5, 1).deleted, true)
  c.same(deleting.mapResult(8, 1).deleted, false)
}

exports.failure = (raw) => {
  const c = withMessages(raw)
  let doc = D("a", "b", "c", "d")

  // Source ranges that aren't complete, non-empty sibling ranges.
  for (let step of [
    new MoveStep(1, 3, 12),
    new MoveStep(3, 7, 12),
    new MoveStep(0, 0, 12),
    new MoveStep(3, 0, 12),
    new MoveStep(4, 4, 12),
    new MoveStep(1, 4, 12)
  ]) {
    let result = step.apply(doc)
    c.check(result.failed != null)
    c.same(result.doc, null)
  }

  // Targets that aren't sibling boundaries or that fall inside the source.
  for (let step of [
    new MoveStep(0, 3, 4),
    new MoveStep(0, 3, 13),
    new MoveStep(0, 6, 3),
    new MoveStep(3, 9, 6)
  ]) {
    c.check(step.apply(doc).failed != null)
  }

  // Positions outside of the document, invalid integers, and source
  // ranges that cross parent nodes.
  for (let step of [
    new MoveStep(-1, 3, 9),
    new MoveStep(0, 3, -1),
    new MoveStep(0, 3, 99),
    new MoveStep(0.5, 3, 9),
    new MoveStep(0, 3.5, 9)
  ]) {
    c.check(step.apply(doc).failed != null)
  }
  let two = D("a", "b")
  c.check(new MoveStep(1, 4, 0).apply(two).failed != null)

  // A move that would leave the parent's content invalid fails without
  // changing anything.
  let ordered = docOf(orderedSchema, "h", "a", "b")
  let invalid = new MoveStep(3, 6, 0).apply(ordered)
  c.check(invalid.failed != null)
  c.same(invalid.doc, null)

  // Transform.moveRange throws on failure but doesn't record the failed
  // step, so the accumulated document and step list stay untouched.
  let tr = new Transform(doc)
  tr.insert(0, p("x"))
  let before = tr.doc, stepCount = tr.steps.length
  let threw = false
  try { tr.moveRange(0, 6, 3) } catch (e) { threw = true }
  c.same(threw, true)
  c.check(tr.doc.eq(before))
  c.same(tr.steps.length, stepCount)
  c.same(tr.mapping.maps.length, stepCount)

  let orderedTr = new Transform(ordered)
  threw = false
  try { orderedTr.moveRange(3, 6, 0) } catch (e) { threw = true }
  c.same(threw, true)
  c.same(orderedTr.steps.length, 0)
  c.check(orderedTr.doc.eq(ordered))

  // maybeStep exposes the failure directly and also leaves the
  // transform alone.
  let may = new Transform(doc)
  c.check(may.maybeStep(new MoveStep(1, 3, 12)).failed != null)
  c.same(may.steps.length, 0)
  c.check(may.doc.eq(doc))

  // Remapping invalidates a move when the source is deleted, when part
  // of the source is deleted, or when the target is deleted.
  let move = new MoveStep(3, 6, 12)
  c.same(move.map(deletionMap(3, 6)), null)
  c.same(move.map(deletionMap(4, 5)), null)
  c.same(move.map(deletionMap(3, 4)), null)
  c.same(move.map(deletionMap(12, 15)), null)

  // Ordinary insertions outside of the range do remap.
  c.check(move.map(insertionMap(0, "x")) instanceof MoveStep)
  c.check(move.map(insertionMap(13, "x")) instanceof MoveStep)

  // Invalid JSON input is rejected.
  let threwJson = false
  try { MoveStep.fromJSON(schema, {from: 1, to: 2}) } catch (e) { threwJson = true }
  c.same(threwJson, true)
}
