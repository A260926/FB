import { fragmentFrom } from "../core/htmlLiterals.js";
import ReactiveElement from "../core/ReactiveElement.js"; // eslint-disable-line no-unused-vars
import {
  contentSlot,
  defaultState,
  firstRender,
  ids,
  render,
  rendered,
  setState,
  state,
  swipeLeft,
  swipeLeftTransitionEnd,
  swipeRight,
  swipeRightTransitionEnd,
  swipeStart,
  template,
} from "./internal.js";

/**
 * Name of the event dispatched when an async swipe command needs confirmation.
 *
 * The event bubbles and crosses Shadow DOM boundaries so that an application
 * listening on the host or any ancestor can decide whether the command should
 * proceed. Listeners may register promises with `detail.waitUntil(promise)`
 * synchronously during dispatch. The command proceeds only once every
 * registered promise fulfills; rejection or `preventDefault()` springs the
 * row back without invoking the commit or transition-end hooks.
 *
 * The event is a `CustomEvent` whose `detail` is a `SwipeCommandRequestDetail`.
 *
 * @event swipecommandrequest
 * @bubbles
 * @composed
 * @cancelable
 */
const swipeCommandRequestEvent = "swipecommandrequest";

// The duration used for the settle/follow-through transitions applied by this
// mixin. Keep in sync with the transition strings in renderSettlingGeometry.
const commandTransitionMs = 250;

// How long to wait for a transitionend/transitioncancel notification before
// completing the lifecycle anyway. This keeps zero-duration transitions,
// disabled effects, or missing notifications from blocking the next gesture.
const completionFallbackMs = commandTransitionMs + 180;

/** @type {any} */
const asyncOperationKey = Symbol("swipeAsyncOperation");
/** @type {any} */
const mutationObserverKey = Symbol("swipeMutationObserver");
/** @type {any} */
const styleSnapshotKey = Symbol("swipeStyleSnapshot");
/** @type {any} */
const lastFractionKey = Symbol("swipeLastFraction");

const itemStyleProperties = ["height", "transform", "transition"];
const containerStyleProperties = ["height", "top", "width", "transition"];

let operationSequence = 0;

/**
 * Reveals commands behind list items when the user swipes left or right
 *
 * Set `asyncCommands` to true to opt into an asynchronous confirmation flow.
 * When a swipe reaches its commit condition and the gesture ends, the mixin
 * dispatches a cancelable, bubbling, composed `swipecommandrequest` event
 * instead of immediately committing the command. The event's detail provides
 * the original `item`, the `direction` (`"left"` or `"right"`), an
 * `AbortSignal` (`signal`), and a `waitUntil(promise)` function. Promises may
 * only be registered while the event is being dispatched; later calls throw
 * an `InvalidStateError`. The command proceeds after all registered promises
 * fulfill; any rejection or `preventDefault()` rolls the row back.
 *
 * @module SwipeCommandsMixin
 * @param {Constructor<ReactiveElement>} Base
 * @part {div} command-container - the left and right containers for the
 * commands
 * @part {div} left-command-container - left container for commands
 * @part {div} right-command-container - right container for commands
 */
export default function SwipeCommandsMixin(Base) {
  // The class prototype added by the mixin.
  return class SwipeCommands extends Base {
    // @ts-ignore
    get [defaultState]() {
      return Object.assign(super[defaultState] || {}, {
        asyncCommands: false,
        swipeLeftCommitted: false,
        swipeLeftFollowsThrough: false,
        swipeLeftRemovesItem: false,
        swipePending: false,
        swipePendingDirection: null,
        swipePendingFraction: null,
        swipeRightCommitted: false,
        swipeRightFollowsThrough: false,
        swipeRightRemovesItem: false,
      });
    }

    /**
     * Whether swipe commands require asynchronous confirmation via the
     * `swipecommandrequest` event. Defaults to false, preserving the original
     * synchronous behavior.
     *
     * This is a boolean property reflected to the `async-commands` attribute.
     *
     * @type {boolean}
     * @default false
     */
    get asyncCommands() {
      return this[state].asyncCommands === true;
    }
    set asyncCommands(value) {
      this[setState]({ asyncCommands: coerceBoolean(value) });
    }

    /**
     * True while an asynchronous swipe command is waiting for listeners to
     * settle the promises registered through `swipecommandrequest`'s
     * `waitUntil`. Read-only; the value is managed by the mixin.
     *
     * @type {boolean}
     * @readonly
     */
    get swipePending() {
      return Boolean(this[state] && this[state].swipePending);
    }

    [render](/** @type {ChangedFlags} */ changed) {
      super[render](changed);

      if (this[firstRender]) {
        installLifecycleListeners(this);
      }

      if (
        changed.enableEffects ||
        changed.swipeItem ||
        changed.swipeFraction ||
        changed.swipePending
      ) {
        renderSwipeGeometry(this);
      }
    }

    [rendered](/** @type {ChangedFlags} */ changed) {
      if (super[rendered]) {
        super[rendered](changed);
      }

      if (changed.asyncCommands) {
        // Reflect the property to the corresponding boolean attribute so that
        // CSS and consumers can observe the mode.
        this.toggleAttribute("async-commands", this.asyncCommands);
      }

      // Vibrate if the user is currently swiping and has just triggered a change
      // in the commit-ability of a command.
      if (
        (changed.swipeLeftWillCommit || changed.swipeRightWillCommit) &&
        "vibrate" in navigator &&
        this[state].swipeFraction !== null
      ) {
        navigator.vibrate(5);
      }
    }

    // If the user swipes left, we need to keep track of that fact -- we may
    // want to wait until after the animated swipe transition has completed to
    // do work, and by that point the original swipe state will have been reset.
    [swipeLeft]() {
      const superSwipeLeft = super[swipeLeft];
      if (this[state].asyncCommands) {
        beginAsyncCommit(this, "left", () => {
          if (superSwipeLeft) {
            superSwipeLeft.call(this);
          }
        });
        return;
      }
      if (superSwipeLeft) {
        superSwipeLeft.call(this);
      }
      this[setState]({
        swipeLeftCommitted: true,
      });
    }

    // See note for swipeLeft.
    [swipeRight]() {
      const superSwipeRight = super[swipeRight];
      if (this[state].asyncCommands) {
        beginAsyncCommit(this, "right", () => {
          if (superSwipeRight) {
            superSwipeRight.call(this);
          }
        });
        return;
      }
      if (superSwipeRight) {
        superSwipeRight.call(this);
      }
      this[setState]({
        swipeRightCommitted: true,
      });
    }

    [swipeStart](clientX, clientY) {
      if (super[swipeStart]) {
        super[swipeStart](clientX, clientY);
      }
      // Determine which item is being swiped given the starting Y coordinate.
      const swipeItem = getItemAtY(this[state].items, clientY);
      if (swipeItem) {
        // Remember the item's and command containers' inline styles before the
        // swipe overwrites them, so a rejection/abort can restore exactly what
        // was there (including unrelated inline styles).
        this[styleSnapshotKey] = captureStyleSnapshot(
          /** @type {HTMLElement} */ (swipeItem),
          this[ids]
        );
        this[setState]({ swipeItem });
      }
    }

    disconnectedCallback() {
      if (super.disconnectedCallback) {
        super.disconnectedCallback();
      }
      // If the host is detached while an async confirmation is in flight, the
      // old operation is dead: abort its signal and release the lifecycle.
      abortAsyncOperation(this);
    }

    get [template]() {
      const result = super[template];
      result.content.append(
        fragmentFrom.html`
          <style>
            ::slotted(*) {
              box-sizing: border-box;
              will-change: transform;
            }

            ::slotted(.unread) {
              font-weight: bold;
            }

            [part~="command-container"] {
              display: flex;
              overflow: hidden;
              position: absolute;
              width: 0;
              will-change: width;
            }

            [part~="command-container"] ::slotted(*),
            [part~="command-container"] slot > * {
              flex: 1;
            }

            [part~="left-command-container"] {
              left: 0;
            }

            [part~="right-command-container"] {
              right: 0;
            }
          </style>
          <div
            id="leftCommandContainer"
            part="command-container left-command-container"
          >
            <slot id="leftCommandSlot" name="leftCommand"></slot>
          </div>
          <div
            id="rightCommandContainer"
            part="command-container right-command-container"
          >
            <slot id="rightCommandSlot" name="rightCommand"></slot>
          </div>
        `
      );
      return result;
    }
  };
}

/**
 * Coerce a property/attribute value to a boolean, matching HTML boolean
 * attribute semantics for the `async-commands` attribute.
 *
 * @private
 * @param {boolean|string|null|undefined} value
 * @returns {boolean}
 */
function coerceBoolean(value) {
  if (typeof value === "boolean") {
    return value;
  }
  if (value === null || value === undefined) {
    return false;
  }
  if (typeof value === "number") {
    return value !== 0;
  }
  const normalized = String(value).trim().toLowerCase();
  return (
    normalized === "" ||
    normalized === "true" ||
    normalized === "1" ||
    normalized === "async-commands" ||
    normalized === "asynccommands"
  );
}

/**
 * Install the transition lifecycle listeners and the projection observer once
 * for the component instance.
 *
 * @private
 * @param {any} element
 */
function installLifecycleListeners(element) {
  const { leftCommandContainer, rightCommandContainer } = element[ids];

  // A swipe left reveals the RIGHT command container; its transition end is
  // the completion signal for the left-direction command.
  rightCommandContainer.addEventListener("transitionend", (event) => {
    handleContainerTransitionEnd(element, "left", event);
  });
  leftCommandContainer.addEventListener("transitionend", (event) => {
    handleContainerTransitionEnd(element, "right", event);
  });

  rightCommandContainer.addEventListener("transitioncancel", (event) => {
    handleContainerTransitionCancel(element, "left", event);
  });
  leftCommandContainer.addEventListener("transitioncancel", (event) => {
    handleContainerTransitionCancel(element, "right", event);
  });

  // Watch the projected default slot for structural changes that invalidate
  // an in-flight confirmation (item removed, reordered? no -- reorder keeps
  // the same element; transfer to a named command slot or another list does
  // not). The validity check itself decides what matters.
  if (typeof MutationObserver !== "undefined") {
    const observer = new MutationObserver(() => {
      checkAsyncOperationValidity(element);
    });
    observer.observe(element, {
      attributes: true,
      attributeFilter: ["slot"],
      childList: true,
      subtree: true,
    });
    element[mutationObserverKey] = observer;
  }
}

/**
 * Render the swipe geometry for the current state, giving the pending async
 * confirmation precedence so the revealed command stays put while waiting.
 *
 * @private
 * @param {any} element
 */
function renderSwipeGeometry(element) {
  const currentState = element[state];
  const { swipeItem, swipeFraction } = currentState;

  const operation = element[asyncOperationKey];
  if (
    currentState.swipePending &&
    operation &&
    operation.phase === "pending" &&
    operation.item
  ) {
    // Hold the geometry captured at release time. Any newer touch/trackpad
    // input must not move this operation's row.
    applyRevealedGeometry(element, operation.item, operation.fraction);
    return;
  }

  if (swipeFraction !== null) {
    // Remember the latest fraction for trackpad timeouts, which reset
    // swipeFraction before invoking the commit hook.
    element[lastFractionKey] = swipeFraction;
    applyRevealedGeometry(element, swipeItem, swipeFraction);
    return;
  }

  if (swipeItem) {
    renderSettlingGeometry(element, swipeItem);
    return;
  }

  resetCommandContainers(element);
}

/**
 * Apply the live dragging/revealed geometry for a swipe fraction.
 *
 * @private
 * @param {any} element
 * @param {HTMLElement} swipeItem
 * @param {number} swipeFraction
 */
function applyRevealedGeometry(element, swipeItem, swipeFraction) {
  const { leftCommandContainer, rightCommandContainer } = element[ids];
  if (!swipeItem) {
    return;
  }

  const translation = swipeFraction * 100;

  // Get client rect of item using getBoundingClientRect so that we
  // get more precise fractional dimensions.
  const itemRect = swipeItem.getBoundingClientRect();

  // Subtract off the top of our offsetParent to effectively calculate
  // more accurate offsetTop.
  const offsetParent = swipeItem.offsetParent;
  const offsetTop = offsetParent
    ? offsetParent.getBoundingClientRect().top
    : 0;
  const itemTop = itemRect.top - offsetTop;

  const commandWidth = Math.min(Math.abs(swipeFraction), 1) * itemRect.width;

  rightCommandContainer.style.transition = "";
  if (swipeFraction < 0) {
    // Swiping left: show right command container.
    Object.assign(rightCommandContainer.style, {
      height: `${itemRect.height}px`,
      top: `${itemTop}px`,
      width: `${commandWidth}px`,
    });
  } else {
    rightCommandContainer.style.width = "0";
  }

  leftCommandContainer.style.transition = "";
  if (swipeFraction > 0) {
    // Swiping right: show left command container.
    Object.assign(leftCommandContainer.style, {
      height: `${itemRect.height}px`,
      top: `${itemTop}px`,
      width: `${commandWidth}px`,
    });
  } else {
    leftCommandContainer.style.width = "0";
  }

  Object.assign(swipeItem.style, {
    height: `${itemRect.height}px`,
    transform: `translateX(${translation}%)`,
    transition: "",
  });
}

/**
 * Render the post-release geometry: animate to the follow-through target (or
 * back to the neutral position) once a commit has been recorded.
 *
 * @private
 * @param {any} element
 * @param {HTMLElement} swipeItem
 */
function renderSettlingGeometry(element, swipeItem) {
  const {
    swipeLeftCommitted,
    swipeLeftFollowsThrough,
    swipeLeftRemovesItem,
    swipeRightCommitted,
    swipeRightFollowsThrough,
    swipeRightRemovesItem,
  } = element[state];
  const { leftCommandContainer, rightCommandContainer } = element[ids];

  const followThroughLeft = swipeLeftCommitted && swipeLeftFollowsThrough;
  const followThroughRight = swipeRightCommitted && swipeRightFollowsThrough;
  const containerTransition = "height 0.25s, width 0.25s";
  Object.assign(leftCommandContainer.style, {
    transition: containerTransition,
    width: followThroughRight ? "100%" : "0",
  });
  Object.assign(rightCommandContainer.style, {
    transition: containerTransition,
    width: followThroughLeft ? "100%" : "0",
  });
  const translation = followThroughLeft
    ? "-100%"
    : followThroughRight
    ? "100%"
    : "0";
  if (swipeLeftCommitted && swipeLeftRemovesItem) {
    rightCommandContainer.style.height = "0";
  }
  if (swipeRightCommitted && swipeRightRemovesItem) {
    leftCommandContainer.style.height = "0";
  }
  const height =
    (swipeLeftCommitted && swipeLeftRemovesItem) ||
    (swipeRightCommitted && swipeRightRemovesItem)
      ? "0"
      : "";
  Object.assign(swipeItem.style, {
    height,
    transform: `translateX(${translation})`,
    transition: "height 0.25s, transform 0.25s",
  });
}

/**
 * Reset both command containers to their neutral inline state.
 *
 * @private
 * @param {any} element
 */
function resetCommandContainers(element) {
  const { leftCommandContainer, rightCommandContainer } = element[ids];
  Object.assign(leftCommandContainer.style, {
    height: "",
    top: "",
    transition: "",
    width: "0",
  });
  Object.assign(rightCommandContainer.style, {
    height: "",
    top: "",
    transition: "",
    width: "0",
  });
}

/**
 * Capture the inline style values this mixin may overwrite for one gesture.
 *
 * @private
 * @param {HTMLElement} item
 * @param {any} ids
 * @returns {SwipeStyleSnapshot}
 */
function captureStyleSnapshot(item, ids) {
  return {
    item: snapshotStyles(item, itemStyleProperties),
    left: snapshotStyles(ids.leftCommandContainer, containerStyleProperties),
    right: snapshotStyles(ids.rightCommandContainer, containerStyleProperties),
  };
}

/**
 * @private
 * @param {HTMLElement} element
 * @param {string[]} properties
 * @returns {IndexedObject<string>}
 */
function snapshotStyles(element, properties) {
  /** @type {IndexedObject<string>} */ const snapshot = {};
  for (const property of properties) {
    snapshot[property] = element.style.getPropertyValue(property);
  }
  return snapshot;
}

/**
 * @private
 * @param {HTMLElement} element
 * @param {IndexedObject<string>} snapshot
 */
function restoreStyles(element, snapshot) {
  if (!element || !snapshot) {
    return;
  }
  for (const property of Object.keys(snapshot)) {
    element.style.setProperty(property, snapshot[property]);
  }
}

/**
 * Begin an asynchronous confirmation for a committed swipe direction.
 *
 * Dispatches the `swipecommandrequest` event synchronously, collects promises
 * registered through `detail.waitUntil`, and drives the lifecycle through
 * approval or rejection.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 * @param {() => void} callSuperCommit - invokes the original direction hook
 * chain (the mixin's synchronous commit body) once approved
 */
function beginAsyncCommit(element, direction, callSuperCommit) {
  const current = element[asyncOperationKey];
  if (current && !current.finalized) {
    // A new touch/trackpad gesture while an operation is pending (or still
    // finishing) must not replace the in-flight operation.
    return;
  }

  const currentState = element[state];
  const item = currentState.swipeItem;
  if (!item) {
    return;
  }

  const fraction =
    currentState.swipeFraction !== null &&
    currentState.swipeFraction !== undefined
      ? currentState.swipeFraction
      : element[lastFractionKey] !== undefined &&
        element[lastFractionKey] !== null
      ? element[lastFractionKey]
      : direction === "left"
      ? -0.5
      : 0.5;

  const snapshot =
    element[styleSnapshotKey] || captureStyleSnapshot(item, element[ids]);

  const controller = new AbortController();
  /** @type {SwipeOperation} */
  const operation = {
    id: ++operationSequence,
    direction,
    item,
    fraction,
    phase: "pending",
    finalized: false,
    accepting: true,
    hookCalled: false,
    controller,
    signal: controller.signal,
    promises: [],
    timer: null,
    snapshot,
    callSuperCommit,
  };
  element[asyncOperationKey] = operation;

  // Expose pending state before listeners run so listeners can observe it.
  element[setState]({
    swipePending: true,
    swipePendingDirection: direction,
    swipePendingFraction: fraction,
  });

  /** @type {SwipeCommandRequestDetail} */
  const detail = {
    item,
    direction,
    signal: operation.signal,
    waitUntil(promise) {
      if (!operation.accepting || operation.finalized) {
        throw createInvalidStateError(
          "swipecommandrequest detail.waitUntil() may only be called synchronously while the swipecommandrequest event is being dispatched."
        );
      }
      operation.promises.push(Promise.resolve(promise));
    },
  };

  const event = new CustomEvent(swipeCommandRequestEvent, {
    bubbles: true,
    composed: true,
    cancelable: true,
    detail,
  });
  element.dispatchEvent(event);

  // The synchronous dispatch window is closed: any later waitUntil call is
  // an InvalidStateError.
  operation.accepting = false;

  if (event.defaultPrevented) {
    // A listener canceled the request: roll back without waiting.
    operation.promises.forEach((promise) => promise.catch(() => {}));
    rejectAsyncOperation(element, operation);
    return;
  }

  if (operation.promises.length === 0) {
    // No listener registered work: allow the command immediately.
    approveAsyncOperation(element, operation);
    return;
  }

  Promise.all(operation.promises).then(
    () => {
      if (operation.finalized) {
        return;
      }
      if (!isOperationItemActive(element, operation.item)) {
        abortAsyncOperation(element, operation);
        return;
      }
      approveAsyncOperation(element, operation);
    },
    () => {
      if (operation.finalized) {
        return;
      }
      rejectAsyncOperation(element, operation);
    }
  );
}

/**
 * Allow the command: run the original direction commit hook chain and enter
 * the follow-through/settle animation phase.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 */
function approveAsyncOperation(element, operation) {
  if (operation.finalized) {
    return;
  }
  operation.phase = "committing";

  const committedKey =
    operation.direction === "left"
      ? "swipeLeftCommitted"
      : "swipeRightCommitted";

  // Only now invoke the original direction hook (and the upstream chain it
  // delegates to).
  if (typeof operation.callSuperCommit === "function") {
    operation.callSuperCommit();
  }

  element[setState]({
    [committedKey]: true,
    swipePending: false,
    swipePendingDirection: null,
    swipePendingFraction: null,
    swipeFraction: null,
  });

  armCompletionFallback(element, operation);
}

/**
 * Reject the request: clear pending state and let the existing settle render
 * animate the row and command container back to neutral.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 */
function rejectAsyncOperation(element, operation) {
  if (operation.finalized) {
    return;
  }
  operation.phase = "rolling-back";
  element[setState]({
    swipePending: false,
    swipePendingDirection: null,
    swipePendingFraction: null,
    swipeFraction: null,
  });
  armCompletionFallback(element, operation);
}

/**
 * Abort an operation because its item or host is no longer valid. The signal
 * is aborted and late settlements/animation events become no-ops.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation|null} [operation]
 */
function abortAsyncOperation(element, operation) {
  const op = operation || element[asyncOperationKey];
  if (!op || op.finalized) {
    return;
  }
  op.finalized = true;
  op.phase = "aborted";
  op.accepting = false;
  clearOperationTimer(op);
  try {
    op.controller.abort();
  } catch (error) {
    // AbortController.abort does not throw for an already-aborted controller.
  }

  if (element[asyncOperationKey] === op) {
    element[asyncOperationKey] = null;
  }

  // Restore the row only while it still belongs to this list's default
  // projection. A deleted/transferred row must not be touched under its new
  // ownership. Our own command containers are always ours to reset.
  if (isOperationItemActive(element, op.item)) {
    restoreStyles(op.item, op.snapshot.item);
  }
  restoreStyles(element[ids].leftCommandContainer, op.snapshot.left);
  restoreStyles(element[ids].rightCommandContainer, op.snapshot.right);

  element[setState]({
    swipeItem: null,
    swipePending: false,
    swipePendingDirection: null,
    swipePendingFraction: null,
    swipeLeftCommitted: false,
    swipeRightCommitted: false,
    swipeFraction: null,
  });
}

/**
 * Mutation observer callback: invalidate a pending operation if its item
 * was removed, reassigned to a named command slot, or moved out of the list.
 *
 * @private
 * @param {any} element
 */
function checkAsyncOperationValidity(element) {
  const operation = element[asyncOperationKey];
  if (
    operation &&
    !operation.finalized &&
    operation.phase === "pending" &&
    !isOperationItemActive(element, operation.item)
  ) {
    abortAsyncOperation(element, operation);
  }
}

/**
 * Return true if the operation's item is still the same element projected into
 * this list's default slot.
 *
 * @private
 * @param {any} element
 * @param {HTMLElement} item
 * @returns {boolean}
 */
function isOperationItemActive(element, item) {
  if (!item || !item.isConnected) {
    return false;
  }
  // Explicitly reassigned to a named slot (e.g. a command slot).
  if (typeof item.getAttribute === "function" && item.getAttribute("slot")) {
    return false;
  }
  // Moved to another list/host, or appended directly into a shadow container.
  if (typeof element.contains === "function" && !element.contains(item)) {
    return false;
  }
  const defaultSlot = element[contentSlot];
  if (defaultSlot && typeof defaultSlot.assignedNodes === "function") {
    const assigned = defaultSlot.assignedNodes({ flatten: true });
    if (Array.prototype.indexOf.call(assigned, item) === -1) {
      return false;
    }
  }
  return true;
}

/**
 * Handle a transitionend on a command container.
 *
 * `direction` is the command direction revealed by that container: the left
 * container serves `right`, the right container serves `left`.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 * @param {TransitionEvent} event
 */
function handleContainerTransitionEnd(element, direction, event) {
  const container = getCommandContainer(element, direction);
  // Ignore transitionend events bubbling up from slotted child content.
  if (event.target !== container) {
    return;
  }

  const operation = element[asyncOperationKey];
  if (operation && !operation.finalized && operation.direction === direction) {
    if (operation.phase === "committing") {
      completeCommittedOperation(element, operation);
      return;
    }
    if (operation.phase === "rolling-back") {
      completeRollbackOperation(element, operation);
      return;
    }
    // Pending holds transitions disabled; nothing to finalize.
    return;
  }

  // Synchronous mode (or an untracked sub-threshold cancel): preserve the
  // original transitionend behavior exactly.
  legacyTransitionEnd(element, direction);
}

/**
 * Handle a transitioncancel on a command container. A canceled animation must
 * not leave the lifecycle stuck or cause duplicate hook calls.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 * @param {TransitionEvent} event
 */
function handleContainerTransitionCancel(element, direction, event) {
  const container = getCommandContainer(element, direction);
  if (event.target !== container) {
    return;
  }

  const operation = element[asyncOperationKey];
  if (operation && !operation.finalized && operation.direction === direction) {
    clearOperationTimer(operation);
    if (operation.phase === "committing") {
      // The follow-through was interrupted; release the lifecycle without
      // invoking the transition-end command hook (the animation never ended).
      finalizeCommittedReset(element, operation, false);
    } else if (operation.phase === "rolling-back") {
      completeRollbackOperation(element, operation);
    }
  }
}

/**
 * Run the transition-end hook exactly once and finish a committed operation.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 */
function completeCommittedOperation(element, operation) {
  if (operation.hookCalled) {
    return;
  }
  operation.hookCalled = true;
  clearOperationTimer(operation);
  invokeTransitionEndHook(element, operation.direction);
  finalizeCommittedReset(element, operation, true);
}

/**
 * Shared committed-operation finalization: clear the current operation and
 * apply the upstream state reset, optionally removing swipe residue styles.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 * @param {boolean} restoreItemStyles
 */
function finalizeCommittedReset(element, operation, restoreItemStyles) {
  if (operation.finalized) {
    return;
  }
  operation.finalized = true;
  operation.phase = "done";
  clearOperationTimer(operation);
  if (element[asyncOperationKey] === operation) {
    element[asyncOperationKey] = null;
  }

  const committedKey =
    operation.direction === "left"
      ? "swipeLeftCommitted"
      : "swipeRightCommitted";
  element[setState]({
    swipeItem: null,
    [committedKey]: false,
  });

  const followsThrough =
    operation.direction === "left"
      ? element[state].swipeLeftFollowsThrough
      : element[state].swipeRightFollowsThrough;

  if (restoreItemStyles && !followsThrough && isOperationItemActive(element, operation.item)) {
    // A non-follow-through commit animates the row back to rest; drop the
    // swipe-imposed transform/height/transition so no residue remains.
    restoreStyles(operation.item, operation.snapshot.item);
  }
  // Always restore the containers' pre-swipe inline geometry (clearing the
  // per-item top as well). The reactive reset render applies the same neutral
  // targets on the next render.
  restoreStyles(
    getCommandContainer(element, operation.direction),
    operation.direction === "left"
      ? operation.snapshot.right
      : operation.snapshot.left
  );
  restoreStyles(
    getCommandContainer(element, oppositeDirection(operation.direction)),
    operation.direction === "left"
      ? operation.snapshot.left
      : operation.snapshot.right
  );
}

/**
 * Finish a rejected rollback: restore the row and both containers to their
 * pre-swipe inline styles and clear swipe state.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 */
function completeRollbackOperation(element, operation) {
  if (operation.finalized) {
    return;
  }
  operation.finalized = true;
  operation.phase = "done";
  clearOperationTimer(operation);
  if (element[asyncOperationKey] === operation) {
    element[asyncOperationKey] = null;
  }

  if (isOperationItemActive(element, operation.item)) {
    restoreStyles(operation.item, operation.snapshot.item);
  }
  restoreStyles(element[ids].leftCommandContainer, operation.snapshot.left);
  restoreStyles(element[ids].rightCommandContainer, operation.snapshot.right);

  element[setState]({
    swipeItem: null,
    swipePending: false,
    swipePendingDirection: null,
    swipePendingFraction: null,
    swipeLeftCommitted: false,
    swipeRightCommitted: false,
  });
}

/**
 * Preserve the original synchronous transitionend behavior for a container.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 */
function legacyTransitionEnd(element, direction) {
  if (direction === "left") {
    if (element[state].swipeLeftCommitted && element[swipeLeftTransitionEnd]) {
      element[swipeLeftTransitionEnd]();
    }
    element[setState]({
      swipeItem: null,
      swipeLeftCommitted: false,
    });
  } else {
    if (
      element[state].swipeRightCommitted &&
      element[swipeRightTransitionEnd]
    ) {
      element[swipeRightTransitionEnd]();
    }
    element[setState]({
      swipeItem: null,
      swipeRightCommitted: false,
    });
  }
}

/**
 * Invoke the direction's transition-end hook once.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 */
function invokeTransitionEndHook(element, direction) {
  const hook =
    direction === "left" ? swipeLeftTransitionEnd : swipeRightTransitionEnd;
  if (element[hook]) {
    element[hook]();
  }
}

/**
 * Arm a fallback timer that completes the lifecycle if no terminal transition
 * notification arrives (zero-duration transitions, effects disabled, events
 * suppressed). The timer never invokes a hook twice thanks to hookCalled.
 *
 * @private
 * @param {any} element
 * @param {SwipeOperation} operation
 */
function armCompletionFallback(element, operation) {
  clearOperationTimer(operation);
  operation.timer = setTimeout(() => {
    operation.timer = null;
    if (operation.finalized) {
      return;
    }
    if (operation.phase === "committing") {
      completeCommittedOperation(element, operation);
    } else if (operation.phase === "rolling-back") {
      completeRollbackOperation(element, operation);
    }
  }, completionFallbackMs);
}

/**
 * @private
 * @param {SwipeOperation} operation
 */
function clearOperationTimer(operation) {
  if (operation.timer !== null) {
    clearTimeout(operation.timer);
    operation.timer = null;
  }
}

/**
 * Return the command container revealed by a swipe in the given direction.
 *
 * @private
 * @param {any} element
 * @param {"left"|"right"} direction
 * @returns {HTMLElement}
 */
function getCommandContainer(element, direction) {
  return direction === "left"
    ? element[ids].rightCommandContainer
    : element[ids].leftCommandContainer;
}

/**
 * @private
 * @param {"left"|"right"} direction
 * @returns {"left"|"right"}
 */
function oppositeDirection(direction) {
  return direction === "left" ? "right" : "left";
}

/**
 * Create an InvalidStateError both in browsers and in older/Node environments.
 *
 * @private
 * @param {string} message
 * @returns {Error}
 */
function createInvalidStateError(message) {
  if (typeof DOMException !== "undefined") {
    return new DOMException(message, "InvalidStateError");
  }
  const error = new Error(message);
  error.name = "InvalidStateError";
  return error;
}

/**
 * Return the index of the item spanning the indicated y coordinate, or -1 if
 * not found.
 *
 * @private
 * @param {ListItemElement[]} items
 * @param {number} y
 */
function getItemAtY(items, y) {
  return items.find((item) => {
    const itemRect = item.getBoundingClientRect();
    return itemRect.top <= y && y <= itemRect.bottom;
  });
}

/**
 * @typedef {Object} SwipeCommandRequestDetail
 * @property {HTMLElement} item - the original swiped list item
 * @property {"left"|"right"} direction - the swipe direction
 * @property {AbortSignal} signal - aborted when the operation is invalidated
 * @property {(promise: Promise<unknown>) => void} waitUntil - register a
 * confirmation promise during synchronous event dispatch
 */

/**
 * @typedef {Object} SwipeStyleSnapshot
 * @property {IndexedObject<string>} item
 * @property {IndexedObject<string>} left
 * @property {IndexedObject<string>} right
 */

/**
 * @typedef {Object} SwipeOperation
 * @property {number} id
 * @property {"left"|"right"} direction
 * @property {HTMLElement} item
 * @property {number} fraction
 * @property {"pending"|"committing"|"rolling-back"|"done"|"aborted"} phase
 * @property {boolean} finalized
 * @property {boolean} accepting
 * @property {boolean} hookCalled
 * @property {AbortController} controller
 * @property {AbortSignal} signal
 * @property {Promise<unknown>[]} promises
 * @property {ReturnType<setTimeout>|null} timer
 * @property {SwipeStyleSnapshot} snapshot
 * @property {() => void} callSuperCommit
 */
