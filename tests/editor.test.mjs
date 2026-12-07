// Node integration tests for the revision editor service.
//
// Run with: node --test tests/editor.test.mjs
// The suite builds and starts the real Go binary and drives the same HTTP API
// the browser uses. Coverage: overlapping decisions, comment anchor deletion
// (attach / orphan), undo/redo of complete operations, and export/reload.

import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const dir = await mkdtemp(join(tmpdir(), "editor-test-"));
let child = null;
let base = "";
let stdio = null; // { proc, reply } fallback transport for sandboxes without TCP

function startServer(binary) {
  return new Promise((resolve, reject) => {
    const proc = spawn(binary, [], { env: { ...process.env, APP_ADDR: "127.0.0.1:0" } });
    let text = "";
    let settled = false;
    const timer = setTimeout(() => {
      if (!settled) reject(new Error(`startup timeout; output=${text}`));
      settled = true;
    }, 15000);
    proc.stdout.on("data", (chunk) => {
      text += chunk;
      const m = text.match(/APP_URL=(http:\/\/[^\s]+)/);
      if (m && !settled) {
        settled = true;
        clearTimeout(timer);
        resolve({ proc, url: m[1] });
        proc.removeAllListeners("exit");
        proc.on("exit", () => {});
      }
    });
    proc.stderr.on("data", (chunk) => { text += chunk; });
    proc.on("exit", (code) => {
      if (!settled) {
        clearTimeout(timer);
        reject(new Error(`server exited (${code}); output=${text}`));
        settled = true;
      }
    });
  });
}

// startStdio starts the same binary in its line-delimited JSON transport.
// It is used only when the environment forbids binding a local TCP port.
function startStdio(binary) {
  return new Promise((resolve, reject) => {
    const proc = spawn(binary, ["-stdio"], { stdio: ["pipe", "pipe", "pipe"] });
    const pending = [];
    let buffer = "";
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
    proc.on("exit", (code) => {
      // Fail any waiting caller.
      while (pending.length) pending.shift()(null);
      if (code !== 0 && code !== null) reject(new Error(`stdio server exited ${code}`));
    });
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

async function request(method, path, body) {
  if (stdio) {
    const reply = await stdio.send({
      method,
      path,
      body: body === undefined ? null : body,
    });
    if (reply === null) throw new Error("stdio transport closed");
    const parsed = JSON.parse(reply);
    return { status: parsed.status, body: parsed.body, text: parsed.raw || "" };
  }
  const init = { method, headers: { "content-type": "application/json" } };
  if (body !== undefined) init.body = JSON.stringify(body);
  const res = await fetch(base + path, init);
  const text = await res.text();
  let parsed = null;
  try { parsed = JSON.parse(text); } catch { parsed = null; }
  return { status: res.status, body: parsed, text };
}

async function ok(method, path, body) {
  const r = await request(method, path, body);
  assert.equal(r.status, 200, `${method} ${path}: ${r.status} ${r.text}`);
  return r.body;
}

function proposal(snapshot, id) {
  return snapshot.proposals.find((p) => p.id === id);
}

function comment(view, id) {
  return view.comments.find((c) => c.id === id);
}

before(async () => {
  const binary = join(dir, "app");
  const build = spawn("go", ["build", "-o", binary, "."], {
    cwd: root,
    stdio: ["ignore", "inherit", "inherit"],
  });
  const code = await new Promise((resolve) => build.on("exit", resolve));
  assert.equal(code, 0, "go build failed");
  try {
    const started = await startServer(binary);
    child = started.proc;
    base = started.url;
  } catch (err) {
    // Sandboxes that forbid binding local TCP ports use the service's stdio
    // transport instead. The handler, state and API are identical.
    if (!/operation not permitted|exited/.test(String(err && err.message))) throw err;
    stdio = await startStdio(binary);
    child = stdio.proc;
  }
});

after(async () => {
  if (child) {
    child.kill("SIGTERM");
    await new Promise((resolve) => {
      const t = setTimeout(resolve, 2000);
      child.on("exit", () => { clearTimeout(t); resolve(); });
    });
  }
  await rm(dir, { recursive: true, force: true });
});

test("views are derived from one project meaning", async () => {
  const snap = await ok("GET", "/api/project");
  assert.equal(snap.views.original.text, "Payment is due 30 days.");
  assert.equal(snap.views.final.text, "Payment is due 30 days.");
  assert.ok(snap.views.review.text.includes("45 "));
  assert.ok(snap.views.review.text.includes("payable in 60 "));
  assert.equal(snap.views.review.pieces.length, 6);
});

test("overlapping decisions: accepting r1 conflicts r2 without auto-deciding", async () => {
  await ok("POST", "/api/revisions/r1/accept", {});
  const exported = await ok("GET", "/api/export?view=final");
  assert.equal(exported.text, "Payment is due 45 days.");

  const snap = await ok("GET", "/api/project");
  assert.equal(proposal(snap, "r1").status, "accepted");
  assert.equal(proposal(snap, "r2").status, "conflicted");
  assert.deepEqual(proposal(snap, "r2").conflict.atoms, ["c"]);
  assert.deepEqual(proposal(snap, "r2").conflict.with, ["r1"]);
  assert.ok(proposal(snap, "r2").conflict.reason.length > 0);
  // The conflicted proposal keeps its own author and text.
  assert.equal(proposal(snap, "r2").author, "Kai");
  assert.deepEqual(proposal(snap, "r2").insert.map((a) => a.text), ["payable in 60 "]);

  // A decided or conflicted proposal cannot be decided again: 409, unchanged.
  const before = JSON.stringify(snap.views);
  assert.equal((await request("POST", "/api/revisions/r1/accept", {})).status, 409);
  assert.equal((await request("POST", "/api/revisions/r2/accept", {})).status, 409);
  assert.equal((await request("POST", "/api/revisions/r2/reject", {})).status, 409);
  const afterSnap = await ok("GET", "/api/project");
  assert.equal(JSON.stringify(afterSnap.views), before);
  assert.equal(proposal(afterSnap, "r2").status, "conflicted");
});

test("comment anchors survive deletion of one endpoint atom but not the whole range", async () => {
  // Reset to the fixture so this test is independent of earlier ones.
  await ok("POST", "/api/import", await importedFixture());

  // Comment on c only (a range that will fully disappear when r1 is accepted).
  const onlyC = await ok("POST", "/api/comments", {
    text: "仅注释 c",
    start: { atom: "c", side: "before" },
    end: { atom: "c", side: "after" },
  });
  assert.ok(onlyC.created);

  // Comment that straddles the replaced range (a+1 .. c+1).
  const straddling = await ok("POST", "/api/comments", {
    text: "跨修改范围",
    start: { atom: "a", side: "after" },
    end: { atom: "c", side: "after" },
  });
  assert.ok(straddling.created);
  const onlyCId = onlyC.created;
  const straddlingId = straddling.created;

  await ok("POST", "/api/revisions/r1/accept", {});
  const view = await ok("GET", "/api/export?view=final&full=1");
  assert.equal(view.text, "Payment is due 45 days.");

  const straddler = comment(view, straddlingId);
  assert.equal(straddler.status, "attached");
  assert.deepEqual(straddler.original.start, { atom: "a", side: "after" });
  assert.deepEqual(straddler.original.end, { atom: "c", side: "after" });
  // Endpoint atom c was really deleted; its endpoint falls in c's original
  // gap and keeps its right bias, expressed against the next survivor d.
  assert.deepEqual(straddler.end, { atom: "d", side: "before" });
  assert.deepEqual(straddler.atoms, ["b", "e"]);

  // The comment whose whole range lost its text becomes orphan with the
  // original reference; it is not moved to a neighbouring sentence.
  const orphan = comment(view, onlyCId);
  assert.equal(orphan.status, "orphan");
  assert.deepEqual(orphan.original, {
    start: { atom: "c", side: "before" },
    end: { atom: "c", side: "after" },
  });
  assert.deepEqual(orphan.atoms, []);
  assert.ok(orphan.reason && orphan.reason.length > 0);
});

test("undo and redo restore conflicts, anchors and decisions as whole operations", async () => {
  const accepted = await ok("GET", "/api/project");
  const depth = accepted.history.undo;
  assert.ok(depth >= 1);

  // Switching views must not consume history.
  await ok("GET", "/api/export?view=original");
  await ok("GET", "/api/export?view=review");
  await ok("GET", "/api/export?view=final");
  const afterSwitching = await ok("GET", "/api/project");
  assert.equal(afterSwitching.history.undo, depth);

  const undone = await ok("POST", "/api/undo", {});
  assert.equal(undone.views.final.text, "Payment is due 30 days.");
  assert.equal(proposal(undone, "r1").status, "pending");
  assert.equal(proposal(undone, "r2").status, "pending");
  assert.equal(proposal(undone, "r2").conflict, undefined);
  const anchor = comment(undone.views.final, "n1");
  assert.equal(anchor.status, "attached");
  assert.deepEqual(anchor.start, { atom: "c", side: "before" });
  assert.deepEqual(anchor.end, { atom: "d", side: "after" });

  const redone = await ok("POST", "/api/redo", {});
  assert.equal(redone.views.final.text, "Payment is due 45 days.");
  assert.equal(proposal(redone, "r2").status, "conflicted");
  assert.deepEqual(proposal(redone, "r2").conflict.atoms, ["c"]);
  assert.equal(comment(redone.views.final, "n1").status, "attached");
});

test("export then import preserves atoms, statuses, authors, comments and conflicts", async () => {
  // Return to a known state: reject r2 while it is still pending, then accept
  // r1, leaving a fresh conflict.
  await ok("POST", "/api/import", await importedFixture());
  const straddle = await ok("POST", "/api/comments", {
    text: "跨修改",
    start: { atom: "a", side: "after" },
    end: { atom: "c", side: "after" },
  });
  await ok("POST", "/api/revisions/r2/reject", {});
  await ok("POST", "/api/revisions/r1/accept", {});

  const beforeSnapshot = await ok("GET", "/api/project");
  const document = await ok("GET", "/api/export?format=document");
  assert.ok(document.project.atoms.length === 4);
  assert.equal(document.project.comments.length, 2);
  for (const p of document.project.proposals) {
    assert.ok(p.author, `proposal ${p.id} lost its author`);
  }

  // Import into the same service; the imported document must fully replace
  // the project and reproduce the exact same derived meaning.
  const reloaded = await ok("POST", "/api/import", document);
  for (const view of ["original", "final", "review"]) {
    assert.equal(reloaded.views[view].text, beforeSnapshot.views[view].text, view);
  }
  assert.equal(proposal(reloaded, "r1").status, "accepted");
  assert.equal(proposal(reloaded, "r2").status, "rejected");
  assert.deepEqual(proposal(reloaded, "r1").insert, document.project.proposals[0].insert);
  assert.deepEqual(
    reloaded.comments.map((c) => [c.id, c.start, c.end]),
    document.project.comments.map((c) => [c.id, c.start, c.end]),
  );
  assert.equal(reloaded.views.final.text, "Payment is due 45 days.");
  assert.equal(comment(reloaded.views.final, straddle.created).status, "attached");

  // Conflicted state also round trips: accept r2? It is rejected, so build a
  // conflict in the other order and export/import it.
  await ok("POST", "/api/import", await importedFixture());
  await ok("POST", "/api/revisions/r2/accept", {});
  const conflicted = await ok("GET", "/api/project");
  assert.equal(proposal(conflicted, "r1").status, "conflicted");
  const conflictDoc = await ok("GET", "/api/export?format=document");
  await ok("POST", "/api/import", conflictDoc);
  const again = await ok("GET", "/api/project");
  assert.equal(proposal(again, "r1").status, "conflicted");
  assert.deepEqual(proposal(again, "r1").conflict.atoms, ["c"]);
  assert.deepEqual(proposal(again, "r1").conflict.with, ["r2"]);
  assert.equal(proposal(again, "r2").status, "accepted");
});

test("invalid imports name the exact field and never half-load", async () => {
  const baseline = await importedFixture();
  const snapshotBefore = await ok("GET", "/api/project");

  const duplicate = JSON.parse(JSON.stringify(baseline.project));
  duplicate.atoms.push({ id: "a", text: "dup" });
  let r = await request("POST", "/api/import", duplicate);
  assert.equal(r.status, 400);
  assert.match(r.body.error, /duplicate id at atoms\[4\]\.id/);

  const dangling = JSON.parse(JSON.stringify(baseline.project));
  dangling.comments[0].end.atom = "missing";
  r = await request("POST", "/api/import", dangling);
  assert.equal(r.status, 400);
  assert.match(r.body.error, /dangling atom at comments\[0\]\.end\.atom/);

  const overlap = JSON.parse(JSON.stringify(baseline.project));
  overlap.proposals[0].status = "accepted";
  overlap.proposals[1].status = "accepted";
  overlap.proposals[1].conflict = undefined;
  r = await request("POST", "/api/import", overlap);
  assert.equal(r.status, 400);
  assert.match(r.body.error, /overlapping accepted decisions at proposals\[0\]\.delete and proposals\[1\]\.delete/);

  const after = await ok("GET", "/api/project");
  assert.equal(after.views.final.text, snapshotBefore.views.final.text);
  assert.equal(after.views.review.text, snapshotBefore.views.review.text);
  assert.equal(after.history.undo, snapshotBefore.history.undo);
});

test("served page is the interactive editor wired to the API", async () => {
  const page = await request("GET", "/");
  assert.equal(page.status, 200);
  for (const marker of ['id="text"', 'data-view="original"', 'data-view="final"', 'data-view="review"', "/app.js"]) {
    assert.ok(page.text.includes(marker), `page missing ${marker}`);
  }
  const script = await request("GET", "/app.js");
  assert.equal(script.status, 200);
  // The page must call the editing API, not only display a fixture dump.
  for (const endpoint of ["/api/revisions", "/api/revisions/", "/api/comments", "/api/undo", "/api/redo", "/api/import", "/api/export"]) {
    assert.ok(script.text.includes(endpoint), `app.js missing ${endpoint}`);
  }
  const css = await request("GET", "/style.css");
  assert.equal(css.status, 200);
  assert.ok(css.text.includes(".atom.deleted") && css.text.includes(".atom.inserted"), "both review marks must be styled");
});

async function importedFixture() {
  const fixturePath = join(root, "fixtures", "project.json");
  const { readFile } = await import("node:fs/promises");
  const bare = JSON.parse(await readFile(fixturePath, "utf8"));
  // The export-document shape is what the browser's importer sends.
  return { project: bare, history: { entries: [], redo: [] } };
}
