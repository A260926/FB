// Headless UI test: runs the real web/app.js in a minimal DOM shim and talks
// to the real Go service over its stdio transport. It performs actual user
// interactions (select atoms, create a replacement, accept, undo, comment)
// and asserts on the rendered DOM, so "the page can really edit" is checked,
// not just the HTTP API.
//
// Run with: node --test tests/ui.test.mjs

import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, readFile, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const dir = await mkdtemp(join(tmpdir(), "editor-ui-"));
let server = null;
let binary = "";

before(async () => {
  binary = join(dir, "app");
  const build = spawn("go", ["build", "-o", binary, "."], {
    cwd: root,
    stdio: ["ignore", "inherit", "inherit"],
  });
  const code = await new Promise((resolve) => build.on("exit", resolve));
  assert.equal(code, 0, "go build failed");
  server = await startStdio(binary);
});

after(async () => {
  if (server) server.proc.kill("SIGTERM");
  await rm(dir, { recursive: true, force: true });
});

function startStdio(binaryPath) {
  return new Promise((resolve) => {
    const proc = spawn(binaryPath, ["-stdio"], { stdio: ["pipe", "pipe", "pipe"] });
    let buffer = "";
    const pending = [];
    proc.stdout.on("data", (chunk) => {
      buffer += chunk;
      while (true) {
        const nl = buffer.indexOf("\n");
        if (nl < 0) break;
        const line = buffer.slice(0, nl);
        buffer = buffer.slice(nl + 1);
        const waiter = pending.shift();
        if (waiter) waiter(line);
      }
    });
    proc.stderr.on("data", () => {});
    resolve({
      proc,
      send(req) {
        return new Promise((ok) => {
          pending.push(ok);
          proc.stdin.write(JSON.stringify(req) + "\n");
        });
      },
    });
  });
}

// ------------------------------------------------------------------ DOM shim

class ClassList {
  constructor(node) { this.node = node; }
  get set() { return new Set(this.node.className.split(/\s+/).filter(Boolean)); }
  assign(set) { this.node.className = [...set].join(" "); }
  add(...names) { const s = this.set; names.forEach((n) => s.add(n)); this.assign(s); }
  remove(...names) { const s = this.set; names.forEach((n) => s.delete(n)); this.assign(s); }
  contains(name) { return this.set.has(name); }
  toggle(name, force) {
    const s = this.set;
    const on = force === undefined ? !s.has(name) : force;
    if (on) s.add(name); else s.delete(name);
    this.assign(s);
    return on;
  }
}

class Node {
  constructor(tagName) {
    this.tagName = (tagName || "").toUpperCase();
    this.children = [];
    this.parent = null;
    this.attributes = {};
    this.dataset = {};
    this.listeners = {};
    this._text = "";
    this.className = "";
    this.id = "";
    this.hidden = false;
    this.title = "";
    this.type = "";
    this.value = "";
    this.textContentSet = false;
    this.classList = new ClassList(this);
    this.style = {};
  }
  get textContent() {
    if (this.children.length === 0) return this._text;
    return this.children.map((c) => c.textContent).join("");
  }
  set textContent(value) {
    this.children = [];
    this._text = String(value);
  }
  setAttribute(name, value) { this.attributes[name] = String(value); if (name === "id") this.id = String(value); }
  getAttribute(name) { return this.attributes[name] ?? null; }
  appendChild(child) {
    if (child.parent) child.parent.children = child.parent.children.filter((c) => c !== child);
    child.parent = this;
    this.children.push(child);
    return child;
  }
  append(...kids) { kids.forEach((k) => this.appendChild(k)); }
  remove() {
    if (this.parent) this.parent.children = this.parent.children.filter((c) => c !== this);
    this.parent = null;
  }
  reset() {
    this.walk((n) => { if (n.tagName === "INPUT" || n.tagName === "TEXTAREA") n.value = ""; });
  }
  focus() {}
  scrollIntoView() {}
  click() { this.dispatch("click", { target: this }); }
  addEventListener(type, fn) { (this.listeners[type] ||= []).push(fn); }
  walk(fn) { fn(this); this.children.forEach((c) => c.walk(fn)); }
  dispatch(type, event = {}) {
    const ev = {
      type, shiftKey: false, ctrlKey: false, metaKey: false,
      preventDefault() {}, target: event.target || this,
      ...event,
    };
    let node = this;
    while (node) {
      for (const fn of node.listeners[type] || []) fn(ev);
      node = node.parent;
    }
    if (type !== "click" && type !== "submit" && type !== "keydown" && type !== "change") {
      // nothing
    }
  }
  closest(selector) {
    let node = this;
    while (node) {
      if (matches(node, selector)) return node;
      node = node.parent;
    }
    return null;
  }
}

function parseSimple(token) {
  const parts = { tag: null, id: null, classes: [], attrs: [] };
  const attrRe = /\[([^\]=]+)(?:="([^"]*)")?\]/g;
  let m;
  while ((m = attrRe.exec(token))) {
    parts.attrs.push([m[1], m[2] === undefined ? null : m[2]]);
    token = token.replace(m[0], "");
  }
  for (const seg of token.split(/(?=[.#])/).filter(Boolean)) {
    if (seg.startsWith("#")) parts.id = seg.slice(1);
    else if (seg.startsWith(".")) parts.classes.push(seg.slice(1));
    else if (seg) parts.tag = seg.toUpperCase();
  }
  return parts;
}

function matches(node, selector) {
  if (selector.includes(" ")) return false; // handled by query engine
  const p = parseSimple(selector);
  if (!node || node === document.body && p.tag !== "BODY") return false;
  if (p.tag && node.tagName !== p.tag) return false;
  if (p.id && node.id !== p.id) return false;
  const cls = new Set(node.className.split(/\s+/).filter(Boolean));
  if (p.classes.some((c) => !cls.has(c))) return false;
  for (const [name, value] of p.attrs) {
    const actual = name.startsWith("data-")
      ? node.dataset[name.slice(5)]
      : node.getAttribute(name);
    if (value === null ? actual === undefined || actual === null : String(actual) !== value) return false;
  }
  return true;
}

function matchComplex(node, selector) {
  const parts = selector.trim().split(/\s+/).filter(Boolean);
  let current = node;
  for (let i = parts.length - 1; i >= 0; i--) {
    if (!current || !matches(current, parts[i])) return false;
    if (i > 0) {
      let ancestor = current.parent;
      while (ancestor && !matches(ancestor, parts[i - 1])) ancestor = ancestor.parent;
      if (!ancestor) return false;
      current = ancestor;
    }
  }
  return true;
}

function collect(rootNode, selector, all) {
  const out = [];
  rootNode.walk((node) => {
    if (node === rootNode) return;
    if (selector.includes(" ")) {
      if (matchComplex(node, selector)) out.push(node);
    } else if (matches(node, selector)) {
      out.push(node);
    }
  });
  return all ? out : out[0] || null;
}

const document = {
  body: new Node("body"),
  createElement(tag) { return new Node(tag); },
  createTextNode(text) { const n = new Node("#text"); n._text = String(text); return n; },
  querySelector(sel) { return collect(document.body, sel, false); },
  querySelectorAll(sel) { return collect(document.body, sel, true); },
  addEventListener(type, fn) { (document.listeners ||= {}); (document.listeners[type] ||= []).push(fn); },
  listeners: {},
  dispatch(type, event) {
    for (const fn of document.listeners[type] || []) {
      fn({ type, preventDefault() {}, target: document.body, ...event });
    }
  },
};

function el(tag, { id, className, dataset, attrs } = {}) {
  const n = new Node(tag);
  if (id) { n.id = id; n.setAttribute("id", id); }
  if (className) n.className = className;
  if (dataset) Object.assign(n.dataset, dataset);
  if (attrs) for (const [k, v] of Object.entries(attrs)) n.setAttribute(k, v);
  return n;
}

function buildPage() {
  const header = el("header");
  header.appendChild(el("span", { id: "project-id", className: "muted" }));
  const toolbar = el("div");
  toolbar.append(
    el("button", { id: "undo", dataset: { action: "undo" } }),
    el("button", { id: "redo", dataset: { action: "redo" } }),
    el("input", { id: "import-file", attrs: { type: "file" } }),
    el("button", { id: "import-button", dataset: { action: "import" } }),
    el("button", { id: "export-project", dataset: { action: "export-project" } }),
    el("button", { id: "export-final", dataset: { action: "export-final" } }),
  );
  header.appendChild(toolbar);
  document.body.appendChild(header);
  document.body.appendChild(el("div", { id: "error" }));
  document.body.appendChild(el("div", { id: "notice" }));

  const main = el("main");
  const textPane = el("section");
  const tabs = el("nav");
  for (const view of ["original", "final", "review"]) {
    tabs.appendChild(el("button", { className: "tab", dataset: { view }, attrs: { "role": "tab" } }));
  }
  textPane.appendChild(tabs);
  textPane.appendChild(el("p", { id: "selection-hint" }));
  textPane.appendChild(el("div", { id: "text", className: "text" }));
  const selectionInfo = el("div", { id: "selection-info", hidden: true });
  selectionInfo.append(el("span", { id: "selection-label" }), el("button", { id: "clear-selection", dataset: { action: "clear-selection" } }));
  textPane.appendChild(selectionInfo);
  const proposalForm = el("form", { id: "proposal-form", hidden: true });
  proposalForm.append(
    el("input", { id: "proposal-author" }),
    el("input", { id: "proposal-text" }),
    el("button", { dataset: { action: "cancel-proposal" } }),
  );
  textPane.appendChild(proposalForm);
  const commentForm = el("form", { id: "comment-form", hidden: true });
  commentForm.append(
    el("textarea", { id: "comment-text" }),
    el("button", { dataset: { action: "cancel-comment" } }),
  );
  textPane.appendChild(commentForm);
  const selectionActions = el("div", { id: "selection-actions", hidden: true });
  selectionActions.append(
    el("button", { dataset: { action: "start-proposal" } }),
    el("button", { dataset: { action: "start-comment" } }),
  );
  textPane.appendChild(selectionActions);
  main.appendChild(textPane);

  const listPane = el("section");
  listPane.appendChild(el("h2"));
  listPane.appendChild(el("ul", { id: "proposals" }));
  listPane.appendChild(el("h2"));
  listPane.appendChild(el("ul", { id: "comments" }));
  main.appendChild(listPane);
  document.body.appendChild(main);
  document.body.appendChild(el("footer"));
}

function makeFetch(sendStdio) {
  return async function fetchShim(path, options = {}) {
    const method = options.method || "GET";
    let body = null;
    if (options.body !== undefined && options.body !== null) {
      try { body = JSON.parse(options.body); } catch { body = options.body; }
    }
    const reply = await sendStdio({ method, path, body });
    const parsed = JSON.parse(reply);
    return {
      ok: parsed.status >= 200 && parsed.status < 300,
      status: parsed.status,
      async json() {
        if (parsed.body !== null && parsed.body !== undefined) return parsed.body;
        throw new Error("non-JSON response");
      },
      async text() { return parsed.raw || ""; },
    };
  };
}

test("page exports the full project and re-imports it", async () => {
  await freshEditor();
  const r1 = document.querySelectorAll(".proposal-card").find((c) => c.dataset.proposal === "r1");
  clickAction("accept:r1");
  await waitFor(() => pageText() === "Payment is due 45 days.", "accept r1");

  // Export through the page action; capture the Blob it hands to download().
  blobs.length = 0;
  clickAction("export-project");
  await waitFor(() => blobs.length > 0, "project blob created");
  const exportedDoc = JSON.parse(String(blobs[blobs.length - 1].parts[0]));
  assert.ok(exportedDoc.project, "export contains a project");
  assert.equal(exportedDoc.project.proposals.find((p) => p.id === "r1").status, "accepted");
  assert.equal(exportedDoc.project.proposals.find((p) => p.id === "r2").status, "conflicted");
  assert.equal(exportedDoc.project.proposals.find((p) => p.id === "r2").author, "Kai");

  // Wipe the live project and import the exported document through the real
  // page import handler (File-like object with .text()).
  await server.send({
    method: "POST",
    path: "/api/import",
    body: { project: { id: "empty", format: 1, atoms: [{ id: "x", text: "x" }], proposals: [], comments: [] }, history: { entries: [], redo: [] } },
  });
  const rendered = document.querySelector("#text");
  const pageFile = {
    name: "restored.project.json",
    async text() { return JSON.stringify(exportedDoc); },
  };
  // The import button triggers the hidden file input; feed it directly.
  const input = document.querySelector("#import-file");
  input.files = [pageFile];
  input.dispatch("change", { target: input });

  // Assert on the server first: the page's import must have installed the
  // exported document, not merely changed some DOM text.
  await waitFor(
    async () => {
      const reply = JSON.parse(await server.send({ method: "GET", path: "/api/project", body: null }));
      return reply.body.id === "contract-demo";
    },
    "exported project imported",
  );
  assert.equal(pageText(), "Payment is due 45 days.");
  void rendered;

  const cards = document.querySelectorAll(".proposal-card");
  assert.match(cards.find((c) => c.dataset.proposal === "r1").textContent, /已接受/);
  assert.match(cards.find((c) => c.dataset.proposal === "r2").textContent, /冲突/);

  // The page's final text comes from the same project meaning the API exports.
  const apiText = JSON.parse(await server.send({ method: "GET", path: "/api/export?view=final", body: null })).body.text;
  assert.equal(apiText, "Payment is due 45 days.");
  assert.equal(pageText(), apiText);
});

function createWindow(blobs = []) {
  const sandbox = {
    document,
    fetch: makeFetch((req) => server.send(req)),
    console,
    Blob: class Blob {
      constructor(parts, options) { this.parts = parts; this.options = options; blobs.push(this); }
    },
    URL: { createObjectURL: () => "blob:test", revokeObjectURL: () => {} },
    setTimeout: (fn, ms) => { const t = setTimeout(fn, ms); if (t.unref) t.unref(); return t; },
    clearTimeout,
  };
  sandbox.window = sandbox;
  sandbox.globalThis = sandbox;
  const context = vm.createContext(sandbox);
  return { sandbox, context };
}

async function waitFor(check, label, timeout = 4000) {
  const deadline = Date.now() + timeout;
  while (Date.now() < deadline) {
    if (await check()) return;
    await new Promise((r) => { const t = setTimeout(r, 10); if (t.unref) t.unref(); });
  }
  throw new Error(`timeout waiting for ${label}`);
}

function atomButton(atomId) {
  return document.querySelectorAll(".atom").find((n) => n.dataset.atom === atomId && n.dataset.kind === "baseline") || null;
}

function pageText() {
  return document.querySelector("#text").textContent;
}

function findAction(selector, action) {
  return document.querySelectorAll(selector).find((n) => n.dataset.action === action) || null;
}

function clickAction(action) {
  const node = findAction("button", action);
  assert.ok(node, `button ${action} exists`);
  node.click();
}

const blobs = [];

async function loadEditor() {
  buildPage();
  const source = await readFile(join(root, "web", "app.js"), "utf8");
  const { context } = createWindow(blobs);
  vm.runInContext(source, context, { filename: "app.js" });
  await waitFor(() => document.querySelector("#text").children.length > 0, "initial render");
}

const fixture = JSON.parse(await readFile(join(root, "fixtures", "project.json"), "utf8"));

// Each test starts from the fixture project and a freshly mounted page, so
// tests exercise the real UI without depending on earlier test mutations.
async function freshEditor() {
  await server.send({
    method: "POST",
    path: "/api/import",
    body: { project: fixture, history: { entries: [], redo: [] } },
  });
  document.body = new Node("body");
  document.listeners = {};
  blobs.length = 0;
  await loadEditor();
  // Import is asynchronous from the page's perspective; wait until the page
  // has rendered the freshly imported fixture.
  await waitFor(() => pageText() === "Payment is due 30 days.", "fixture rendered");
}

// ------------------------------------------------------------------- tests

test("real page renders the project's three text views", async () => {
  await freshEditor();
  assert.equal(pageText(), "Payment is due 30 days.");
  assert.match(document.querySelector("#project-id").textContent, /contract-demo/);

  const tabs = document.querySelectorAll(".tab");
  const activeTab = tabs.find((t) => t.classList.contains("active"));
  assert.equal(activeTab.dataset.view, "final");

  // Review view visually marks deleted baseline atoms and pending inserts.
  tabs.find((t) => t.dataset.view === "review").click();
  await waitFor(() => pageText().includes("45 "), "switch to review view");
  const deleted = document.querySelectorAll(".atom.deleted");
  assert.equal(deleted.length, 0); // nothing accepted yet, so nothing struck through
  const inserted = document.querySelectorAll(".atom.inserted");
  assert.equal(inserted.length, 2);
  assert.ok(pageText().includes("payable in 60 "));

  tabs.find((t) => t.dataset.view === "final").click();
  await waitFor(() => pageText() === "Payment is due 30 days.", "switch back to final");
});

test("user selects an atom range and creates a real replacement proposal", async () => {
  await freshEditor();
  // Select atom c by clicking it in the body, then open the proposal form.
  atomButton("c").click();
  await waitFor(() => !document.querySelector("#selection-actions").hidden, "selection actions shown");
  clickAction("start-proposal");
  assert.equal(document.querySelector("#proposal-form").hidden, false);

  document.querySelector("#proposal-author").value = "Nia";
  document.querySelector("#proposal-text").value = "45 ";
  document.querySelector("#proposal-form").dispatch("submit");
  await waitFor(
    () => document.querySelector("#proposals").textContent.includes("Nia"),
    "proposal card rendered",
  );

  const cards = document.querySelectorAll(".proposal-card");
  assert.ok(cards.length >= 1);
  const newCard = cards[cards.length - 1];
  assert.match(newCard.textContent, /Nia/);
  assert.match(newCard.textContent, /待决定/);
  assert.match(newCard.textContent, /45 /);
  // The pending proposal must not leak into the final text.
  assert.equal(pageText(), "Payment is due 30 days.");

  clickAction("accept:" + newCard.dataset.proposal);
  await waitFor(() => pageText() === "Payment is due 45 days.", "accept updates final text");
  const acceptedCard = document.querySelectorAll(".proposal-card").find((c) => c.dataset.proposal === newCard.dataset.proposal);
  assert.match(acceptedCard.textContent, /已接受/);
});

test("undo/redo buttons restore the rendered final text and proposal state", async () => {
  await freshEditor();
  atomButton("c").click();
  clickAction("start-proposal");
  document.querySelector("#proposal-author").value = "Nia";
  document.querySelector("#proposal-text").value = "45 ";
  document.querySelector("#proposal-form").dispatch("submit");
  await waitFor(() => document.querySelector("#proposals").textContent.includes("Nia"), "Nia proposal");
  const nia = document.querySelectorAll(".proposal-card").find((c) => c.textContent.includes("Nia"));
  clickAction("accept:" + nia.dataset.proposal);
  await waitFor(() => pageText() === "Payment is due 45 days.", "accepted before undo");

  document.querySelector("#undo").click();
  await waitFor(() => pageText() === "Payment is due 30 days.", "undo restores final text");
  const card = document.querySelectorAll(".proposal-card").find((c) => c.textContent.includes("Nia"));
  assert.match(card.textContent, /待决定/);

  document.querySelector("#redo").click();
  await waitFor(() => pageText() === "Payment is due 45 days.", "redo restores accepted text");
  const redone = document.querySelectorAll(".proposal-card").find((c) => c.textContent.includes("Nia"));
  assert.match(redone.textContent, /已接受/);
});

test("shift-click range creates a comment that survives an accepted deletion", async () => {
  await freshEditor();
  // Select a+1 .. c+1 using Shift+click.
  atomButton("a").click();
  atomButton("c").dispatch("click", { shiftKey: true });
  await waitFor(() => document.querySelector("#selection-label").textContent.includes("c"), "range selected");
  clickAction("start-comment");
  assert.equal(document.querySelector("#comment-form").hidden, false);
  document.querySelector("#comment-text").value = "跨修改范围";
  document.querySelector("#comment-form").dispatch("submit");
  await waitFor(() => document.querySelector("#comments").textContent.includes("跨修改范围"), "comment rendered");

  const commentCards = document.querySelectorAll(".comment-card");
  assert.ok(commentCards.length >= 1);
  assert.match(commentCards[commentCards.length - 1].textContent, /跨修改范围/);

  // Accept the original pending r1; the comment endpoint atom c disappears.
  const r1Card = document.querySelectorAll(".proposal-card").find((c) => c.dataset.proposal === "r1");
  clickAction("accept:r1");
  await waitFor(() => pageText() === "Payment is due 45 days.", "accept r1");
  await waitFor(
    () => document.querySelector("#comments").textContent.includes("跨修改范围"),
    "comment still listed",
  );
  const after = document.querySelectorAll(".comment-card").find((c) => c.textContent.includes("跨修改范围"));
  assert.match(after.className, /comment-card/);
  assert.match(after.textContent, /已附着/);
  assert.match(after.textContent, /承载原子/);

  // r2 is conflicted and shows its original content, intersection and reason.
  const r2Card = document.querySelectorAll(".proposal-card").find((c) => c.dataset.proposal === "r2");
  assert.ok(r2Card, "r2 card exists");
  assert.match(r2Card.textContent, /冲突/);
  const conflictBox = r2Card.children.find((c) => c.className === "conflict-box");
  assert.ok(conflictBox, "conflict box rendered");
  assert.match(conflictBox.textContent, /相交范围/);
  assert.match(conflictBox.textContent, /冲突原因/);
  assert.match(conflictBox.textContent, /r1/);
  assert.match(conflictBox.textContent, /payable in 60/);
  // No accept/reject controls on a conflicted proposal.
  assert.equal(findAction(".proposal-card button", "accept:r2"), null);
  assert.equal(findAction(".proposal-card button", "reject:r2"), null);
});

test("keyboard drives proposal focus and decisions", async () => {
  await freshEditor();
  // ArrowDown focuses r1; pressing A accepts it and the final text updates.
  assert.equal(pageText(), "Payment is due 30 days.");
  document.dispatch("keydown", { key: "ArrowDown" });
  let focused = document.querySelectorAll(".proposal-card").find((c) => c.classList.contains("focused"));
  assert.equal(focused.dataset.proposal, "r1", "keyboard focus moved to r1");
  document.dispatch("keydown", { key: "a" });
  await waitFor(() => pageText() === "Payment is due 45 days.", "keyboard accept");

  // ArrowDown focuses the now-conflicted r2; pressing R must surface the 409
  // and leave the project unchanged.
  document.dispatch("keydown", { key: "ArrowDown" });
  focused = document.querySelectorAll(".proposal-card").find((c) => c.classList.contains("focused"));
  assert.equal(focused.dataset.proposal, "r2");
  const before = pageText();
  document.dispatch("keydown", { key: "r" });
  await waitFor(() => document.querySelector("#error").hidden === false, "409 surfaced");
  assert.match(document.querySelector("#error").textContent, /already decided|已决定|409/);
  assert.equal(pageText(), before);
});
