import { init, h, attachTo } from "../../build/index.js";

// One patch function drives roots that live in two different documents.
// No global document swapping is involved: every createElement /
// createElementNS / createTextNode / createComment call is routed to the
// correct document by the scope maintained inside the patch walk.
const patch = init([]);

const appFrame = document.getElementById("appFrame");
const overlayFrame = document.getElementById("overlayFrame");
const appDoc = appFrame.contentDocument;
const overlayDoc = overlayFrame.contentDocument;

// Containers in each document.
const appRoot = appDoc.getElementById("root");
const nestedHost = appDoc.getElementById("nestedHost");
const overlayLayer = overlayDoc.getElementById("layer");

const logEl = document.getElementById("log");
const lines = [];
function log(message, ok = true) {
  lines.push(`${ok ? "✓" : "✗"} ${message}`);
  logEl.innerHTML = lines
    .map((line) =>
      line.startsWith("✗")
        ? `<span class="bad">${line}</span>`
        : `<span class="ok">${line}</span>`
    )
    .join("\n");
}

function ownerLabel(node) {
  if (node.ownerDocument === overlayDoc) return "overlay document";
  if (node.ownerDocument === appDoc) return "app document";
  return "unknown document";
}

let panelVersion = 0;

function view(version) {
  return h("div.app", [
    // Ordinary root content is born in appRoot.ownerDocument (the app
    // document), including every nested HTML/SVG/text/comment node.
    h("h1", "Admin page"),
    h("p", "This paragraph stays in the application document."),

    // attachTo moves the REAL subtree into overlayLayer, which lives in
    // the overlay document. Snabbdom therefore creates the panel and its
    // children through the overlay document's factories. The hidden
    // placeholder span remains in the app document because that is where
    // the vnode logically sits among its siblings.
    attachTo(
      overlayLayer,
      h("section.panel", { key: "panel" }, [
        h("h2", "Popover panel"),
        h("p", `Rendered ${version} time(s)`),

        // A nested attachTo overrides the panel's document again: this
        // subtree is created back in the app document because nestedHost
        // belongs there. Its own placeholder span stays in the overlay
        // document (the enclosing scope of this attachTo vnode).
        attachTo(
          nestedHost,
          h("div.nested", { key: "nested" }, [
            h("strong", "Nested external subtree (app document again)")
          ])
        )
      ])
    )
  ]);
}

// First patch: root is an element in the app document, so the whole
// ordinary tree is born there; only the attachTo real subtrees cross
// documents.
let vnode = patch(appRoot, view(panelVersion));

function verify(stage) {
  const panel = overlayLayer.firstChild;
  const nested = nestedHost.firstChild;
  const placeholder = vnode.elm.querySelector("span");

  log(`[${stage}] app heading -> ${ownerLabel(vnode.elm.querySelector("h1"))}`);
  log(`[${stage}] real panel -> ${ownerLabel(panel)}`);
  log(`[${stage}] panel placeholder -> ${ownerLabel(placeholder)}`);
  log(`[${stage}] nested attachTo subtree -> ${ownerLabel(nested)}`);
  log(
    `[${stage}] nested placeholder -> ${ownerLabel(
      panel.querySelector("span")
    )}`
  );
  return { panel };
}

let { panel } = verify("initial");

document.getElementById("rerender").addEventListener("click", () => {
  panelVersion += 1;
  const previousPanel = panel;

  // Later patch: new SVG, text and comment nodes are added inside the
  // already mounted overlay panel. They must be created through the
  // overlay document's factories even though this patch starts at an
  // app-document root. The existing panel element is reused, not rebuilt.
  vnode = patch(
    vnode,
    h("div.app", [
      h("h1", "Admin page"),
      h("p", "This paragraph stays in the application document."),
      attachTo(
        overlayLayer,
        h("section.panel", { key: "panel" }, [
          h("h2", "Popover panel"),
          h("p", `Rendered ${panelVersion + 1} time(s)`),
          attachTo(
            nestedHost,
            h("div.nested", { key: "nested" }, [
              h("strong", "Nested external subtree (app document again)")
            ])
          ),
          h(
            "svg",
            { attrs: { width: 60, height: 24 } },
            [h("circle", { attrs: { cx: 12, cy: 12, r: 8, fill: "#1293ea" } })]
          ),
          "incremental overlay text",
          h("!", {}, `incremental overlay comment ${panelVersion}`)
        ])
      )
    ])
  );

  panel = overlayLayer.firstChild;
  log(
    `[incremental] panel element reused: ${panel === previousPanel}`,
    panel === previousPanel
  );
  const svg = panel.querySelector("svg");
  const comment = Array.from(panel.childNodes).find(
    (node) => node.nodeType === 8
  );
  const text = Array.from(panel.childNodes).find(
    (node) => node.nodeType === 3 && node.data === "incremental overlay text"
  );
  log(`[incremental] new svg -> ${ownerLabel(svg)}`);
  log(`[incremental] new text -> ${ownerLabel(text)}`);
  log(`[incremental] new comment -> ${ownerLabel(comment)}`);
  verify("incremental");
});
