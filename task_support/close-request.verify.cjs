/* Local jsdom verification for the asynchronous close-request flow.
 * The authoritative browser suite is specs/Modal.closeRequest.spec.js
 * (run via `npm run test:close-request`). This script exercises the same
 * scenarios against the real src under jsdom because the sandbox here
 * blocks TCP/Unix socket binding needed by Karma/Chrome. */
const assert = require("node:assert/strict");
const { JSDOM } = require("jsdom");

const dom = new JSDOM(
  '<!doctype html><html><body><main id="app">App background</main></body></html>',
  { pretendToBeVisual: true, url: "http://localhost/" }
);
for (const name of [
  "window",
  "document",
  "HTMLElement",
  "HTMLCollection",
  "NodeList",
  "Node",
  "KeyboardEvent",
  "MouseEvent",
  "MouseEvent",
  "Event"
]) {
  global[name] =
    name === "window"
      ? dom.window
      : dom.window[name] || global[name];
}
Object.defineProperty(global, "navigator", {
  value: dom.window.navigator,
  configurable: true
});
global.requestAnimationFrame = dom.window.requestAnimationFrame.bind(
  dom.window
);
global.cancelAnimationFrame = dom.window.cancelAnimationFrame.bind(
  dom.window
);
global.MessageChannel = dom.window.MessageChannel;
require("babel-register");

const React = require("react");
const ReactDOM = require("react-dom");
const ModalImport = require("../src/components/Modal");
const Modal = ModalImport.default || ModalImport;

const app = document.querySelector("#app");
Modal.setAppElement(app);

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
const tick = () => wait(0);
let assertions = 0;
function check(cond, message) {
  assert.ok(cond, message);
  assertions++;
}
const unhandled = [];
process.on("unhandledRejection", error => {
  unhandled.push(error);
});

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

class ConfirmController {
  constructor(label, mode) {
    this.label = label;
    this.mode = mode || "deferred";
    this.calls = [];
    this.pending = null;
    this.syncValue = true;
    this.syncThrow = false;
  }

  beforeRequestClose = request => {
    this.calls.push(request);
    if (this.mode === "sync-true") return true;
    if (this.mode === "sync-false") return false;
    if (this.mode === "sync-throw") throw new Error(`${this.label} boom`);
    const d = deferred();
    this.pending = d;
    return d.promise;
  };

  resolve(value) {
    const d = this.pending;
    this.pending = null;
    if (d) d.resolve(value === undefined ? true : value);
  }

  reject(error) {
    const d = this.pending;
    this.pending = null;
    if (d) d.reject(error || new Error(`${this.label} rejected`));
  }
}

class Harness extends React.Component {
  constructor(props) {
    super(props);
    this.state = { openA: true, openB: true };
    this.refA = React.createRef();
    this.refB = React.createRef();
    this.requestsA = [];
    this.requestsB = [];
  }

  setOpen(which, value) {
    this.setState(which === "A" ? { openA: value } : { openB: value });
  }

  handleRequestClose(which) {
    return event => {
      if (which === "A") {
        this.requestsA.push(event);
        this.setState({ openA: false });
      } else {
        this.requestsB.push(event);
        this.setState({ openB: false });
      }
    };
  }

  render() {
    const { ctrlA, ctrlB, closeTimeoutMS, extraA } = this.props;
    return React.createElement(
      "div",
      { id: "harness" },
      React.createElement("button", {
        id: "ext-close-a",
        onClick: () => this.setOpen("A", false)
      }),
      React.createElement(
        Modal,
        Object.assign(
          {
            ref: this.refA,
            id: "cr-content-a",
            contentLabel: "Modal A",
            isOpen: this.state.openA,
            closeTimeoutMS: closeTimeoutMS || 0,
            beforeRequestClose: ctrlA.beforeRequestClose,
            onRequestClose: this.handleRequestClose("A")
          },
          extraA || {}
        )
      ),
      React.createElement(
        Modal,
        {
          ref: this.refB,
          id: "cr-content-b",
          contentLabel: "Modal B",
          isOpen: this.state.openB,
          closeTimeoutMS: closeTimeoutMS || 0,
          beforeRequestClose: ctrlB.beforeRequestClose,
          onRequestClose: this.handleRequestClose("B")
        },
        React.createElement("button", { id: "btn-close-b" }, "Close B")
      )
    );
  }
}

let host;
let harness;
function mount(props) {
  host = document.createElement("div");
  document.body.appendChild(host);
  harness = ReactDOM.render(
    React.createElement(Harness, props || {}),
    host
  );
  return harness;
}
function dispose() {
  ReactDOM.unmountComponentAtNode(host);
  host.remove();
}

const contentA = () => document.querySelector("#cr-content-a");
const contentB = () => document.querySelector("#cr-content-b");
const overlayOf = content => content.parentElement;
const esc = el =>
  el.dispatchEvent(
    new window.KeyboardEvent("keydown", {
      code: "Escape",
      keyCode: 27,
      bubbles: true,
      cancelable: true
    })
  );
const click = el =>
  el.dispatchEvent(
    new window.MouseEvent("click", { bubbles: true, cancelable: true })
  );
const mouseDown = el =>
  el.dispatchEvent(
    new window.MouseEvent("mousedown", { bubbles: true, cancelable: true })
  );
const mouseUp = el =>
  el.dispatchEvent(
    new window.MouseEvent("mouseup", { bubbles: true, cancelable: true })
  );

async function main() {
  // ---- 1. reasons/events and strict-true notification -------------------
  {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    mount({ ctrlA, ctrlB });
    await tick();
    check(document.querySelectorAll(".ReactModal__Content").length === 2, "two modals open");
    check(document.body.classList.contains("ReactModal__Body--open"), "body open class with two modals");
    check(app.getAttribute("aria-hidden") === "true", "app aria-hidden with two modals");

    // Escape entry: earliest reason/event preserved.
    const escapeEvent = new window.KeyboardEvent("keydown", {
      code: "Escape",
      keyCode: 27,
      bubbles: true,
      cancelable: true
    });
    contentA().dispatchEvent(escapeEvent);
    check(ctrlA.calls.length === 1, "escape starts one confirmation");
    check(ctrlA.calls[0].reason === "escape", "reason escape");
    check(
      ctrlA.calls[0].event &&
        ctrlA.calls[0].event.nativeEvent === escapeEvent,
      "escape event (synthetic wrapping native) passed"
    );

    // Cross-entry merge while pending: overlay + two programmatic calls.
    click(overlayOf(contentA()));
    const pBtn1 = harness.refA.current.requestClose();
    const pBtn2 = harness.refA.current.requestClose();
    check(pBtn1 === pBtn2, "button entries share the same promise");
    check(
      pBtn1 === harness.refA.current.portal.closeRequestRound.promise,
      "shared promise is the round promise"
    );
    check(ctrlA.calls.length === 1, "cross-entry merge keeps one confirmation");
    check(ctrlA.calls[0].reason === "escape", "earliest reason retained");
    check(
      ctrlA.calls[0].event.nativeEvent === escapeEvent,
      "earliest event retained"
    );
    check(harness.requestsA.length === 0, "no notification while pending");
    check(Boolean(contentA()) && document.body.classList.contains("ReactModal__Body--open"), "modal operable/background state while waiting");

    ctrlA.resolve(true);
    const values = await Promise.all([pBtn1, pBtn2]);
    check(values[0] === true && values[1] === true, "merged promises resolve true");
    await tick();
    check(harness.requestsA.length === 1, "onRequestClose notified once after pass");
    check(
      harness.requestsA[0] === ctrlA.calls[0].event,
      "notification carries the retained earliest event"
    );
    // Harness set openA false synchronously in onRequestClose -> React flushes.
    await wait(10);
    check(contentA() === null, "modal A closed after owner updates isOpen");
    check(Boolean(contentB()), "modal B still open");
    check(document.body.classList.contains("ReactModal__Body--open"), "body class retained while B open");
    check(app.getAttribute("aria-hidden") === "true", "aria-hidden retained while B open");

    // Modal B programmatic button entry -> event null, reason programmatic.
    const pB = harness.refB.current.requestClose();
    check(ctrlB.calls.length === 1, "B programmatic starts confirmation");
    check(ctrlB.calls[0].reason === "programmatic", "B reason programmatic");
    check(ctrlB.calls[0].event === null, "button event is null");
    check(harness.refB.current.requestClose() === pB, "B coalesces repeated button calls");
    ctrlB.resolve(true);
    check(await pB === true, "B requestClose resolves true");
    await wait(10);
    check(contentB() === null, "modal B closed");
    check(!document.body.classList.contains("ReactModal__Body--open"), "body class removed after last modal");
    check(app.hasAttribute("aria-hidden") === false, "aria-hidden cleared after last modal");
    dispose();
    check(document.querySelectorAll(".ReactModalPortal").length === 0, "portals removed after dispose");
  }

  // ---- 2. rejection then retry ------------------------------------------
  {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    mount({ ctrlA, ctrlB });
    await tick();

    const p1 = harness.refA.current.requestClose();
    ctrlA.reject(new Error("nope"));
    check((await p1) === false, "rejected confirmation -> requestClose false");
    await tick();
    check(harness.requestsA.length === 0, "rejection does not notify");
    check(Boolean(contentA()), "modal stays open after rejection");
    check(ctrlA.calls.length === 1, "one confirmation attempted");

    // Retry with a resolving promise.
    const p2 = harness.refA.current.requestClose();
    check(p2 !== p1, "new round after cancellation gives new promise");
    check(ctrlA.calls.length === 2, "retry starts a fresh confirmation");
    ctrlA.resolve(true);
    check((await p2) === true, "retry success resolves true");
    await wait(10);
    check(harness.requestsA.length === 1, "retry notifies exactly once");
    check(harness.requestsA[0] === null, "programmatic notification event null");
    await wait(10);
    check(contentA() === null, "A closed after retry");

    // Sync false cancels and allows retry; sync throw cancels too.
    dispose();
    const syncFalse = new ConfirmController("A", "sync-false");
    mount({ ctrlA: syncFalse, ctrlB: new ConfirmController("B") });
    await tick();
    const pf = harness.refA.current.requestClose();
    check((await pf) === false, "sync false -> false");
    check(syncFalse.calls.length === 1, "sync false ran confirmation once");
    check(harness.requestsA.length === 0, "sync false no notify");
    check(Boolean(contentA()), "modal stays open after sync false");

    dispose();
    const syncThrow = new ConfirmController("A", "sync-throw");
    mount({ ctrlA: syncThrow, ctrlB: new ConfirmController("B") });
    await tick();
    const pt = harness.refA.current.requestClose();
    check((await pt) === false, "sync throw -> false without rejecting");
    await tick();
    check(syncThrow.calls.length === 1, "sync throw ran confirmation once");
    check(harness.requestsA.length === 0, "sync throw no notify");

    dispose();
  }

  // ---- 3. external close invalidates pending; late result ignored -------
  {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    mount({ ctrlA, ctrlB, closeTimeoutMS: 30 });
    await tick();

    const p = harness.refA.current.requestClose();
    check(ctrlA.calls.length === 1, "pending round started");
    let settledValue = "pending";
    p.then(v => {
      settledValue = v;
    });

    // External forced close (not via onRequestClose).
    harness.setOpen("A", false);
    await wait(10);
    check(settledValue === false, "external close settles waiting request false immediately");
    check(harness.requestsA.length === 0, "external close does not call onRequestClose");

    // Late confirmation result must be ignored.
    ctrlA.resolve(true);
    await wait(60); // let close timer finish
    check(harness.requestsA.length === 0, "late true does not notify after external close");
    check(contentA() === null, "A removed after close timer");
    check(Boolean(contentB()), "B unaffected and still open");
    check(document.body.classList.contains("ReactModal__Body--open"), "background class kept by B");
    check(app.getAttribute("aria-hidden") === "true", "aria state kept by B");

    // Reopen A while B stays open; a new round works and old round stays dead.
    harness.setOpen("A", true);
    await wait(60); // reopen during/after animation; let raf/classes settle
    check(Boolean(contentA()), "A reopened");
    const ctrlA2 = ctrlA; // same controller: next call creates a new deferred
    const p2 = harness.refA.current.requestClose();
    check(ctrlA2.calls.length === 2, "new confirmation after reopen");
    check(ctrlA2.calls[1].reason === "programmatic", "new round reason programmatic");
    ctrlA2.resolve(true);
    check((await p2) === true, "new round passes");
    await wait(80);
    check(harness.requestsA.length === 1, "new round notifies once; stale round never notified");
    check(contentA() === null, "A closes via new flow");

    // Close B to restore background.
    const pBClose = harness.refB.current.requestClose();
    ctrlB.resolve(true);
    check((await pBClose) === true, "B confirmed close resolves true");
    await wait(80);
    check(contentB() === null, "B closed");
    check(!document.body.classList.contains("ReactModal__Body--open"), "body class cleaned");
    check(app.hasAttribute("aria-hidden") === false, "aria cleaned");
    dispose();
  }

  // ---- 4. unmount interrupts waiting rounds and cleans background ------
  {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    mount({ ctrlA, ctrlB });
    await tick();
    const pA = harness.refA.current.requestClose();
    const pB = harness.refB.current.requestClose();
    check(ctrlA.calls.length === 1 && ctrlB.calls.length === 1, "both rounds pending");

    let aValue = "pending";
    let bValue = "pending";
    pA.then(v => (aValue = v));
    pB.then(v => (bValue = v));

    dispose(); // unmount whole tree while confirms pending
    await wait(10);
    check(aValue === false && bValue === false, "unmount settles waiting requests false");
    check(document.querySelectorAll(".ReactModalPortal").length === 0, "all portals unmounted");
    check(!document.body.classList.contains("ReactModal__Body--open"), "body class removed on unmount");
    check(app.hasAttribute("aria-hidden") === false, "aria-hidden removed on unmount");

    // Late settlements after unmount must not throw/notify.
    ctrlA.resolve(true);
    ctrlB.reject(new Error("late after unmount"));
    await wait(20);
    check(unhandled.length === 0, "no unhandled rejections after unmount");
  }

  // ---- 5. requestClose on closed / closing / unmounted instances --------
  {
    const ctrl = new ConfirmController("C");
    host = document.createElement("div");
    document.body.appendChild(host);
    const closedModal = ReactDOM.render(
      React.createElement(Modal, {
        ref: m => (window.__closedModal = m),
        isOpen: false,
        beforeRequestClose: ctrl.beforeRequestClose,
        onRequestClose: () => {}
      }),
      host
    );
    const m = window.__closedModal;
    const vClosed = await m.requestClose();
    check(vClosed === false, "closed instance requestClose -> false");
    check(ctrl.calls.length === 0, "closed instance does not run confirmation");
    ReactDOM.unmountComponentAtNode(host);
    const vUnmounted = await m.requestClose();
    check(vUnmounted === false, "unmounted instance requestClose -> false");
    host.remove();

    // Closing (closeTimeoutMS in flight) returns false for new requests.
    const ctrlD = new ConfirmController("D");
    let closeRequested = 0;
    host = document.createElement("div");
    document.body.appendChild(host);
    ReactDOM.render(
      React.createElement(Modal, {
        ref: mm => (window.__closingModal = mm),
        id: "cr-content-d",
        isOpen: true,
        closeTimeoutMS: 120,
        beforeRequestClose: ctrlD.beforeRequestClose,
        onRequestClose: () => {
          closeRequested++;
          ReactDOM.render(
            React.createElement(Modal, {
              ref: mm => (window.__closingModal = mm),
              id: "cr-content-d",
              isOpen: false,
              closeTimeoutMS: 120,
              beforeRequestClose: ctrlD.beforeRequestClose,
              onRequestClose: () => {
                closeRequested++;
              }
            }),
            host
          );
        }
      }),
      host
    );
    await tick();
    const p = window.__closingModal.requestClose();
    ctrlD.resolve(true);
    check((await p) === true, "first confirmed close notifies");
    check(closeRequested === 1, "onRequestClose once");
    await wait(10);
    check(Boolean(document.querySelector(".ReactModal__Content--before-close")), "close animation class present");
    const vClosing = await window.__closingModal.requestClose();
    check(vClosing === false, "closing instance requestClose -> false");
    check(ctrlD.calls.length === 1, "no new confirmation while closing");
    await wait(160);
    check(document.querySelector("#cr-content-d") === null, "closing modal removed after timer");
    ReactDOM.unmountComponentAtNode(host);
    host.remove();
  }

  // ---- 6. legacy sync behavior without beforeRequestClose ---------------
  {
    let requests = 0;
    let lastEvent;
    host = document.createElement("div");
    document.body.appendChild(host);
    let modalRef;
    ReactDOM.render(
      React.createElement(
        Modal,
        {
          ref: m => (modalRef = m),
          id: "cr-content-legacy",
          isOpen: true,
          onRequestClose: event => {
            requests++;
            lastEvent = event;
          }
        },
        React.createElement("button", null, "x")
      ),
      host
    );
    await tick();
    const legacyContent = document.querySelector("#cr-content-legacy");
    esc(legacyContent);
    check(requests === 1 && lastEvent && lastEvent.nativeEvent.code === "Escape", "legacy escape sync callback with event");
    click(document.querySelector("#cr-content-legacy").parentElement);
    check(requests === 2 && lastEvent && lastEvent.nativeEvent.type === "click", "legacy overlay sync callback with event");
    const pProg = modalRef.requestClose();
    check(pProg instanceof Promise, "legacy programmatic returns a promise");
    check((await pProg) === true, "legacy programmatic resolves true");
    check(requests === 3 && lastEvent === null, "legacy programmatic event null");

    // No onRequestClose at all -> programmatic false; Esc/overlay no callback.
    let noHandlerRef;
    const host2 = document.createElement("div");
    document.body.appendChild(host2);
    ReactDOM.render(
      React.createElement(Modal, {
        ref: m => (noHandlerRef = m),
        id: "cr-content-nohandler",
        isOpen: true
      }),
      host2
    );
    await tick();
    check((await noHandlerRef.requestClose()) === false, "no onRequestClose -> requestClose false");
    esc(document.querySelector("#cr-content-nohandler"));
    click(document.querySelector("#cr-content-nohandler").parentElement);
    check(Boolean(document.querySelector("#cr-content-nohandler")), "modal stays without handler");
    ReactDOM.unmountComponentAtNode(host);
    host.remove();
    ReactDOM.unmountComponentAtNode(host2);
    host2.remove();
  }

  // ---- 7. switch rules and drag-between-content-overlay ----------------
  {
    let requests = 0;
    host = document.createElement("div");
    document.body.appendChild(host);
    ReactDOM.render(
      React.createElement(Modal, {
        id: "cr-content-switches",
        isOpen: true,
        shouldCloseOnEsc: false,
        shouldCloseOnOverlayClick: false,
        onRequestClose: () => requests++
      }),
      host
    );
    await tick();
    const c = document.querySelector("#cr-content-switches");
    esc(c);
    click(c.parentElement);
    check(requests === 0, "switch flags disable esc and overlay");

    // Drag from content down to overlay (mousedown content, mouseup overlay,
    // click overlay) must not close.
    mouseDown(c);
    mouseUp(c.parentElement);
    click(c.parentElement);
    check(requests === 0, "content->overlay drag does not close");

    // Plain content click does not close.
    click(c);
    check(requests === 0, "plain content click does not close");

    // Drag from content to overlay with overlay click enabled must not close,
    // and a subsequent plain overlay click still triggers the request.
    ReactDOM.unmountComponentAtNode(host);
    host.remove();

    host = document.createElement("div");
    document.body.appendChild(host);
    ReactDOM.render(
      React.createElement(Modal, {
        id: "cr-content-drag2",
        isOpen: true,
        onRequestClose: () => requests++
      }),
      host
    );
    await tick();
    const c2 = document.querySelector("#cr-content-drag2");
    const ov2 = c2.parentElement;
    mouseDown(c2);
    mouseUp(ov2);
    click(ov2);
    check(requests === 0, "content->overlay drag does not close");
    click(ov2);
    check(requests === 1, "plain overlay click after drag still closes");
    ReactDOM.unmountComponentAtNode(host);
    host.remove();
  }

  check(unhandled.length === 0, `no unhandled rejections (got ${unhandled.length})`);
  console.log(
    `close-request jsdom verification OK: assertions=${assertions}; unhandled=${unhandled.length}; portals=${document.querySelectorAll(".ReactModalPortal").length}`
  );
  dom.window.close();
}

main().catch(error => {
  console.error("VERIFICATION FAILED:", error);
  dom.window.close();
  process.exitCode = 1;
});
