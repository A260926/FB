import type {EditorState, Transaction} from "prosemirror-state"
import type {EditorView} from "prosemirror-view"
import type {Plugin} from "prosemirror-state"

import {
  ReviewBatch,
  ReviewCandidate,
  ReviewBus,
  ReviewStartOptions,
  reviewKey,
  getReviewBus,
  reviewStartCommand,
  setReviewCandidateChecked,
  cancelReviewBatch,
  confirmReviewBatch
} from "./review"

/// The minimal surface the panel needs from an editor. An `EditorView`
/// can be adapted with [`mountReviewPanel`]; tests and non-DOM drivers
/// can implement this directly around an `EditorState`.
export interface ReviewPanelHost {
  getState(): EditorState
  dispatch(tr: Transaction): void
  subscribe(listener: () => void): () => void
}

/// Build a [`ReviewPanelHost`] backed by a real ProseMirror
/// `EditorView`. Subscription is driven by the review plugin's update
/// bus, so pass the same plugin instance that is installed in the
/// view's plugins.
export function editorViewReviewHost(view: EditorView, plugin?: Plugin): ReviewPanelHost {
  let bus: ReviewBus | null = plugin ? getReviewBus(plugin) : null
  return {
    getState: () => view.state,
    dispatch: tr => view.dispatch(tr),
    subscribe(listener) {
      return bus ? bus.subscribe(listener) : () => {}
    }
  }
}

function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className?: string,
  text?: string
): HTMLElementTagNameMap[K] {
  let node = document.createElement(tag)
  if (className) node.className = className
  if (text != null) node.textContent = text
  return node
}

function shortId(id: string) {
  let parts = id.split("-")
  return parts[parts.length - 1] || id
}

/// A dependency-free minimal review panel. It renders the frozen
/// candidate batch (candidate text, current positions, checkbox state
/// and per-candidate conflict reasons), lets the user start a batch
/// from a small query form, toggle candidates, cancel the batch and
/// confirm the checked ones.
///
/// All actions carry the active batch's id; the core API ignores
/// actions for stale batches, so a panel left over from a previous
/// batch can never drive the new one.
export class ReviewPanel {
  readonly root: HTMLElement
  private readonly host: ReviewPanelHost
  private readonly unsubscribe: () => void

  private readonly searchInput: HTMLInputElement
  private readonly replaceInput: HTMLInputElement
  private readonly caseInput: HTMLInputElement
  private readonly regexpInput: HTMLInputElement
  private readonly wholeWordInput: HTMLInputElement
  private readonly startButton: HTMLButtonElement
  private readonly metaLine: HTMLDivElement
  private readonly list: HTMLUListElement
  private readonly confirmButton: HTMLButtonElement
  private readonly cancelButton: HTMLButtonElement
  private readonly messageLine: HTMLDivElement

  private message = ""
  private messageKind: "info" | "error" | "success" = "info"

  constructor(container: HTMLElement, host: ReviewPanelHost) {
    this.host = host
    this.root = el("div", "pm-review-panel")
    this.root.setAttribute("aria-label", "审阅替换面板")

    let form = el("form", "pm-review-form")
    form.addEventListener("submit", this.handleStart)

    this.searchInput = el("input", "pm-review-search") as HTMLInputElement
    this.searchInput.type = "text"
    this.searchInput.placeholder = "查找内容（支持正则）"
    this.searchInput.setAttribute("aria-label", "查找内容")
    this.searchInput.autocomplete = "off"

    this.replaceInput = el("input", "pm-review-replace") as HTMLInputElement
    this.replaceInput.type = "text"
    this.replaceInput.placeholder = "替换为（$1 等捕获组）"
    this.replaceInput.setAttribute("aria-label", "替换内容")
    this.replaceInput.autocomplete = "off"

    this.caseInput = el("input", "pm-review-option-check pm-review-case-check") as HTMLInputElement
    this.caseInput.type = "checkbox"
    this.caseInput.setAttribute("aria-label", "区分大小写")
    let caseLabel = el("label", "pm-review-option", "区分大小写")
    caseLabel.prepend(this.caseInput)

    this.regexpInput = el("input", "pm-review-option-check pm-review-regexp-check") as HTMLInputElement
    this.regexpInput.type = "checkbox"
    this.regexpInput.setAttribute("aria-label", "正则表达式")
    let regexpLabel = el("label", "pm-review-option", "正则")
    regexpLabel.prepend(this.regexpInput)

    this.wholeWordInput = el("input", "pm-review-option-check pm-review-whole-word") as HTMLInputElement
    this.wholeWordInput.type = "checkbox"
    this.wholeWordInput.setAttribute("aria-label", "整词匹配")
    let wholeWordLabel = el("label", "pm-review-option", "整词")
    wholeWordLabel.prepend(this.wholeWordInput)

    this.startButton = el("button", "pm-review-start", "开始审阅") as HTMLButtonElement
    this.startButton.type = "submit"

    let options = el("div", "pm-review-options")
    options.append(caseLabel, regexpLabel, wholeWordLabel)
    form.append(this.searchInput, this.replaceInput, options, this.startButton)

    this.metaLine = el("div", "pm-review-meta")
    this.list = el("ul", "pm-review-candidates")
    this.list.addEventListener("change", this.handleListChange)

    let actions = el("div", "pm-review-actions")
    this.confirmButton = el("button", "pm-review-confirm", "确认替换勾选项") as HTMLButtonElement
    this.confirmButton.type = "button"
    this.confirmButton.addEventListener("click", this.handleConfirm)
    this.cancelButton = el("button", "pm-review-cancel", "取消审阅") as HTMLButtonElement
    this.cancelButton.type = "button"
    this.cancelButton.addEventListener("click", this.handleCancel)
    actions.append(this.confirmButton, this.cancelButton)

    this.messageLine = el("div", "pm-review-message")
    this.messageLine.setAttribute("role", "status")

    this.root.append(form, this.metaLine, this.list, actions, this.messageLine)
    container.appendChild(this.root)

    this.unsubscribe = host.subscribe(() => this.render())
    this.render()
  }

  /// Remove the panel DOM and stop listening to host updates.
  destroy() {
    this.unsubscribe()
    this.root.remove()
  }

  private setMessage(text: string, kind: "info" | "error" | "success" = "info") {
    this.message = text
    this.messageKind = kind
    this.renderMessage()
  }

  private handleStart = (event: Event) => {
    event.preventDefault()
    let search = this.searchInput.value
    if (!search) {
      this.setMessage("请先输入要查找的内容，再开始审阅", "error")
      return
    }
    let options: ReviewStartOptions = {
      search,
      replace: this.replaceInput.value,
      caseSensitive: this.caseInput.checked,
      regexp: this.regexpInput.checked,
      wholeWord: this.wholeWordInput.checked
    }
    let state = this.host.getState()
    let ok = reviewStartCommand(options)(state, tr => this.host.dispatch(tr))
    if (!ok) {
      this.setMessage("查询无效：正则表达式语法错误或查找内容为空", "error")
      return
    }
    this.setMessage("已固定本次查询与范围，并为每个命中分配了候选身份", "success")
  }

  private handleListChange = (event: Event) => {
    let target = event.target as HTMLInputElement
    if (!target || target.type !== "checkbox") return
    let candidateId = target.dataset.candidateId
    if (!candidateId) return
    let state = this.host.getState()
    let batch = reviewKey.getState(state)
    if (!batch) return
    let outcome = setReviewCandidateChecked(
      state, batch.id, candidateId, target.checked, tr => this.host.dispatch(tr)
    )
    if (outcome.stale) {
      this.setMessage("该勾选属于已经关闭的旧批次，操作已忽略", "error")
      this.render()
    }
  }

  private handleConfirm = () => {
    let state = this.host.getState()
    let batch = reviewKey.getState(state)
    if (!batch) {
      this.setMessage("当前没有进行中的审阅批次，请先开始审阅", "info")
      return
    }
    let result = confirmReviewBatch(state, batch.id, tr => this.host.dispatch(tr))
    if (result.stale) {
      this.setMessage("批次身份已过期，确认未作用于新批次", "error")
      this.render()
      return
    }
    if (!result.ok) {
      let details = (result.blocked ?? []).map(candidate =>
        `#${candidate.index + 1}（${candidate.matchText || "空匹配"}）：` +
        candidate.conflicts.map(conflict => conflict.message).join("；")
      ).join("\n")
      this.setMessage(
        `仍有 ${result.blocked!.length} 个勾选项存在冲突，本次确认完全没有修改正文，也没有消耗批次。\n${details}`,
        "error"
      )
      this.render()
      return
    }
    this.setMessage(`已确认替换 ${result.replaced} 个勾选项，批次已关闭`, "success")
  }

  private handleCancel = () => {
    let state = this.host.getState()
    let batch = reviewKey.getState(state)
    if (!batch) {
      this.setMessage("当前没有进行中的审阅批次", "info")
      return
    }
    let outcome = cancelReviewBatch(state, batch.id, tr => this.host.dispatch(tr))
    if (outcome.stale) {
      this.setMessage("该取消动作属于旧批次，已忽略", "error")
    } else {
      this.setMessage("已取消审阅，本批候选状态已移除", "info")
    }
    this.render()
  }

  private render() {
    let state = this.host.getState()
    let batch = reviewKey.getState(state) ?? null
    this.renderMeta(batch)
    this.renderList(batch)
    this.renderActions(batch)
    this.renderMessage()
  }

  private renderMeta(batch: ReviewBatch | null) {
    if (!batch) {
      this.metaLine.textContent = "暂无审阅批次 — 在上方填写查询并开始审阅"
      this.metaLine.className = "pm-review-meta pm-review-meta-idle"
      return
    }
    let checkedCount = batch.candidates.filter(candidate => candidate.checked).length
    let conflictCount = batch.candidates.filter(candidate => candidate.conflicts.length > 0).length
    let flags = [
      batch.query.regexp ? "正则" : "文本",
      batch.query.wholeWord ? "整词" : null,
      batch.query.caseSensitive ? "区分大小写" : "忽略大小写"
    ].filter(Boolean).join(" · ")
    this.metaLine.textContent =
      `批次 ${shortId(batch.id)} · ${flags} · 范围 ${batch.range.from}–${batch.range.to}` +
      ` · 候选 ${batch.candidates.length} 项 · 已勾选 ${checkedCount}` +
      (conflictCount ? ` · 冲突 ${conflictCount} 项` : "")
    this.metaLine.className = "pm-review-meta" + (conflictCount ? " has-conflicts" : "")
    this.metaLine.title = batch.id
  }

  private renderList(batch: ReviewBatch | null) {
    // Rebuild rows; all state comes from the batch, so a re-render
    // after a transaction never swaps in a different batch's candidates.
    this.list.textContent = ""
    if (!batch) return
    for (let candidate of batch.candidates) {
      this.list.appendChild(this.renderCandidate(batch, candidate))
    }
    if (batch.candidates.length === 0) {
      let empty = el("li", "pm-review-empty", "固定范围内没有命中")
      this.list.appendChild(empty)
    }
  }

  private renderCandidate(batch: ReviewBatch, candidate: ReviewCandidate): HTMLLIElement {
    let hasConflict = candidate.conflicts.length > 0
    let li = el("li", "pm-review-candidate" + (hasConflict ? " pm-review-candidate-conflict" : " pm-review-candidate-ok"))
    li.dataset.candidateId = candidate.id
    li.dataset.batchId = batch.id

    let label = el("label", "pm-review-candidate-row")

    let checkbox = el("input", "pm-review-candidate-check") as HTMLInputElement
    checkbox.type = "checkbox"
    checkbox.checked = candidate.checked
    checkbox.dataset.candidateId = candidate.id
    checkbox.setAttribute("aria-label", `勾选候选 ${candidate.index + 1}`)

    let index = el("span", "pm-review-candidate-index", `#${candidate.index + 1}`)
    let text = el("code", "pm-review-candidate-text", candidate.matchText === "" ? "（空匹配）" : candidate.matchText)
    let position = el("span", "pm-review-candidate-position", `${candidate.from}–${candidate.to}`)
    position.title = `初始位置 ${candidate.initialFrom}–${candidate.initialTo}`

    let status = el("span", "pm-review-candidate-status")
    if (hasConflict) {
      status.className = "pm-review-candidate-reasons"
      status.textContent = "⚠ " + candidate.conflicts.map(conflict => conflict.message).join("；")
    } else {
      status.className = "pm-review-candidate-valid"
      status.textContent = "✓ 仍与原查询一致"
    }

    label.append(checkbox, index, text, position)
    li.append(label, status)
    return li
  }

  private renderActions(batch: ReviewBatch | null) {
    this.confirmButton.disabled = !batch
    this.cancelButton.disabled = !batch
  }

  private renderMessage() {
    this.messageLine.textContent = this.message
    this.messageLine.className = `pm-review-message pm-review-message-${this.messageKind}`
  }
}

/// Create a [`ReviewPanel`] inside `container` wired to a real
/// `EditorView`. `plugin` should be the `reviewReplace()` plugin
/// instance installed in the view (used for update subscriptions).
export function mountReviewPanel(container: HTMLElement, view: EditorView, plugin?: Plugin): ReviewPanel {
  return new ReviewPanel(container, editorViewReviewHost(view, plugin))
}
