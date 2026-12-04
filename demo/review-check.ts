/**
 * npm run demo:review-check
 *
 * Offline, no-network interaction check for the review-replace panel.
 * It boots a real jsdom document, mounts the actual `ReviewPanel`
 * (the same class exported from prosemirror-search) around real
 * ProseMirror EditorState transactions, and drives the DOM events a
 * user would: fill the start form and submit, tick candidates, let a
 * collaborator transaction create a conflict, observe the conflict
 * reason, try to confirm while a conflict is checked (must dispatch
 * nothing), untick the conflicted row, and confirm the rest.
 *
 * Exits non-zero if any assertion fails.
 */
import {JSDOM} from "jsdom"
import {doc, p} from "prosemirror-test-builder"
import {EditorState, Transaction} from "prosemirror-state"

const dom = new JSDOM("<!doctype html><html><body><div id=mount></div></body></html>", {
  url: "https://demo.review-check.invalid/"
})
const {window} = dom
// The panel only touches `document`; define the globals defensively
// because modern Node exposes some of these as read-only getters.
for (let [name, value] of [
  ["document", window.document],
  ["window", window],
  ["HTMLElement", window.HTMLElement],
  ["Node", window.Node]
] as const) {
  Object.defineProperty(globalThis, name, {value, configurable: true, writable: true})
}

// Import the built package only after the DOM globals exist.
const search = await import("prosemirror-search")
const {ReviewPanel, reviewReplace, getReviewBatch, reviewKey} = search

let checks = 0
let failures = 0
function check(condition: boolean, label: string) {
  checks++
  if (condition) {
    console.log(`  ✅ ${label}`)
  } else {
    failures++
    console.error(`  ❌ ${label}`)
  }
}
function eq(actual: unknown, expected: unknown, label: string) {
  check(Object.is(actual, expected), `${label}（实际 ${JSON.stringify(actual)}，期望 ${JSON.stringify(expected)}）`)
}

interface Host {
  getState(): EditorState
  dispatch(tr: Transaction): void
  subscribe(listener: () => void): () => void
  dispatchCount: number
}

function makeHost(initial: EditorState): Host {
  let state = initial
  let listeners = new Set<() => void>()
  return {
    getState: () => state,
    dispatchCount: 0,
    dispatch(tr: Transaction) {
      this.dispatchCount++
      state = state.apply(tr)
      for (let listener of [...listeners]) listener()
    },
    subscribe(listener: () => void) {
      listeners.add(listener)
      return () => { listeners.delete(listener) }
    }
  }
}

function q<T extends Element>(root: ParentNode, selector: string): T {
  let node = root.querySelector<T>(selector)
  if (!node) throw new Error(`missing element: ${selector}`)
  return node
}

function submitForm(root: HTMLElement) {
  q<HTMLFormElement>(root, ".pm-review-form").dispatchEvent(
    new window.Event("submit", {bubbles: true, cancelable: true})
  )
}

function setInput(root: HTMLElement, selector: string, value: string) {
  let input = q<HTMLInputElement>(root, selector)
  input.value = value
}

function rowCheckboxes(root: HTMLElement) {
  return Array.from(root.querySelectorAll<HTMLLIElement>(".pm-review-candidate"))
}

console.log("\n=== 场景 1：cat cat 协作审阅主流程（真实面板 DOM 事件）===")
{
  let mount = window.document.getElementById("mount")!
  mount.innerHTML = ""
  let host = makeHost(EditorState.create({
    doc: doc(p("cat cat")),
    plugins: [
      search.search({initialQuery: new search.SearchQuery({search: "cat"})}),
      reviewReplace()
    ]
  }))
  let panel = new ReviewPanel(mount, host)
  let root = panel.root

  console.log("— 1. 填写查询表单并点击“开始审阅”（提交表单事件）")
  setInput(root, ".pm-review-search", "cat")
  setInput(root, ".pm-review-replace", "DOG")
  submitForm(root)

  let batch = getReviewBatch(host.getState())
  check(!!batch, "开批后插件状态中存在审阅批次")
  eq(batch?.candidates.length, 2, "面板固定了当时的 2 个命中")
  eq(rowCheckboxes(root).length, 2, "面板渲染出 2 个候选行")
  eq(root.querySelectorAll<HTMLInputElement>(".pm-review-candidate-check:checked").length, 2,
    "两个候选默认勾选")
  let rowIds = rowCheckboxes(root).map(li => li.dataset.candidateId)
  check(rowIds.every(id => typeof id === "string" && id.startsWith(batch!.id + "#c")),
    "面板行的 data-candidate-id 都关联本批次身份")
  eq(new Set(rowIds).size, 2, "候选拥有稳定且互不相同的身份")
  let startDispatches = host.dispatchCount
  eq(startDispatches, 1, "开批只派发了 1 个 start 事务")

  console.log("— 2. 协作方在文档最前面插入新的 cat（addToHistory: false）")
  host.dispatch(host.getState().tr.insertText("cat ", 1).setMeta("addToHistory", false))
  let afterCollab = getReviewBatch(host.getState())!
  eq(afterCollab.candidates.length, 2, "新出现的第 3 个 cat 没有进入批次")
  eq(afterCollab.candidates.map(c => c.id).join("|"), rowIds.join("|"),
    "原来两项的稳定身份保持不变")
  eq(host.getState().doc.textBetween(0, host.getState().doc.content.size), "cat cat cat",
    "文档现在包含协作插入的 cat")
  eq(rowCheckboxes(root).map(li => li.dataset.candidateId).join("|"), rowIds.join("|"),
    "面板仍显示原来的两批候选，没有换成新命中")

  console.log("— 3. 协作方把原第二项改成 dog（候选内部改写）")
  let second = afterCollab.candidates[1]
  host.dispatch(host.getState().tr.delete(second.from, second.to).insertText("dog", second.from))
  let conflictBatch = getReviewBatch(host.getState())!
  eq(conflictBatch.candidates[1].latched, true, "第二项被永久标记为内部冲突")
  let rows = rowCheckboxes(root)
  check(rows[1].className.includes("pm-review-candidate-conflict"), "第二行出现冲突样式")
  let reason = q<HTMLElement>(rows[1], ".pm-review-candidate-reasons").textContent || ""
  check(reason.includes("永久") && reason.includes("改写"), `面板显示冲突原因：${reason.trim()}`)
  eq(host.getState().doc.textBetween(0, host.getState().doc.content.size), "cat cat dog",
    "冲突编辑已落在文档中")

  console.log("— 4. 冲突项仍勾选时点击确认：必须完全不改正文、不消耗批次")
  q<HTMLButtonElement>(root, ".pm-review-confirm").click()
  eq(host.dispatchCount, startDispatches + 2, "被拦截的确认没有派发事务（只有两次协作事务计数）")
  let message = q<HTMLDivElement>(root, ".pm-review-message")
  check(message.className.includes("pm-review-message-error"), "面板显示错误提示样式")
  check((message.textContent || "").includes("冲突"), `提示包含冲突说明：${(message.textContent || "").split("\n")[0]}`)
  eq(host.getState().doc.textBetween(0, host.getState().doc.content.size), "cat cat dog",
    "确认被拦截后正文保持不变")
  check(!!getReviewBatch(host.getState()), "批次仍然存在，未被消耗")
  eq(rowCheckboxes(root).length, 2, "候选列表仍在")

  console.log("— 5. 取消勾选冲突的第二项（真实 change 事件），再确认其余项")
  let freshRows = rowCheckboxes(root)
  let secondCheckbox = q<HTMLInputElement>(freshRows[1], ".pm-review-candidate-check")
  secondCheckbox.checked = false
  secondCheckbox.dispatchEvent(new window.Event("change", {bubbles: true}))
  eq(getReviewBatch(host.getState())!.candidates[1].checked, false, "批次中第二项已取消勾选")

  q<HTMLButtonElement>(root, ".pm-review-confirm").click()
  eq(host.dispatchCount, startDispatches + 4, "勾选切换 + 确认各派发一次（协作 2 次 + 开批 1 次 + 勾选 1 次 + 确认 1 次）")
  let finalText = host.getState().doc.textBetween(0, host.getState().doc.content.size)
  eq(finalText, "cat DOG dog", "只替换了第一项；协作插入的 cat 与手动改成 dog 的第二项均保留")
  check(!!q<HTMLDivElement>(root, ".pm-review-message").className.includes("pm-review-message-success"),
    "面板显示成功提示")
  eq(rowCheckboxes(root).length, 0, "确认关闭后候选列表清空")
  check(getReviewBatch(host.getState()) === null, "审阅批次状态已移除")
  panel.destroy()
  check(mount.querySelector(".pm-review-panel") === null, "面板销毁并移除 DOM")
}

console.log("\n=== 场景 2：wholeWord 相邻插字导致整词冲突，取消冲突项后提交 ===")
{
  let mount = window.document.getElementById("mount")!
  mount.innerHTML = ""
  let host = makeHost(EditorState.create({doc: doc(p("cat cat")), plugins: [reviewReplace()]}))
  let panel = new ReviewPanel(mount, host)
  let root = panel.root

  setInput(root, ".pm-review-search", "cat")
  setInput(root, ".pm-review-replace", "DOG")
  ;(q<HTMLInputElement>(root, ".pm-review-whole-word")).checked = true
  submitForm(root)
  eq(rowCheckboxes(root).length, 2, "整词开批得到 2 个候选")

  // 在第一个候选右端点旁边插入 s：cat -> cats，整词条件失效。
  host.dispatch(host.getState().tr.insertText("s", 4))
  let rows = rowCheckboxes(root)
  let reason = q<HTMLElement>(rows[0], ".pm-review-candidate-reasons").textContent || ""
  check(reason.includes("整词"), `第一行显示整词冲突原因：${reason.trim()}`)
  check(rows[1].className.includes("pm-review-candidate-ok"), "第二行仍然有效")

  let cb = q<HTMLInputElement>(rowCheckboxes(root)[0], ".pm-review-candidate-check")
  cb.checked = false
  cb.dispatchEvent(new window.Event("change", {bubbles: true}))
  q<HTMLButtonElement>(root, ".pm-review-confirm").click()
  eq(host.getState().doc.textBetween(0, host.getState().doc.content.size), "cats DOG",
    "冲突的第一项跳过，第二项替换成功")
  panel.destroy()
}

console.log("\n=== 场景 3：批次身份隔离（旧批次延迟动作无效）===")
{
  let state = EditorState.create({doc: doc(p("cat cat")), plugins: [reviewReplace()]})
  let host = makeHost(state)
  let first = search.reviewStartCommand({search: "cat"})(host.getState(), tr => host.dispatch(tr))
  check(first, "第一批开批命令成功")
  let firstId = reviewKey.getState(host.getState())!.id
  search.reviewStartCommand({search: "dog"})(host.getState(), tr => host.dispatch(tr))
  let secondId = reviewKey.getState(host.getState())!.id
  check(firstId !== secondId, "两批拥有独立身份")

  let before = host.dispatchCount
  let staleToggle = search.toggleReviewCandidateCommand(firstId, `${firstId}#c0`, false)(
    host.getState(), tr => host.dispatch(tr)
  )
  let staleConfirm = search.confirmReviewBatch(host.getState(), firstId, tr => host.dispatch(tr))
  let staleCancel = search.cancelReviewBatch(host.getState(), firstId, tr => host.dispatch(tr))
  check(staleToggle === false, "旧批次的延迟勾选被命令拒绝")
  check(staleConfirm.stale === true && staleConfirm.dispatched === false, "旧批次的延迟确认被识别为过期且不派发")
  check(staleCancel.ok === false && staleCancel.stale === true, "旧批次的延迟取消不影响新批次")
  eq(host.dispatchCount, before, "所有旧面板动作均未派发事务")
  eq(reviewKey.getState(host.getState())!.id, secondId, "当前活动批次仍是新批次")
}

console.log(`\n=== 检查结果：${checks} 项断言，${failures} 项失败 ===`)
dom.window.close()
process.exit(failures ? 1 : 0)
