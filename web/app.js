// Browser editor for the contract revision review project.
//
// All project meaning, validation and history live in the Go service. The
// page only renders the views returned by GET /api/project and sends user
// operations to the API. Switching views is local: it never touches history.

const STATUS_LABELS = {
  pending: "待决定",
  accepted: "已接受",
  rejected: "已拒绝",
  conflicted: "冲突",
};

const state = {
  snapshot: null,
  view: "final",
  selection: [],
  anchor: null,
  focus: -1,
  highlight: [],
};

const $ = (sel) => document.querySelector(sel);

class ApiError extends Error {
  constructor(message, status) {
    super(message);
    this.status = status;
  }
}

async function api(path, options = {}) {
  const init = { ...options, headers: { "content-type": "application/json", ...(options.headers || {}) } };
  const res = await fetch(path, init);
  let body = null;
  try {
    body = await res.json();
  } catch {
    body = null;
  }
  if (!res.ok) {
    throw new ApiError((body && body.error) || `请求失败（HTTP ${res.status}）`, res.status);
  }
  return body;
}

function showError(message) {
  const el = $("#error");
  el.textContent = message;
  el.hidden = false;
}

function clearError() {
  $("#error").hidden = true;
}

function showNotice(message) {
  const el = $("#notice");
  el.textContent = message;
  el.hidden = false;
  clearTimeout(showNotice.timer);
  showNotice.timer = setTimeout(() => { el.hidden = true; }, 3500);
}

function project() {
  return state.snapshot;
}

function currentView() {
  return state.snapshot.views[state.view];
}

function proposalById(id) {
  return project().proposals.find((p) => p.id === id) || null;
}

function setSnapshot(snapshot, { notice } = {}) {
  state.snapshot = snapshot;
  if (notice) showNotice(notice);
  // Keep selection only for baseline atoms that still exist.
  const baseIds = new Set(snapshot.atoms.map((a) => a.id));
  state.selection = state.selection.filter((id) => baseIds.has(id));
  if (state.focus >= snapshot.proposals.length) {
    state.focus = snapshot.proposals.length - 1;
  }
  render();
}

function baselineAtoms() {
  return project().atoms;
}

function selectionInfo() {
  const atoms = baselineAtoms();
  const selected = atoms.filter((a) => state.selection.includes(a.id));
  if (selected.length === 0) return null;
  return {
    atoms: selected,
    first: selected[0],
    last: selected[selected.length - 1],
    text: selected.map((a) => a.text).join(""),
  };
}

function updateToolbar() {
  const h = state.snapshot.history;
  $("#undo").disabled = !h.canUndo;
  $("#redo").disabled = !h.canRedo;
  $("#undo").title = `撤销（Ctrl+Z）· 可撤销 ${h.undo} 步`;
  $("#redo").title = `重做（Ctrl+Shift+Z）· 可重做 ${h.redo} 步`;
}

// ---------------------------------------------------------------- rendering

function makeAtomButton(piece, view) {
  const btn = document.createElement("button");
  btn.type = "button";
  btn.className = "atom";
  btn.dataset.atom = piece.atom;
  btn.dataset.kind = piece.kind;
  btn.title = `${piece.atom}${piece.proposalId ? "（" + piece.proposalId + "）" : ""}`;
  if (state.selection.includes(piece.atom)) btn.classList.add("selected");
  if (state.highlight.includes(piece.atom)) btn.classList.add("cursor");

  const textSpan = document.createElement("span");
  textSpan.textContent = piece.text;
  btn.appendChild(textSpan);

  if (view === "review") {
    if (piece.kind === "baseline" && piece.deleted) btn.classList.add("deleted");
    if (piece.kind === "insert") btn.classList.add("inserted");
    const badges = [];
    if (piece.kind === "insert") {
      badges.push(`${piece.proposalId} · ${piece.author}`);
    }
    for (const mark of piece.marks || []) {
      badges.push(`${mark.proposalId} · ${mark.author} · ${STATUS_LABELS[mark.status] || mark.status}`);
    }
    for (const label of badges) {
      const badge = document.createElement("mark-badge");
      badge.textContent = label;
      badge.title = label;
      btn.appendChild(badge);
    }
  }
  if (piece.kind === "insert" && view === "final") {
    btn.title = `插入自 ${piece.proposalId}（${piece.author}）`;
  }
  return btn;
}

function renderText() {
  const view = currentView();
  const container = $("#text");
  container.textContent = "";
  container.dataset.view = state.view;

  const pieces = view.pieces;
  const commentStarts = new Map(); // atom id -> [comments]
  const commentEnds = new Map();
  for (const c of view.comments) {
    if (c.status !== "attached") continue;
    if (c.start && c.start.atom) {
      // Anchors are rendered on the atom named by the resolved endpoint.
      const list = commentStarts.get(c.start.atom) || [];
      list.push(c);
      commentStarts.set(c.start.atom, list);
    }
    if (c.end && c.end.atom) {
      const list = commentEnds.get(c.end.atom) || [];
      list.push(c);
      commentEnds.set(c.end.atom, list);
    }
  }

  const markedAtoms = new Set();
  for (const c of view.comments) {
    if (c.status !== "attached") continue;
    for (const atomId of c.atoms || []) markedAtoms.add(atomId);
  }

  for (const piece of pieces) {
    for (const c of commentStarts.get(piece.atom) || []) {
      if (c.start.side === "before") {
        const anchor = document.createElement("span");
        anchor.className = "comment-anchor";
        anchor.title = `批注 ${c.id} 起点`;
        container.appendChild(anchor);
      }
    }
    const btn = makeAtomButton(piece, state.view);
    if (markedAtoms.has(piece.atom)) btn.classList.add("comment-mark");
    container.appendChild(btn);
    for (const c of commentStarts.get(piece.atom) || []) {
      if (c.start.side === "after") {
        const anchor = document.createElement("span");
        anchor.className = "comment-anchor";
        anchor.title = `批注 ${c.id} 起点`;
        container.appendChild(anchor);
      }
    }
    for (const c of commentEnds.get(piece.atom) || []) {
      if (c.end.side === "before") {
        const anchor = document.createElement("span");
        anchor.className = "comment-anchor";
        anchor.title = `批注 ${c.id} 终点`;
        container.appendChild(anchor);
      }
    }
    for (const c of commentEnds.get(piece.atom) || []) {
      if (c.end.side === "after") {
        const anchor = document.createElement("span");
        anchor.className = "comment-anchor";
        anchor.title = `批注 ${c.id} 终点`;
        container.appendChild(anchor);
      }
    }
  }
  if (pieces.length === 0) {
    const empty = document.createElement("span");
    empty.className = "muted";
    empty.textContent = "（该视图当前没有正文）";
    container.appendChild(empty);
  }
}

function renderSelection() {
  const info = selectionInfo();
  const box = $("#selection-info");
  const actions = $("#selection-actions");
  box.hidden = !info;
  actions.hidden = !info || $("#proposal-form").hidden === false || $("#comment-form").hidden === false;
  if (info) {
    $("#selection-label").textContent =
      `已选原子：${info.atoms.map((a) => a.id).join("、")} — “${info.text}”`;
  }
}

function renderProposals() {
  const list = $("#proposals");
  list.textContent = "";
  const proposals = project().proposals;
  if (proposals.length === 0) {
    const li = document.createElement("li");
    li.className = "muted";
    li.textContent = "还没有提案。选择正文中的原子范围即可提出替换。";
    list.appendChild(li);
    return;
  }
  proposals.forEach((p, index) => {
    const li = document.createElement("li");
    li.className = `proposal-card status-${p.status}`;
    li.dataset.proposal = p.id;
    if (index === state.focus) li.classList.add("focused");

    const row = document.createElement("div");
    row.className = "row";
    const id = document.createElement("span");
    id.className = "id";
    id.textContent = p.id;
    const author = document.createElement("span");
    author.className = "author";
    author.textContent = p.author;
    const pill = document.createElement("span");
    pill.className = `status-pill status-${p.status}`;
    pill.textContent = STATUS_LABELS[p.status] || p.status;
    row.append(id, author, pill);
    li.appendChild(row);

    const change = document.createElement("div");
    change.className = "change-line";
    const deletedText = p.delete
      .map((atomId) => project().atoms.find((a) => a.id === atomId))
      .filter(Boolean)
      .map((a) => a.text)
      .join("");
    const insertedText = p.insert.map((a) => a.text).join("");
    if (deletedText) {
      const del = document.createElement("span");
      del.className = "del";
      del.textContent = deletedText;
      change.appendChild(del);
    }
    if (insertedText) {
      if (deletedText) change.appendChild(document.createTextNode(" → "));
      const ins = document.createElement("span");
      ins.className = "ins";
      ins.textContent = insertedText;
      change.appendChild(ins);
    }
    if (!deletedText && !insertedText) {
      change.textContent = "（空修改）";
    }
    li.appendChild(change);

    const afterAtom = project().atoms.find((a) => a.id === p.after);
    if (afterAtom) {
      const meta = document.createElement("div");
      meta.className = "muted";
      meta.style.marginTop = "5px";
      meta.textContent = `删除 ${p.delete.length} 个原子；插入位置：原子 ${p.after} 之后`;
      li.appendChild(meta);
    }

    if (p.status === "conflicted" && p.conflict) {
      const box = document.createElement("div");
      box.className = "conflict-box";
      const lines = [
        `冲突原因：${p.conflict.reason}`,
        `相交范围：${p.conflict.atoms.join("、")}（原提案内容：删除 “${deletedText}”${insertedText ? ` → 插入 “${insertedText}”` : ""}）`,
        `与已接受提案相交：${p.conflict.with.join("、")}`,
      ];
      for (const line of lines) {
        const div = document.createElement("div");
        div.textContent = line;
        box.appendChild(div);
      }
      li.appendChild(box);
    }

    const actions = document.createElement("div");
    actions.className = "card-actions";
    if (p.status === "pending") {
      const accept = document.createElement("button");
      accept.dataset.action = `accept:${p.id}`;
      accept.textContent = "接受 (A)";
      const reject = document.createElement("button");
      reject.dataset.action = `reject:${p.id}`;
      reject.textContent = "拒绝 (R)";
      actions.append(accept, reject);
    } else {
      const frozen = document.createElement("span");
      frozen.className = "muted";
      frozen.textContent = p.status === "conflicted"
        ? "该提案已失效：原提案保留供重新提出修改，但不能再接受或拒绝。"
        : "该提案已有决定，不能再次决定。";
      actions.append(frozen);
    }
    const locate = document.createElement("button");
    locate.dataset.action = `locate:${p.id}`;
    locate.textContent = "定位正文";
    actions.appendChild(locate);
    li.appendChild(actions);

    li.addEventListener("click", (event) => {
      if (event.target.closest("button")) return;
      state.focus = index;
      state.highlight = proposalAtoms(p);
      render();
      scrollToAtom();
    });
    list.appendChild(li);
  });
}

function proposalAtoms(p) {
  const inserted = p.insert.map((a) => a.id);
  return [...p.delete, ...inserted];
}

function renderComments() {
  const list = $("#comments");
  list.textContent = "";
  const view = currentView();
  const comments = view.comments;
  if (comments.length === 0) {
    const li = document.createElement("li");
    li.className = "muted";
    li.textContent = "该视图没有批注。";
    list.appendChild(li);
    return;
  }
  for (const c of comments) {
    const li = document.createElement("li");
    li.className = `comment-card ${c.status === "orphan" ? "orphan" : ""}`;
    const head = document.createElement("div");
    head.className = "head";
    const id = document.createElement("span");
    id.className = "id";
    id.textContent = c.id;
    const statusText = document.createElement("span");
    statusText.className = "status-pill " + (c.status === "orphan" ? "status-conflicted" : "status-pending");
    statusText.textContent = c.status === "orphan" ? "orphan（原文引用）" : "已附着";
    const ref = document.createElement("span");
    ref.className = "ref";
    ref.textContent = anchorLabel(c);
    head.append(id, statusText, ref);
    li.appendChild(head);

    const body = document.createElement("div");
    body.className = "body";
    body.textContent = c.text;
    li.appendChild(body);

    const anchorLine = document.createElement("div");
    anchorLine.className = "anchor-line";
    if (c.status === "orphan") {
      anchorLine.textContent =
        `原引用：${c.original.start.atom}/${c.original.start.side} → ${c.original.end.atom}/${c.original.end.side}；${c.reason || ""}`;
    } else {
      anchorLine.textContent =
        `${c.start.atom}/${c.start.side} → ${c.end.atom}/${c.end.side}` +
        (c.atoms && c.atoms.length ? `；承载原子：${c.atoms.join("、")}` : "");
    }
    li.appendChild(anchorLine);

    const actions = document.createElement("div");
    actions.className = "card-actions";
    const del = document.createElement("button");
    del.dataset.action = `delete-comment:${c.id}`;
    del.textContent = "删除批注";
    actions.appendChild(del);
    li.appendChild(actions);

    li.addEventListener("click", (event) => {
      if (event.target.closest("button")) return;
      if (c.status === "attached") {
        state.highlight = c.atoms ? [...c.atoms] : [];
        render();
        scrollToAtom();
      }
    });
    list.appendChild(li);
  }
}

function anchorLabel(c) {
  const pick = c.status === "attached" ? c : { start: c.original.start, end: c.original.end };
  return `${pick.start.atom}/${pick.start.side}…${pick.end.atom}/${pick.end.side}`;
}

function scrollToAtom() {
  const target = document.querySelector("#text .atom.cursor");
  if (target) target.scrollIntoView({ block: "center", behavior: "smooth" });
}

function renderViewTabs() {
  document.querySelectorAll(".tab").forEach((tab) => {
    tab.classList.toggle("active", tab.dataset.view === state.view);
    tab.setAttribute("aria-selected", tab.dataset.view === state.view ? "true" : "false");
  });
}

function render() {
  if (!state.snapshot) return;
  $("#project-id").textContent = `${project().id} · ${project().proposals.length} 提案 · ${state.snapshot.comments.length} 批注`;
  updateToolbar();
  renderViewTabs();
  renderText();
  renderSelection();
  renderProposals();
  renderComments();
}

// ---------------------------------------------------------------- selection

function atomOrder() {
  return project().atoms.map((a) => a.id);
}

function selectAtom(atomId, { extend = false } = {}) {
  if (!project().atoms.some((a) => a.id === atomId)) return;
  if (!extend || !state.anchor) {
    state.anchor = atomId;
    state.selection = [atomId];
  } else {
    const order = atomOrder();
    const anchorIdx = order.indexOf(state.anchor);
    const idx = order.indexOf(atomId);
    if (anchorIdx >= 0 && idx >= 0) {
      const lo = Math.min(anchorIdx, idx);
      const hi = Math.max(anchorIdx, idx);
      state.selection = order.slice(lo, hi + 1);
    }
  }
  state.highlight = [...state.selection];
  hideForms();
  render();
}

function clearSelection() {
  state.selection = [];
  state.anchor = null;
  state.highlight = [];
  hideForms();
  render();
}

function hideForms() {
  $("#proposal-form").hidden = true;
  $("#comment-form").hidden = true;
  $("#proposal-form").reset();
  $("#comment-form").reset();
}

// ---------------------------------------------------------------- operations

async function post(path, body) {
  clearError();
  return api(path, { method: "POST", body: JSON.stringify(body ?? {}) });
}

async function decide(id, decision) {
  try {
    const snapshot = await post(`/api/revisions/${encodeURIComponent(id)}/${decision}`, {});
    state.highlight = [];
    setSnapshot(snapshot, { notice: decision === "accept" ? `已接受提案 ${id}` : `已拒绝提案 ${id}` });
  } catch (err) {
    showError(`${err.message}` + (err.status === 409 ? "（项目未发生任何变化）" : ""));
  }
}

async function undo() {
  try {
    const snapshot = await post("/api/undo", {});
    state.highlight = [];
    setSnapshot(snapshot, { notice: "已撤销上一步操作" });
  } catch (err) {
    showError(err.message);
  }
}

async function redo() {
  try {
    const snapshot = await post("/api/redo", {});
    state.highlight = [];
    setSnapshot(snapshot, { notice: "已重做" });
  } catch (err) {
    showError(err.message);
  }
}

async function deleteComment(id) {
  try {
    const snapshot = await api(`/api/comments/${encodeURIComponent(id)}`, { method: "DELETE" });
    setSnapshot(snapshot, { notice: `已删除批注 ${id}` });
  } catch (err) {
    showError(err.message);
  }
}

async function submitProposal(event) {
  event.preventDefault();
  const info = selectionInfo();
  if (!info) {
    showError("请先在正文中选择原子范围");
    return;
  }
  const author = $("#proposal-author").value.trim();
  const text = $("#proposal-text").value;
  if (!author || !text) {
    showError("作者和新文本均为必填");
    return;
  }
  try {
    const body = {
      author,
      delete: info.atoms.map((a) => a.id),
      insert: [{ text }],
    };
    const snapshot = await post("/api/revisions", body);
    state.selection = [];
    state.anchor = null;
    state.highlight = [];
    hideForms();
    setSnapshot(snapshot, { notice: `已创建提案 ${snapshot.created}` });
    state.focus = snapshot.proposals.findIndex((p) => p.id === snapshot.created);
    render();
  } catch (err) {
    showError(err.message);
  }
}

async function submitComment(event) {
  event.preventDefault();
  const info = selectionInfo();
  if (!info) {
    showError("请先在正文中选择原子范围");
    return;
  }
  const text = $("#comment-text").value.trim();
  if (!text) {
    showError("批注内容不能为空");
    return;
  }
  try {
    const snapshot = await post("/api/comments", {
      text,
      start: { atom: info.first.id, side: "before" },
      end: { atom: info.last.id, side: "after" },
    });
    state.selection = [];
    state.anchor = null;
    hideForms();
    setSnapshot(snapshot, { notice: `已添加批注 ${snapshot.created}` });
  } catch (err) {
    showError(err.message);
  }
}

// ---------------------------------------------------------------- import/export

function download(filename, data, type) {
  const blob = new Blob([data], { type });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

async function importFile(file) {
  clearError();
  let parsed;
  try {
    parsed = JSON.parse(await file.text());
  } catch (err) {
    showError(`导入失败：JSON 语法错误 — ${err.message}`);
    return;
  }
  try {
    const snapshot = await api("/api/import", { method: "POST", body: JSON.stringify(parsed) });
    state.selection = [];
    state.anchor = null;
    state.highlight = [];
    state.focus = -1;
    hideForms();
    setSnapshot(snapshot, { notice: `已导入项目 ${snapshot.id}` });
  } catch (err) {
    // Keep the current project and show where the import failed.
    showError(`导入失败，项目未改变：${err.message}`);
  }
}
async function exportProject() {
  clearError();
  try {
    const doc = await api("/api/export?format=document");
    download(`${project().id}.project.json`, JSON.stringify(doc, null, 2), "application/json");
    showNotice("已导出完整项目（含原子身份、状态、批注、冲突与历史）");
  } catch (err) {
    showError(err.message);
  }
}

async function exportFinal() {
  clearError();
  try {
    const out = await api("/api/export?view=final");
    download(`${project().id}.final.txt`, out.text, "text/plain;charset=utf-8");
    showNotice("已导出最终文本");
  } catch (err) {
    showError(err.message);
  }
}

// ---------------------------------------------------------------- keyboard

function moveFocus(delta) {
  const proposals = project().proposals;
  if (proposals.length === 0) return;
  let next = state.focus + delta;
  if (state.focus < 0) next = delta > 0 ? 0 : proposals.length - 1;
  next = Math.max(0, Math.min(proposals.length - 1, next));
  state.focus = next;
  const p = proposals[next];
  state.highlight = proposalAtoms(p);
  render();
  const card = document.querySelector(`[data-proposal="${p.id}"]`);
  if (card) card.scrollIntoView({ block: "nearest" });
  scrollToAtom();
}

function focusedProposal() {
  if (state.focus < 0) return null;
  return project().proposals[state.focus] || null;
}

function onKeydown(event) {
  const target = event.target;
  if (target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.isContentEditable)) {
    if (event.key === "Escape") {
      hideForms();
      render();
    }
    return;
  }
  const key = event.key;
  if ((event.ctrlKey || event.metaKey) && key.toLowerCase() === "z") {
    event.preventDefault();
    if (event.shiftKey) redo();
    else undo();
    return;
  }
  if ((event.ctrlKey || event.metaKey) && key.toLowerCase() === "y") {
    event.preventDefault();
    redo();
    return;
  }
  const p = focusedProposal();
  if (key === "ArrowDown") {
    event.preventDefault();
    moveFocus(1);
    return;
  }
  if (key === "ArrowUp") {
    event.preventDefault();
    moveFocus(-1);
    return;
  }
  if (key === "Enter" && p) {
    event.preventDefault();
    state.highlight = proposalAtoms(p);
    render();
    scrollToAtom();
    return;
  }
  if ((key === "a" || key === "A") && p) {
    event.preventDefault();
    decide(p.id, "accept");
    return;
  }
  if ((key === "r" || key === "R") && p) {
    event.preventDefault();
    decide(p.id, "reject");
    return;
  }
  if (key === "Escape") {
    clearSelection();
  }
}

// ---------------------------------------------------------------- wiring

function wire() {
  document.querySelectorAll(".tab").forEach((tab) => {
    tab.addEventListener("click", () => {
      state.view = tab.dataset.view;
      state.highlight = [];
      render();
    });
  });

  $("#text").addEventListener("click", (event) => {
    const btn = event.target.closest(".atom");
    if (!btn) return;
    if (btn.dataset.kind !== "baseline") {
      showNotice("提案插入的原子由提案本身决定；请选择基线原子范围。");
      return;
    }
    selectAtom(btn.dataset.atom, { extend: event.shiftKey });
  });

  document.body.addEventListener("click", (event) => {
    const el = event.target.closest("[data-action]");
    if (!el) return;
    const action = el.dataset.action;
    if (action === "undo") undo();
    if (action === "redo") redo();
    if (action === "import") $("#import-file").click();
    if (action === "export-project") exportProject();
    if (action === "export-final") exportFinal();
    if (action === "clear-selection") clearSelection();
    if (action === "cancel-proposal" || action === "cancel-comment") {
      hideForms();
      render();
    }
    if (action === "start-proposal") {
      $("#comment-form").hidden = true;
      $("#proposal-form").hidden = false;
      renderSelection();
      $("#proposal-author").focus();
    }
    if (action === "start-comment") {
      $("#proposal-form").hidden = true;
      $("#comment-form").hidden = false;
      renderSelection();
      $("#comment-text").focus();
    }
    if (action.startsWith("accept:")) decide(action.slice(7), "accept");
    if (action.startsWith("reject:")) decide(action.slice(7), "reject");
    if (action.startsWith("locate:")) {
      const p = proposalById(action.slice(7));
      if (!p) return;
      state.focus = project().proposals.indexOf(p);
      state.highlight = proposalAtoms(p);
      render();
      scrollToAtom();
    }
    if (action.startsWith("delete-comment:")) deleteComment(action.slice(15));
  });

  $("#proposal-form").addEventListener("submit", submitProposal);
  $("#comment-form").addEventListener("submit", submitComment);
  $("#import-file").addEventListener("change", async (event) => {
    const file = (event.target.files || [])[0];
    event.target.value = "";
    if (file) await importFile(file);
  });
  document.addEventListener("keydown", onKeydown);
}

async function boot() {
  wire();
  try {
    const snapshot = await api("/api/project");
    setSnapshot(snapshot);
  } catch (err) {
    showError(`无法载入项目：${err.message}`);
  }
}

boot();
