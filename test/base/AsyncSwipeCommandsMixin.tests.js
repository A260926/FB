import ListBox from "../../src/base/ListBox.js";
import SwipeCommandsMixin from "../../src/base/SwipeCommandsMixin.js";
import TouchSwipeMixin from "../../src/base/TouchSwipeMixin.js";
import TrackpadSwipeMixin from "../../src/base/TrackpadSwipeMixin.js";
import { assert } from "../testHelpers.js";
import {
  defaultState,
  ids,
  setState,
  state,
  swipeLeft,
  swipeLeftTransitionEnd,
  swipeRight,
  swipeRightTransitionEnd,
  swipeStart,
} from "../../src/base/internal.js";

/*
 * Real component under test: the production mixin chain used by the demos
 * (SwipeCommands + touch + trackpad) on top of the real ListBox.
 */
class AsyncSwipeCommandsList extends SwipeCommandsMixin(
  TouchSwipeMixin(TrackpadSwipeMixin(ListBox))
) {
  constructor() {
    super();
    this.leftEndCalls = 0;
    this.rightEndCalls = 0;
    /** @type {any[]} */
    this.leftEndItems = [];
    this.removeLeftItemOnEnd = true;
  }

  // @ts-ignore
  get [defaultState]() {
    return Object.assign(super[defaultState] || {}, {
      // Left swipe is the delete-style command: follow through and collapse
      // the row, then remove it from the transition-end hook.
      swipeLeftFollowsThrough: true,
      swipeLeftRemovesItem: true,
      swipeRightFollowsThrough: false,
      swipeRightRemovesItem: false,
    });
  }

  [swipeLeftTransitionEnd]() {
    this.leftEndCalls += 1;
    const item = this[state].swipeItem;
    this.leftEndItems.push(item);
    if (this.removeLeftItemOnEnd && item) {
      item.remove();
    }
  }

  [swipeRightTransitionEnd]() {
    this.rightEndCalls += 1;
  }
}

customElements.define("async-swipe-commands-test", AsyncSwipeCommandsList);

/*
 * A shadow host used to prove the request event crosses Shadow DOM boundaries.
 */
class AsyncSwipeShadowHost extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
  }
}
customElements.define("async-swipe-shadow-host", AsyncSwipeShadowHost);

// Deterministic row styling (layout still comes from the real browser).
const fixtureStyle = document.createElement("style");
fixtureStyle.textContent = `
  async-swipe-commands-test .swipe-row {
    display: block;
    height: 44px;
    line-height: 44px;
    padding: 0 12px;
    box-sizing: border-box;
    background: #ffffff;
    border-bottom: 1px solid #e6e6e6;
    font: 15px/44px -apple-system, system-ui, sans-serif;
  }
  async-swipe-commands-test.zero-duration .swipe-row,
  async-swipe-commands-test.zero-duration::part(command-container) {
    transition-duration: 0s !important;
  }
`;
document.head.appendChild(fixtureStyle);

const ROW_LABELS = ["Candidate Alpha", "Candidate Beta", "Candidate Gamma"];

const frame = () =>
  new Promise((resolve) => {
    requestAnimationFrame(() => requestAnimationFrame(() => resolve(undefined)));
  });

const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms));

function manualPromise() {
  /** @type {any} */
  let resolve;
  /** @type {any} */
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

async function waitFor(predicate, timeout = 1500) {
  const started = Date.now();
  while (Date.now() - started < timeout) {
    if (predicate()) {
      return;
    }
    await tick(20);
  }
  assert.fail("timed out waiting for condition");
}

function rowMarkup(labels = ROW_LABELS) {
  return labels
    .map(
      (label, index) =>
        `<div class="swipe-row" data-index="${index}" data-review-id="card-${index}">${label}</div>`
    )
    .join("");
}

async function createList(options = {}) {
  const { async = true, className = "", labels = ROW_LABELS, mount } = options;
  const list = new AsyncSwipeCommandsList();
  list.className = `async-swipe-fixture ${className}`;
  list.style.cssText = "position:relative;width:320px;height:260px;";
  list.asyncCommands = async;
  list.innerHTML = rowMarkup(labels);
  (mount || container).appendChild(list);
  await frame();
  await frame();
  return list;
}

/*
 * Drive the same entry points the touch/trackpad gesture mixins call.
 */
async function beginSwipe(list, index = 0, fraction = -0.6) {
  const row = list.items[index];
  const rect = row.getBoundingClientRect();
  const x = rect.left + Math.min(rect.width / 2, 120);
  const y = rect.top + rect.height / 2;
  // Mirror TouchSwipeMixin.gestureStart ordering.
  list[setState]({ swipeFraction: 0 });
  list[swipeStart](x, y);
  await frame();
  list[setState]({ swipeFraction: fraction });
  await frame();
  return { row, rect, x, y };
}

async function releaseDirection(list, direction) {
  if (direction === "left") {
    list[swipeLeft]();
  } else {
    list[swipeRight]();
  }
  // The gesture mixins clear swipeFraction right after invoking the hook.
  list[setState]({ swipeFraction: null });
  await frame();
}

function ownTransitionEnd(container, propertyName = "width") {
  container.dispatchEvent(
    new TransitionEvent("transitionend", {
      bubbles: false,
      cancelable: true,
      propertyName,
    })
  );
}

function bubbledChildTransitionEnd(container, propertyName = "width") {
  const child = document.createElement("span");
  container.appendChild(child);
  child.dispatchEvent(
    new TransitionEvent("transitionend", {
      bubbles: true,
      cancelable: true,
      propertyName,
    })
  );
  return child;
}

function ownTransitionCancel(container, propertyName = "width") {
  container.dispatchEvent(
    new TransitionEvent("transitioncancel", {
      bubbles: true,
      cancelable: true,
      propertyName,
    })
  );
}

let container;

describe("AsyncSwipeCommandsMixin", () => {
  before(() => {
    container = document.getElementById("container");
    assert.ok(container);
  });

  afterEach(() => {
    container.innerHTML = "";
  });

  it("defaults asyncCommands to false and preserves the synchronous lifecycle", async () => {
    const list = await createList({ async: false });
    assert.equal(list.asyncCommands, false);
    assert.equal(list.hasAttribute("async-commands"), false);

    let requests = 0;
    list.addEventListener("swipecommandrequest", () => {
      requests += 1;
    });

    const { row } = await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");

    assert.equal(requests, 0);
    assert.isTrue(list[state].swipeLeftCommitted);
    await frame();
    // Follow-through target for the delete-style left command.
    assert.equal(row.style.transform, "translateX(-100%)");

    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    assert.equal(list.leftEndCalls, 1);
    ownTransitionEnd(list[ids].rightCommandContainer, "height");
    await frame();
    assert.equal(list.leftEndCalls, 1);
    assert.isNull(list[state].swipeItem);

    await frame();
    assert.equal(list.items.length, 2);
  });

  it("reflects async-commands as a boolean attribute", async () => {
    const list = await createList({ async: false });
    assert.equal(list.asyncCommands, false);
    list.setAttribute("async-commands", "");
    await frame();
    assert.equal(list.asyncCommands, true);
    assert.equal(list.hasAttribute("async-commands"), true);
    list.removeAttribute("async-commands");
    await frame();
    assert.equal(list.asyncCommands, false);
  });

  it("dispatches one bubbling, composed, cancelable request with item/direction/signal/waitUntil", async () => {
    const host = new AsyncSwipeShadowHost();
    container.appendChild(host);
    const hostRoot = /** @type {ShadowRoot} */ (host.shadowRoot);
    const list = new AsyncSwipeCommandsList();
    list.style.cssText = "position:relative;width:320px;height:260px;";
    list.asyncCommands = true;
    list.innerHTML = rowMarkup();
    hostRoot.appendChild(list);
    await frame();
    await frame();

    /** @type {any} */
    let documentEvent = null;
    const onDocument = (/** @type {Event} */ event) => {
      documentEvent = event;
    };
    document.addEventListener("swipecommandrequest", onDocument);

    /** @type {any} */
    let detail = null;
    let shadowRootReceived = false;
    hostRoot.addEventListener("swipecommandrequest", () => {
      shadowRootReceived = true;
    });
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      detail = event.detail;
      // Register nothing; the request should be allowed immediately.
    });

    const { row } = await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");

    assert.ok(documentEvent, "event reaches the document across Shadow DOM");
    const received = documentEvent;
    assert.equal(received.type, "swipecommandrequest");
    assert.isTrue(received.bubbles);
    assert.isTrue(received.composed);
    assert.isTrue(received.cancelable);
    assert.isTrue(shadowRootReceived);

    assert.equal(detail.item, row);
    assert.equal(detail.direction, "left");
    assert.instanceOf(detail.signal, AbortSignal);
    assert.isFunction(detail.waitUntil);

    // waitUntil is closed after synchronous dispatch: late calls throw
    // InvalidStateError.
    let threw = null;
    try {
      detail.waitUntil(Promise.resolve());
    } catch (error) {
      threw = error;
    }
    assert.ok(threw);
    assert.equal(/** @type {Error} */ (threw).name, "InvalidStateError");

    // Zero registered promises => the command proceeds.
    await frame();
    assert.isTrue(list[state].swipeLeftCommitted);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    assert.equal(list.leftEndCalls, 1);

    document.removeEventListener("swipecommandrequest", onDocument);
  });

  it("waits for two promises resolved out of order, then fires the transition-end hook once", async () => {
    const list = await createList();
    const first = manualPromise();
    const second = manualPromise();
    /** @type {any} */
    let detail = null;
    let requestCount = 0;

    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      requestCount += 1;
      detail = event.detail;
      assert.equal(detail.direction, "left");
      detail.waitUntil(first.promise);
      detail.waitUntil(second.promise);
    });

    const { row, rect } = await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");

    assert.equal(requestCount, 1);
    assert.equal(list.swipePending, true);
    assert.isFalse(list[state].swipeLeftCommitted);
    assert.equal(list.leftEndCalls, 0);

    // The revealed command stays at the release geometry while waiting.
    assert.equal(row.style.transform, "translateX(-60%)");
    assert.closeTo(
      parseFloat(list[ids].rightCommandContainer.style.width),
      rect.width * 0.6,
      2
    );

    // Resolve the second promise first: still waiting on the first.
    second.resolve();
    await frame();
    await tick(20);
    assert.equal(list.swipePending, true);
    assert.equal(list.leftEndCalls, 0);
    assert.equal(row.style.transform, "translateX(-60%)");

    first.resolve();
    await frame();
    await tick(20);
    assert.equal(list.swipePending, false);
    assert.isTrue(list[state].swipeLeftCommitted);
    await frame();
    assert.equal(row.style.transform, "translateX(-100%)");

    const container = list[ids].rightCommandContainer;
    // A bubbled transitionend from slotted/child content must be ignored.
    bubbledChildTransitionEnd(container, "width");
    // Multiple property notifications each arrive; the hook runs once.
    ownTransitionEnd(container, "width");
    ownTransitionEnd(container, "height");
    // A later cancel/end notification must not run the hook again.
    ownTransitionCancel(container, "width");
    ownTransitionEnd(container, "width");
    await frame();

    assert.equal(list.leftEndCalls, 1);
    assert.equal(list.leftEndItems[0], row);
    await frame();
    assert.isFalse(row.isConnected, "the delete command removed the row");
    assert.deepEqual(
      list.items.map((item) => item.dataset.index),
      ["1", "2"]
    );
  });

  it("springs back on promise rejection, restores styles, and allows the next gesture", async () => {
    const list = await createList();
    const gate = manualPromise();
    const onRequest = (/** @type {any} */ event) => {
      event.detail.waitUntil(gate.promise);
    };
    list.addEventListener("swipecommandrequest", onRequest);

    const row = list.items[0];
    row.style.color = "red";
    row.style.setProperty("--review-tint", "teal");

    await beginSwipe(list, 0, -0.7);
    await releaseDirection(list, "left");
    assert.equal(list.swipePending, true);

    gate.reject(new Error("reviewer denied"));
    await frame();
    await frame();
    assert.equal(list.swipePending, false);
    assert.isFalse(list[state].swipeLeftCommitted);
    assert.equal(list.leftEndCalls, 0);

    // The rollback animation's own transition notification finalizes cleanup.
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();

    // No swipe-imposed fixed height/transform/transition remains on the row.
    assert.equal(row.style.transform, "");
    assert.equal(row.style.height, "");
    assert.equal(row.style.transition, "");
    // Unrelated inline styles and custom properties are preserved.
    assert.ok(/color/.test(row.getAttribute("style") || ""));
    assert.equal(row.style.getPropertyValue("--review-tint"), "teal");

    const right = list[ids].rightCommandContainer;
    const left = list[ids].leftCommandContainer;
    assert.equal(right.style.height, "");
    assert.equal(right.style.top, "");
    assert.equal(right.style.transition, "");
    assert.equal(parseFloat(right.style.width), 0);
    assert.equal(left.style.height, "");
    assert.equal(left.style.top, "");

    // Stray notifications after rejection never invoke hooks.
    ownTransitionEnd(right, "width");
    ownTransitionEnd(right, "height");
    assert.equal(list.leftEndCalls, 0);

    // The rejecting listener must not affect the next gesture.
    list.removeEventListener("swipecommandrequest", onRequest);

    // A fresh opposite-direction gesture is not stuck.
    const secondGate = manualPromise();
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      event.detail.waitUntil(secondGate.promise);
    });
    await beginSwipe(list, 1, 0.6);
    await releaseDirection(list, "right");
    assert.equal(list.swipePending, true);
    assert.equal(list.rightEndCalls, 0);
    secondGate.resolve();
    await frame();
    await tick(20);
    assert.isTrue(list[state].swipeRightCommitted);
    ownTransitionEnd(list[ids].leftCommandContainer, "width");
    await frame();
    assert.equal(list.rightEndCalls, 1);
  });

  it("springs back immediately when preventDefault is called", async () => {
    const list = await createList();
    list.addEventListener("swipecommandrequest", (event) => {
      event.preventDefault();
    });

    const row = list.items[0];
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");

    await frame();
    assert.equal(list.swipePending, false);
    assert.isFalse(list[state].swipeLeftCommitted);
    assert.equal(list.leftEndCalls, 0);

    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(row.style.transform, "");
    assert.equal(list.leftEndCalls, 0);
  });

  it("ignores a new touch/trackpad commit while an operation is pending", async () => {
    const list = await createList();
    const gate = manualPromise();
    const details = [];
    let requestCount = 0;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      requestCount += 1;
      details.push(event.detail);
      event.detail.waitUntil(gate.promise);
    });

    const rowA = list.items[0];
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(requestCount, 1);
    assert.equal(details[0].item, rowA);
    assert.equal(list.swipePending, true);

    // A second gesture starts on another row and drags further.
    const rowB = list.items[1];
    const rectB = rowB.getBoundingClientRect();
    list[setState]({ swipeFraction: 0 });
    list[swipeStart](rectB.left + 20, rectB.top + rectB.height / 2);
    await frame();
    list[setState]({ swipeFraction: -0.9 });
    await frame();
    await releaseDirection(list, "left");

    // Only the original request exists; the pending row keeps its geometry and
    // the second row was never transformed.
    assert.equal(requestCount, 1);
    assert.equal(details.length, 1);
    assert.equal(details[0].item, rowA);
    assert.equal(rowA.style.transform, "translateX(-60%)");
    assert.equal(rowB.style.transform, "");
    assert.equal(list.swipePending, true);

    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(list.leftEndCalls, 1);
  });

  it("continues operating on the same element after the default slot is reordered", async () => {
    const list = await createList();
    const gate = manualPromise();
    /** @type {any} */
    let requestedItem = null;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      requestedItem = event.detail.item;
      event.detail.waitUntil(gate.promise);
    });

    const [rowA, rowB, rowC] = list.items;
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(requestedItem, rowA);

    // Reorder the default slot: move A to the end.
    list.appendChild(rowA);
    await frame();
    await frame();
    assert.deepEqual(
      list.items.map((item) => item.dataset.index),
      ["1", "2", "0"]
    );
    assert.equal(list.swipePending, true);

    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    await frame();

    assert.equal(list.leftEndCalls, 1);
    assert.equal(list.leftEndItems[0], rowA);
    assert.isFalse(rowA.isConnected);
    assert.deepEqual(
      list.items.map((item) => item.dataset.index),
      ["1", "2"]
    );
    // The other rows remain in their new DOM order.
    assert.equal(list.items[0], rowB);
    assert.equal(list.items[1], rowC);
  });

  it("aborts the signal and ends the operation when the item moves to a command slot", async () => {
    const list = await createList();
    const gate = manualPromise();
    /** @type {AbortSignal[]} */
    const signals = [];
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      signals.push(event.detail.signal);
      event.detail.waitUntil(gate.promise);
    });

    const row = list.items[1];
    await beginSwipe(list, 1, 0.6);
    await releaseDirection(list, "right");
    assert.equal(list.swipePending, true);
    assert.equal(signals[0].aborted, false);

    // Re-project the row into the left command slot.
    row.setAttribute("slot", "leftCommand");
    await frame();
    await frame();

    assert.equal(signals[0].aborted, true);
    assert.equal(list.swipePending, false);
    assert.equal(list.rightEndCalls, 0);

    const transformWhileTransferred = row.style.transform;
    // A late fulfillment and late animation event must not call hooks or
    // modify the node under its new ownership.
    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].leftCommandContainer, "width");
    await frame();
    assert.equal(list.rightEndCalls, 0);
    assert.equal(row.style.transform, transformWhileTransferred);

    const leftSlot = /** @type {HTMLSlotElement} */ (
      list[ids].leftCommandSlot
    );
    assert.include(Array.from(leftSlot.assignedElements()), row);
  });

  it("aborts the signal when the item moves to another list", async () => {
    const list = await createList();
    const other = await createList({
      labels: ["Other One", "Other Two"],
      className: "other-list",
    });

    const gate = manualPromise();
    /** @type {any} */
    let signal = null;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      signal = event.detail.signal;
      event.detail.waitUntil(gate.promise);
    });

    const row = list.items[0];
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(list.swipePending, true);

    other.appendChild(row);
    await frame();
    await frame();

    assert.ok(signal);
    assert.equal(signal.aborted, true);
    assert.equal(list.swipePending, false);

    // A late rejection is ignored.
    gate.reject(new Error("late rejection"));
    await frame();
    await tick(20);
    assert.equal(list.leftEndCalls, 0);
    assert.ok(other[state].items.indexOf(row) !== -1);
  });

  it("aborts the signal when the swiped item is deleted while waiting", async () => {
    const list = await createList();
    const gate = manualPromise();
    /** @type {any} */
    let signal = null;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      signal = event.detail.signal;
      event.detail.waitUntil(gate.promise);
    });

    const row = list.items[0];
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(list.swipePending, true);

    row.remove();
    await frame();
    await frame();

    assert.equal(signal.aborted, true);
    assert.equal(list.swipePending, false);

    // Late settlement and animation events must not run the command hooks.
    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(list.leftEndCalls, 0);

    // The list remains usable for a fresh swipe on another row.
    const nextGate = manualPromise();
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      event.detail.waitUntil(nextGate.promise);
    });
    await beginSwipe(list, 0, 0.6);
    await releaseDirection(list, "right");
    assert.equal(list.swipePending, true);
    nextGate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].leftCommandContainer, "width");
    await frame();
    assert.equal(list.rightEndCalls, 1);
  });

  it("aborts on host disconnect and starts a fresh swipe after reconnect", async () => {
    const list = await createList();
    const gate = manualPromise();
    /** @type {any} */
    let signal = null;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      signal = event.detail.signal;
      event.detail.waitUntil(gate.promise);
    });

    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(list.swipePending, true);

    list.remove();
    await frame();
    assert.ok(signal);
    assert.equal(signal.aborted, true);
    assert.equal(list.swipePending, false);

    // Late settlement after disconnect is a no-op.
    gate.resolve();
    await frame();
    await tick(20);
    assert.equal(list.leftEndCalls, 0);

    // Reconnect the same element; a brand-new swipe lifecycle works.
    container.appendChild(list);
    await frame();
    await frame();
    assert.isTrue(list.isConnected);

    let secondRequests = 0;
    const secondGate = manualPromise();
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      secondRequests += 1;
      event.detail.waitUntil(secondGate.promise);
    });

    const row = list.items[0];
    assert.ok(row);
    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    assert.equal(secondRequests, 1);
    assert.equal(list.swipePending, true);

    secondGate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(list.leftEndCalls, 1);
  });

  it("finishes multi-property animations once and falls back when zero-duration sends no event", async () => {
    const list = await createList({ className: "zero-duration" });
    list.removeLeftItemOnEnd = false;
    const gate = manualPromise();
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      event.detail.waitUntil(gate.promise);
    });

    await beginSwipe(list, 0, -0.6);
    await releaseDirection(list, "left");
    gate.resolve();
    await frame();
    await tick(20);

    // No transitionend is dispatched for this first gesture; the fallback
    // completes the lifecycle after the (zero/short) animation window.
    await waitFor(() => list.leftEndCalls === 1);
    assert.equal(list.leftEndCalls, 1);
    assert.equal(list.swipePending, false);

    // The next (right-direction) gesture is not stuck and also completes via
    // the fallback if no notification arrives.
    const rightGate = manualPromise();
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      event.detail.waitUntil(rightGate.promise);
    });
    await beginSwipe(list, 1, 0.6);
    await releaseDirection(list, "right");
    assert.equal(list.swipePending, true);
    rightGate.resolve();
    await waitFor(() => list.rightEndCalls === 1);
    assert.equal(list.rightEndCalls, 1);
    assert.equal(list.swipePending, false);
  });

  it("drives the request from real touch events without hijacking vertical scrolling", async () => {
    const manyLabels = Array.from({ length: 14 }, (_, index) => `Row ${index + 1}`);
    const list = await createList({ labels: manyLabels });
    const scroller = list[ids].container;
    assert.ok(scroller);
    // The list is tall enough to scroll vertically in a real layout.
    if (scroller.scrollHeight > scroller.clientHeight) {
      scroller.scrollTop = 42;
      assert.equal(scroller.scrollTop, 42);
      scroller.scrollTop = 0;
    }

    /** @type {any} */
    let gate = manualPromise();
    let requests = 0;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      requests += 1;
      event.detail.waitUntil(gate.promise);
    });

    const row = list.items[0];
    const rect = row.getBoundingClientRect();
    const x = rect.left + 40;
    const y = rect.top + rect.height / 2;

    const dispatchTouch = (type, clientX, clientY, withTouches) => {
      const touch = new Touch({
        identifier: 1,
        target: row,
        clientX,
        clientY,
      });
      const event = new TouchEvent(type, {
        bubbles: true,
        cancelable: true,
        touches: withTouches ? [touch] : [],
        targetTouches: withTouches ? [touch] : [],
        changedTouches: [touch],
      });
      list.dispatchEvent(event);
      return event;
    };

    // Vertical-dominant sequence: the swipe mixin must decline so native
    // vertical scrolling keeps working and no request is raised.
    dispatchTouch("touchstart", x, y, true);
    await tick(16);
    const verticalMove = dispatchTouch("touchmove", x, y + 36, true);
    await frame();
    assert.isFalse(verticalMove.defaultPrevented);
    dispatchTouch("touchend", x, y + 36, false);
    await frame();
    assert.equal(requests, 0);

    // Horizontal sequence on the same list reaches the commit condition and
    // goes through the async request.
    dispatchTouch("touchstart", x, y, true);
    await tick(16);
    dispatchTouch("touchmove", x - 60, y, true);
    await tick(16);
    const horizontalMove = dispatchTouch("touchmove", x - 210, y, true);
    await frame();
    assert.isTrue(horizontalMove.defaultPrevented);
    dispatchTouch("touchend", x - 210, y, false);
    await frame();
    assert.equal(requests, 1);
    assert.equal(list.swipePending, true);

    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(list.leftEndCalls, 1);
  });

  it("drives the request from real trackpad wheel events", async () => {
    const list = await createList();
    const gate = manualPromise();
    let requests = 0;
    /** @type {any} */
    let detail = null;
    list.addEventListener("swipecommandrequest", (/** @type {any} */ event) => {
      requests += 1;
      detail = event.detail;
      event.detail.waitUntil(gate.promise);
    });

    const row = list.items[0];
    const rect = row.getBoundingClientRect();
    const event = new WheelEvent("wheel", {
      bubbles: true,
      cancelable: true,
      deltaX: 260,
      deltaY: 0,
      clientX: rect.left + 80,
      clientY: rect.top + rect.height / 2,
    });
    list.dispatchEvent(event);
    assert.isTrue(event.defaultPrevented);

    // The trackpad mixin commits after its wheel idle timeout.
    await tick(200);
    assert.equal(requests, 1);
    assert.ok(detail);
    assert.equal(detail.direction, "left");
    assert.equal(list.swipePending, true);

    gate.resolve();
    await frame();
    await tick(20);
    ownTransitionEnd(list[ids].rightCommandContainer, "width");
    await frame();
    assert.equal(list.leftEndCalls, 1);
  });
});
