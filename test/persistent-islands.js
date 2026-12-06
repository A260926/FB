// Regression tests for explicit persistent islands:
//  - stable-id configuration preserves the old island node and its whole subtree
//    (identity, event listeners, input/editable state, focus/selection) while the
//    island is relocated across wrapper layers in both morph styles
//  - nested islands move only the outermost island once
//  - malformed target forests (duplicate declaration, parent-into-child inversion,
//    independent islands merged into nesting) are validated against the whole target
//    tree and rejected atomically, leaving the old DOM untouched
//  - lifecycle callbacks never report an island relocation as added/removed and the
//    callback ordering outside the islands stays deterministic
describe("Persistent islands", function () {
  setup();

  const PAGE_BEFORE = `<div id="page" data-version="1">
    <h1 id="page-title">Old Title</h1>
    <section class="wrapper wrapper-a" data-layer="a">
      <div id="rich-editor" class="editor" contenteditable="true">
        <p class="doc-line">User edited <strong>rich</strong> text</p>
        <input id="editor-tag" type="text" value="draft-tag">
        <button type="button" id="editor-save">Save</button>
      </div>
    </section>
    <ul id="article-list"><li id="li-1">One</li></ul>
  </div>`;

  const PAGE_AFTER_INNER = `<h1 id="page-title">New Title</h1>
    <div class="wrapper wrapper-b" data-layer="b">
      <div id="rich-editor" class="editor server-markup" contenteditable="true" data-server="stale">
        <p class="doc-line">SERVER STALE CONTENT</p>
        <input id="editor-tag" type="text" value="server-value">
        <button type="button" id="editor-save">Save</button>
      </div>
    </div>
    <ul id="article-list">
      <li id="li-1">One</li>
      <li id="li-2">Two</li>
    </ul>`;

  const PAGE_AFTER_OUTER = `<div id="page" data-version="2" data-refreshed="true">${PAGE_AFTER_INNER}</div>`;

  function mountPage(html = PAGE_BEFORE) {
    getWorkArea().innerHTML = html;
    return document.getElementById("page");
  }

  function labelFor(node) {
    if (!node || node.nodeType !== Node.ELEMENT_NODE) return "#text";
    const el = /** @type {Element} */ (node);
    if (el.id) return `${el.tagName.toLowerCase()}#${el.id}`;
    if (el.classList && el.classList.length) {
      return `${el.tagName.toLowerCase()}.${Array.from(el.classList).join(".")}`;
    }
    return el.tagName.toLowerCase();
  }

  function trackCallbacks() {
    /** @type {Array<[string, string]>} */
    const log = [];
    /** @type {Node[]} */
    const added = [];
    /** @type {Node[]} */
    const removed = [];
    return {
      log,
      added,
      removed,
      callbacks: {
        beforeNodeAdded: (node) => {
          log.push(["beforeAdd", labelFor(node)]);
        },
        afterNodeAdded: (node) => {
          log.push(["afterAdd", labelFor(node)]);
          added.push(node);
        },
        beforeNodeMorphed: (oldNode) => {
          log.push(["beforeMorph", labelFor(oldNode)]);
        },
        afterNodeMorphed: (oldNode) => {
          log.push(["afterMorph", labelFor(oldNode)]);
        },
        beforeNodeRemoved: (node) => {
          log.push(["beforeRemove", labelFor(node)]);
        },
        afterNodeRemoved: (node) => {
          log.push(["afterRemove", labelFor(node)]);
          removed.push(node);
        },
      },
    };
  }

  function expectIslandError(fn, code) {
    let thrown = null;
    try {
      fn();
    } catch (error) {
      thrown = error;
    }
    should.exist(thrown);
    thrown.name.should.equal("PersistentIslandError");
    if (code !== undefined) thrown.code.should.equal(code);
    return thrown;
  }

  function attachEditorListeners(editor) {
    const saveButton = document.getElementById("editor-save");
    const strong = editor.querySelector("strong");
    const events = [];
    saveButton.addEventListener("click", () => events.push("save-click"));
    strong.addEventListener("click", () => events.push("strong-click"));
    editor.addEventListener("custom-ping", () => events.push("editor-ping"));
    return { saveButton, strong, events };
  }

  function assertIslandPreserved(mode) {
    const page = mountPage();
    const editor = document.getElementById("rich-editor");
    const tagInput = document.getElementById("editor-tag");
    const docLine = editor.querySelector(".doc-line");

    // Simulate an actively edited region: live input value and in-place rich text
    // edits that keep the existing descendant nodes (and their listeners) alive.
    tagInput.value = "user-typed-value";
    docLine.querySelector("strong").textContent = "richer";

    const strong = editor.querySelector("strong");
    const { saveButton, events } = attachEditorListeners(editor);
    const oldWrapper = editor.parentElement;

    const tracker = trackCallbacks();
    const content = mode === "outerHTML" ? PAGE_AFTER_OUTER : PAGE_AFTER_INNER;
    const target = mode === "outerHTML" ? page : page;

    Idiomorph.morph(target, content, {
      morphStyle: mode,
      islands: ["rich-editor"],
      callbacks: tracker.callbacks,
    });

    // --- node identity: the very same island subtree survives the refresh ---
    document.getElementById("page").should.equal(page);
    document.getElementById("rich-editor").should.equal(editor);
    document.getElementById("editor-tag").should.equal(tagInput);
    document.getElementById("editor-save").should.equal(saveButton);
    editor.querySelector(".doc-line").should.equal(docLine);
    editor.querySelector("strong").should.equal(strong);

    // The island was relocated from wrapper layer a to wrapper layer b.
    editor.parentElement.getAttribute("data-layer").should.equal("b");
    editor.parentElement.classList.contains("wrapper-b").should.equal(true);
    oldWrapper.isConnected.should.equal(false);

    // The island is opaque to the response: server markup/attributes/values are
    // not applied to the preserved island or its internal state.
    editor.getAttribute("class").should.equal("editor");
    should.equal(null, editor.getAttribute("data-server"));
    tagInput.value.should.equal("user-typed-value");
    docLine.textContent.should.equal("User edited richer text");

    // Event listeners on the island root and its descendants still work.
    saveButton.click();
    strong.click();
    editor.dispatchEvent(new Event("custom-ping", { bubbles: true }));
    events.should.eql(["save-click", "strong-click", "editor-ping"]);

    // --- content outside the island still follows the response ---
    document.getElementById("page-title").textContent.should.equal("New Title");
    Array.from(document.querySelectorAll("#article-list li"))
      .map((li) => li.textContent)
      .should.eql(["One", "Two"]);
    // In outerHTML mode the morphed root itself carries the response attributes;
    // innerHTML mode only syncs the root's children, so root attributes are untouched.
    if (mode === "outerHTML") {
      page.getAttribute("data-version").should.equal("2");
      page.getAttribute("data-refreshed").should.equal("true");
    }

    // --- the island relocation is never reported as add/remove ---
    const islandNodes = [editor, tagInput, saveButton, docLine, strong];
    for (const node of islandNodes) {
      tracker.added.should.not.include(node);
      tracker.removed.should.not.include(node);
    }
    tracker.added.some((node) => editor.contains(node)).should.equal(false);
    tracker.removed.some((node) => editor.contains(node)).should.equal(false);
    tracker.log
      .some(([, label]) => label.indexOf("rich-editor") !== -1)
      .should.equal(false);

    return { tracker, editor };
  }

  it("preserves the island node, subtree, listeners and input state across wrapper layers (outerHTML)", function () {
    assertIslandPreserved("outerHTML");
  });

  it("preserves the island node, subtree, listeners and input state across wrapper layers (innerHTML)", function () {
    assertIslandPreserved("innerHTML");
  });

  it("accepts object island config and the persistentIslands alias", function () {
    const page = mountPage();
    const editor = document.getElementById("rich-editor");
    const tagInput = document.getElementById("editor-tag");
    tagInput.value = "alias-state";

    Idiomorph.morph(page, PAGE_AFTER_OUTER, {
      morphStyle: "outerHTML",
      persistentIslands: [{ id: "rich-editor" }],
    });

    document.getElementById("rich-editor").should.equal(editor);
    document.getElementById("editor-tag").should.equal(tagInput);
    tagInput.value.should.equal("alias-state");
    editor.parentElement.getAttribute("data-layer").should.equal("b");
  });

  it("accepts every documented config spelling and entry shape", function () {
    const configs = [
      { islands: "rich-editor" },
      { islands: ["rich-editor"] },
      { islands: [{ id: "rich-editor" }] },
      { islands: { ids: ["rich-editor"] } },
      { persistentIslands: ["rich-editor"] },
      { persistentIslandIds: ["rich-editor"] },
      { islandIds: ["rich-editor"] },
    ];
    for (const config of configs) {
      getWorkArea().innerHTML = PAGE_BEFORE;
      const editor = document.getElementById("rich-editor");
      const tagInput = document.getElementById("editor-tag");
      tagInput.value = "shape-" + Object.keys(config)[0];

      Idiomorph.morph(document.getElementById("page"), PAGE_AFTER_OUTER, {
        morphStyle: "outerHTML",
        ...config,
      });

      document.getElementById("rich-editor").should.equal(editor);
      document.getElementById("editor-tag").should.equal(tagInput);
      tagInput.value.should.contain("shape-");
      editor.parentElement.getAttribute("data-layer").should.equal("b");
    }
  });

  it("preserves two independent islands that stay disjoint in the response", function () {
    const before = `<div id="page">
      <section class="wrap-a"><div id="island-a" class="island">A <input id="a-input" value="a-state"></div></section>
      <section class="wrap-b"><div id="island-b" class="island">B <input id="b-input" value="b-state"></div></section>
    </div>`;
    const after = `<div id="page" data-v="2">
      <div class="new-wrap-b"><div id="island-b" class="island">B server</div></div>
      <div class="new-wrap-a"><div id="island-a" class="island">A server</div></div>
    </div>`;
    mountPage(before);
    const a = document.getElementById("island-a");
    const b = document.getElementById("island-b");
    const aInput = document.getElementById("a-input");
    const bInput = document.getElementById("b-input");
    aInput.value = "a-live";
    bInput.value = "b-live";

    Idiomorph.morph(document.getElementById("page"), after, {
      morphStyle: "outerHTML",
      islands: ["island-a", "island-b"],
    });

    document.getElementById("island-a").should.equal(a);
    document.getElementById("island-b").should.equal(b);
    document.getElementById("a-input").should.equal(aInput);
    document.getElementById("b-input").should.equal(bInput);
    aInput.value.should.equal("a-live");
    bInput.value.should.equal("b-live");
    a.contains(b).should.equal(false);
    b.contains(a).should.equal(false);
    a.parentElement.className.should.contain("new-wrap-a");
    b.parentElement.className.should.contain("new-wrap-b");
  });

  it("supports an island root that is itself the morph target (outerHTML)", function () {
    const editor = make(
      `<div id="self-island" class="island" contenteditable="true">
        <p>Keep <strong>me</strong></p>
        <input id="self-input" value="self-state">
      </div>`,
    );
    const strong = editor.querySelector("strong");
    const input = editor.querySelector("input");
    input.value = "self-edited";
    let clicks = 0;
    strong.addEventListener("click", () => clicks++);

    Idiomorph.morph(
      editor,
      `<div id="self-island" class="server-class"><p>server markup</p></div>`,
      { morphStyle: "outerHTML", islands: ["self-island"] },
    );

    editor.getAttribute("class").should.equal("island");
    editor.querySelector("strong").should.equal(strong);
    editor.querySelector("input").should.equal(input);
    input.value.should.equal("self-edited");
    editor.textContent.should.contain("Keep");
    strong.click();
    clicks.should.equal(1);
  });

  it("falls back to normal creation when a configured island id has no old node", function () {
    const page = mountPage(`<div id="page"><p>outside</p></div>`);
    Idiomorph.morph(
      page,
      `<div id="page"><div id="new-island">fresh island declaration</div></div>`,
      { morphStyle: "outerHTML", islands: ["new-island"] },
    );
    const created = document.getElementById("new-island");
    should.exist(created);
    created.textContent.should.equal("fresh island declaration");
  });

  it("ignores a configured island id that is absent from the response", function () {
    const page = mountPage(PAGE_BEFORE);
    const editor = document.getElementById("rich-editor");
    // "legacy-island" exists only in the old tree; the response keeps rich-editor.
    const legacy = document.createElement("div");
    legacy.id = "legacy-island";
    legacy.textContent = "legacy";
    page.appendChild(legacy);

    Idiomorph.morph(page, PAGE_AFTER_OUTER, {
      morphStyle: "outerHTML",
      islands: ["rich-editor", "legacy-island"],
    });

    document.getElementById("rich-editor").should.equal(editor);
    editor.parentElement.getAttribute("data-layer").should.equal("b");
  });

  it("moves a normal nested island forest only once for the outermost island", function () {
    const before = `<div id="page">
      <h1 id="page-title">Nested Title</h1>
      <section class="slot slot-a">
        <div id="studio-island" class="island outer">
          <div class="chrome">
            <div id="rich-editor" class="island inner" contenteditable="true">
              <p>Nested editing <strong>notes</strong></p>
            </div>
          </div>
        </div>
      </section>
      <ul id="article-list"><li>One</li></ul>
    </div>`;
    const after = `<div id="page" data-version="2">
      <h1 id="page-title">Nested Title Updated</h1>
      <div class="slot slot-b">
        <div id="studio-island" class="island outer server">
          <div class="chrome">
            <div id="rich-editor" class="island inner server" contenteditable="true">
              <p>stale nested server content</p>
            </div>
          </div>
        </div>
      </div>
      <ul id="article-list"><li>One</li><li>Two</li></ul>
    </div>`;

    mountPage(before);
    const page = document.getElementById("page");
    const outer = document.getElementById("studio-island");
    const inner = document.getElementById("rich-editor");
    const innerStrong = inner.querySelector("strong");

    /** @type {Map<Node, number>} */
    const moveCounts = new Map([
      [outer, 0],
      [inner, 0],
    ]);
    const originalInsertBefore = Node.prototype.insertBefore;
    /** @type {((this: Element, node: Node, child: Node | null) => Node) | null} */
    const originalMoveBefore = Element.prototype.moveBefore
      ? Element.prototype.moveBefore
      : null;

    const insertSpy = function (
      /** @type {Node} */ node,
      /** @type {Node|null} */ ref,
    ) {
      if (moveCounts.has(node)) {
        moveCounts.set(node, (moveCounts.get(node) || 0) + 1);
      }
      return originalInsertBefore.call(this, node, ref);
    };
    const moveSpy = function (
      /** @type {Node} */ node,
      /** @type {Node|null} */ ref,
    ) {
      if (moveCounts.has(node)) {
        moveCounts.set(node, (moveCounts.get(node) || 0) + 1);
      }
      return /** @type {any} */ (originalMoveBefore).call(this, node, ref);
    };

    Node.prototype.insertBefore = insertSpy;
    if (originalMoveBefore) {
      // @ts-ignore test-only prototype wrap
      Element.prototype.moveBefore = moveSpy;
    }
    try {
      Idiomorph.morph(page, after, {
        morphStyle: "outerHTML",
        islands: ["studio-island", "rich-editor"],
      });
    } finally {
      Node.prototype.insertBefore = originalInsertBefore;
      if (originalMoveBefore) {
        // @ts-ignore restore native method
        Element.prototype.moveBefore = originalMoveBefore;
      }
    }

    document.getElementById("studio-island").should.equal(outer);
    document.getElementById("rich-editor").should.equal(inner);
    inner.querySelector("strong").should.equal(innerStrong);
    outer.parentElement.classList.contains("slot-b").should.equal(true);
    inner.textContent.should.contain("Nested editing notes");

    // The outermost island is relocated exactly once; the inner island rides along
    // inside it and is never moved as a separate node.
    moveCounts.get(outer).should.equal(1);
    moveCounts.get(inner).should.equal(0);

    // Outside the nested islands the page still updates.
    document
      .getElementById("page-title")
      .textContent.should.equal("Nested Title Updated");
    Array.from(
      document.querySelectorAll("#article-list li"),
    ).length.should.equal(2);
  });

  it("preserves focus and selection inside a relocated island input", function () {
    mountPage();
    const tagInput = document.getElementById("editor-tag");
    tagInput.value = "focused-editor-text";
    setFocusAndSelection("editor-tag", "editor");

    Idiomorph.morph(document.getElementById("page"), PAGE_AFTER_OUTER, {
      morphStyle: "outerHTML",
      islands: ["rich-editor"],
    });

    assertFocusAndSelection("editor-tag", "editor");
    document.activeElement.should.equal(tagInput);
    tagInput.value.should.equal("focused-editor-text");
  });

  it("preserves focus on a contentEditable island root moved across wrappers", function () {
    mountPage();
    const editor = document.getElementById("rich-editor");
    editor.focus();

    Idiomorph.morph(document.getElementById("page"), PAGE_AFTER_OUTER, {
      morphStyle: "outerHTML",
      islands: ["rich-editor"],
    });

    document.getElementById("rich-editor").should.equal(editor);
    if (hasMoveBefore()) {
      document.activeElement.should.equal(editor);
    }
  });

  it("rejects a response that declares the same island id twice and keeps the old DOM", function () {
    const before = `<div id="page">
      <div id="rich-editor"><input id="editor-tag" value="keep-me"></div>
    </div>`;
    const after = `<div id="page">
      <div id="rich-editor">first declaration</div>
      <div><div id="rich-editor">second declaration</div></div>
    </div>`;
    const page = mountPage(before);
    const editor = document.getElementById("rich-editor");
    const input = document.getElementById("editor-tag");
    input.value = "edited-before-reject";
    let listenerCalls = 0;
    editor.addEventListener("click", () => listenerCalls++);

    const snapshot = getWorkArea().innerHTML;
    const error = expectIslandError(() => {
      Idiomorph.morph(page, after, { islands: ["rich-editor"] });
    }, "duplicate-island");

    error.violations.length.should.equal(1);
    getWorkArea().innerHTML.should.equal(snapshot);
    document.getElementById("rich-editor").should.equal(editor);
    document.getElementById("editor-tag").should.equal(input);
    input.value.should.equal("edited-before-reject");
    editor.isConnected.should.equal(true);
    editor.dispatchEvent(new MouseEvent("click", { bubbles: true }));
    listenerCalls.should.equal(1);
  });

  it("rejects moving a parent island into its own child island and keeps the old DOM", function () {
    const before = `<div id="page">
      <div id="parent-island"><div id="child-island"><span id="kid">child content</span></div></div>
    </div>`;
    const after = `<div id="page">
      <div id="child-island"><div id="parent-island"><span>parent now nested</span></div></div>
    </div>`;
    const page = mountPage(before);
    const parent = document.getElementById("parent-island");
    const child = document.getElementById("child-island");
    const kid = document.getElementById("kid");

    const snapshot = getWorkArea().innerHTML;
    expectIslandError(() => {
      Idiomorph.morph(page, after, {
        islands: ["parent-island", "child-island"],
      });
    }, "island-nesting-cycle");

    getWorkArea().innerHTML.should.equal(snapshot);
    document.getElementById("parent-island").should.equal(parent);
    document.getElementById("child-island").should.equal(child);
    document.getElementById("kid").should.equal(kid);
    parent.contains(child).should.equal(true);
    kid.textContent.should.equal("child content");
  });

  it("rejects merging two originally independent islands into nested islands and keeps the old DOM", function () {
    const before = `<div id="page">
      <div id="island-a"><span>A state</span></div>
      <div id="island-b"><span>B state</span></div>
    </div>`;
    const after = `<div id="page">
      <div id="island-a">
        <div id="island-b"><span>B moved inside A</span></div>
      </div>
    </div>`;
    const page = mountPage(before);
    const a = document.getElementById("island-a");
    const b = document.getElementById("island-b");

    const snapshot = getWorkArea().innerHTML;
    expectIslandError(() => {
      Idiomorph.morph(page, after, { islands: ["island-a", "island-b"] });
    }, "islands-merged");

    getWorkArea().innerHTML.should.equal(snapshot);
    document.getElementById("island-a").should.equal(a);
    document.getElementById("island-b").should.equal(b);
    a.contains(b).should.equal(false);
    b.parentElement.should.equal(page);
  });

  it("validates the whole target tree before mutating when several island problems exist", function () {
    const before = `<div id="page">
      <div id="parent-island"><div id="child-island"></div></div>
      <div id="island-a"></div>
      <div id="island-b"></div>
    </div>`;
    // One response contains both a duplicate declaration and an inversion.
    const after = `<div id="page">
      <div id="child-island"><div id="parent-island"></div></div>
      <div id="island-a"><div id="island-b"></div></div>
      <div id="parent-island"><div id="parent-island"></div></div>
    </div>`;
    const page = mountPage(before);
    const snapshot = getWorkArea().innerHTML;

    const error = expectIslandError(() => {
      Idiomorph.morph(page, after, {
        islands: ["parent-island", "child-island", "island-a", "island-b"],
      });
    });

    error.violations.length.should.be.greaterThan(1);
    getWorkArea().innerHTML.should.equal(snapshot);
  });

  it("records a deterministic callback order with no add/remove for the relocated island", function () {
    const page = mountPage();
    const tracker = trackCallbacks();

    Idiomorph.morph(page, PAGE_AFTER_OUTER, {
      morphStyle: "outerHTML",
      islands: ["rich-editor"],
      callbacks: tracker.callbacks,
    });

    // Element-node lifecycle order for the clean wrapper-layer move. Text node
    // callbacks are filtered out via labelFor("#text") not being pushed here.
    const elementLog = tracker.log.filter(([, label]) => label !== "#text");
    elementLog.should.eql([
      ["beforeMorph", "div#page"],
      ["beforeMorph", "h1#page-title"],
      ["afterMorph", "h1#page-title"],
      ["beforeAdd", "div.wrapper.wrapper-b"],
      ["beforeMorph", "div"],
      ["afterMorph", "div.wrapper.wrapper-b"],
      ["afterAdd", "div.wrapper.wrapper-b"],
      ["beforeRemove", "section.wrapper.wrapper-a"],
      ["afterRemove", "section.wrapper.wrapper-a"],
      ["beforeMorph", "ul#article-list"],
      ["beforeMorph", "li#li-1"],
      ["afterMorph", "li#li-1"],
      ["beforeAdd", "li#li-2"],
      ["afterAdd", "li#li-2"],
      ["afterMorph", "ul#article-list"],
      ["afterMorph", "div#page"],
    ]);

    // The island root and every node inside it are absent from add/remove callbacks.
    const editor = document.getElementById("rich-editor");
    const addedElements = tracker.added.filter(
      (node) => node.nodeType === Node.ELEMENT_NODE,
    );
    const removedElements = tracker.removed.filter(
      (node) => node.nodeType === Node.ELEMENT_NODE,
    );
    addedElements.length.should.equal(2);
    addedElements[0].classList.contains("wrapper-b").should.equal(true);
    addedElements[1].id.should.equal("li-2");
    removedElements.length.should.equal(1);
    removedElements[0].classList.contains("wrapper-a").should.equal(true);
    for (const node of [...tracker.added, ...tracker.removed]) {
      node.should.not.equal(editor);
      editor.contains(node).should.equal(false);
    }
  });

  it("does not activate island handling when no islands are configured", function () {
    const page = mountPage();
    const editor = document.getElementById("rich-editor");
    const tagInput = document.getElementById("editor-tag");
    tagInput.value = "plain-morph";

    // Without the explicit config the library keeps its generic behaviour; the
    // response's stale island markup is merged normally (value sync included).
    Idiomorph.morph(page, PAGE_AFTER_OUTER, { morphStyle: "outerHTML" });

    document.getElementById("rich-editor").should.equal(editor);
    tagInput.value.should.equal("server-value");
  });
});
