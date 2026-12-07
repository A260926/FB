// Interactive example for the asynchronous cut controller.
//
// mountExample builds the real desk through the mountDesk passed in by the
// runner (the fixed observer injects its instrumented production mountDesk),
// together with a pending clipboard-write list and approve/reject buttons that
// settle the Promise returned by the write function. runExample follows the
// fixed scenario/checkpoint protocol: it never clicks the three action
// buttons itself and never settles the write.

const EXAMPLE_STYLE = `
.async-cut-example{font:16px system-ui,sans-serif}
.async-cut-actions button{font-size:16px;padding:.35em .9em;margin-right:.5em}
.async-cut-pending{margin:.6em 0;padding-left:1.4em}
.async-cut-pending li{margin:.2em 0;font-family:ui-monospace,Menlo,monospace;font-size:13px}
.async-cut-pending li[data-state=fulfilled]{color:#1a7f37}
.async-cut-pending li[data-state=rejected]{color:#cf222e}
.async-cut-result{display:block;min-height:1.4em;margin:.4em 0;font-family:ui-monospace,Menlo,monospace;font-size:13px;white-space:pre-wrap}
.async-cut-hint{color:#57606a;font-size:13px}
`;

function setResult(output, value) {
  output.textContent = typeof value === "string" ? value : JSON.stringify(value);
}

export async function mountExample(root, { mountDesk, html } = {}) {
  if (typeof mountDesk !== "function") {
    throw new TypeError("mountExample requires the real mountDesk function");
  }
  if (!root) throw new TypeError("mountExample requires a root element");

  if (!root.querySelector("style[data-async-cut-example]")) {
    const style = document.createElement("style");
    style.dataset.asyncCutExample = "";
    style.textContent = EXAMPLE_STYLE;
    root.appendChild(style);
  }

  const panel = document.createElement("section");
  panel.className = "async-cut-example";
  panel.innerHTML = `
    <div class="async-cut-actions">
      <button type="button" data-example-action="cut">异步剪切（待定写入）</button>
      <button type="button" data-example-action="approve" disabled>批准写入</button>
      <button type="button" data-example-action="reject" disabled>拒绝写入</button>
    </div>
    <output class="async-cut-result" data-example-result></output>
    <ol class="async-cut-pending" data-example-pending></ol>
    <p class="async-cut-hint">触发剪切后写入处于待定：可在编辑器中移动选区、继续编辑或撤销/重做；批准后仅在资格仍有效时删除原范围，拒绝则原样传播写入错误且不改正文。</p>
    <div data-example-desk-host></div>
  `;
  root.appendChild(panel);

  const cutButton = panel.querySelector('[data-example-action="cut"]');
  const approveButton = panel.querySelector('[data-example-action="approve"]');
  const rejectButton = panel.querySelector('[data-example-action="reject"]');
  const resultOutput = panel.querySelector("[data-example-result]");
  const pendingList = panel.querySelector("[data-example-pending]");
  const deskHost = panel.querySelector("[data-example-desk-host]");

  let pendingWrite = null;

  // The controlled clipboard writer: the returned Promise is settled only by
  // the approve/reject buttons (or by the fixed observer clicking them).
  const write = (payload) =>
    new Promise((resolve, reject) => {
      const item = { payload, resolve, reject, state: "pending" };
      pendingWrite = item;

      const entry = document.createElement("li");
      entry.dataset.state = "pending";
      const plain = String(payload?.["text/plain"] ?? "");
      entry.textContent = "pending write [" + (payload?.["text/html"] ? "text/html+text/plain" : "?") + "] " + JSON.stringify(plain.slice(0, 60));
      pendingList.appendChild(entry);
      item.entry = entry;

      approveButton.disabled = false;
      rejectButton.disabled = false;
    });

  const desk = await mountDesk(deskHost, { html, write });

  const settleButtons = () => {
    approveButton.disabled = true;
    rejectButton.disabled = true;
  };

  cutButton.addEventListener("click", () => {
    // Goes through the single shared controller on the desk. The fixed
    // observer replaces desk.cut with its recording facade before this point.
    Promise.resolve(desk.cut()).then(
      (result) => setResult(resultOutput, result),
      (error) => setResult(resultOutput, { name: error?.name, message: error?.message ?? String(error) })
    );
  });

  approveButton.addEventListener("click", () => {
    const pending = pendingWrite;
    if (!pending) return;
    pendingWrite = null;
    pending.state = "fulfilled";
    pending.entry.dataset.state = "fulfilled";
    pending.entry.textContent += "  → fulfilled";
    settleButtons();
    pending.resolve();
  });

  rejectButton.addEventListener("click", () => {
    const pending = pendingWrite;
    if (!pending) return;
    pendingWrite = null;
    pending.state = "rejected";
    pending.entry.dataset.state = "rejected";
    pending.entry.textContent += "  → rejected (ExampleDenied)";
    settleButtons();
    pending.reject(new Error("ExampleDenied"));
  });

  return { desk, panel };
}

export async function runExample({ check, mounted, scenario, checkpoint } = {}) {
  if (!mounted?.desk) throw new Error("runExample requires the mounted example desk");
  if (typeof checkpoint !== "function") throw new Error("runExample requires checkpoint");
  const desk = mounted.desk;
  const editor = desk.editor;
  const kind = scenario.kind;
  const [a, b] = scenario.range;
  const deletedLength = b - a;

  // The observer has already loaded the scenario body and selected
  // scenario.range before calling runExample.
  const originalText = editor.getDocument().toString();

  await checkpoint("start");

  if (kind === "copied") {
    // Move the caret to the start and insert the edit prefix: the body changes
    // while the write is pending, so approval must report copied/edited.
    editor.setSelectedRange([0, 0]);
    editor.insertString(scenario.editPrefix);
  } else {
    // cut / rejected: move only the current model selection to the waiting
    // range; the original trigger range stays recorded by the controller.
    editor.setSelectedRange(scenario.waitingRange);
  }

  await checkpoint("pending");
  await checkpoint("settled");

  // Independent assertions from the real production state after the fixed
  // observer has driven and awaited the actual button settlement.
  check(desk.cutter.state(), "idle", "runExample: controller returns to idle");

  const finalText = editor.getDocument().toString();
  const finalSelection = Array.from(editor.getSelectedRange());

  if (kind === "cut") {
    const expectedText = originalText.slice(0, a) + originalText.slice(b);
    check(finalText, expectedText, "runExample: original range removed");
    check(
      finalSelection,
      scenario.waitingRange.map((position) => position - deletedLength),
      "runExample: waiting selection mapped through deletion"
    );
  } else if (kind === "copied") {
    check(finalText, scenario.editPrefix + originalText, "runExample: edited body preserved (copy only)");
  } else if (kind === "rejected") {
    check(finalText, originalText, "runExample: rejected write leaves body untouched");
    check(finalSelection, scenario.waitingRange, "runExample: selection untouched after rejection");
  }
}

export default mountExample;
