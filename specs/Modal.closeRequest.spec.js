/* eslint-env mocha */
/*
 * Browser-driven suite for the optional asynchronous close confirmation:
 *
 *   <Modal beforeRequestClose={({ reason, event }) => boolean | Promise<boolean>} />
 *   modalRef.current.requestClose() => Promise<boolean>
 *
 * It renders two simultaneously open modals inside a real React tree in
 * ChromeHeadless, uses controllable deferred confirmation promises and real
 * close timers (closeTimeoutMS), and verifies:
 *   - rejection / false / throw cancellation and retry,
 *   - cross-entry coalescing (Escape + overlay + requestClose share one round
 *     and one promise, keeping the earliest reason/event),
 *   - external isOpen=false invalidation followed by reopen with a fresh
 *     round,
 *   - unmount cleanup with late confirmation results,
 *   - the legacy synchronous path and the existing switch / drag rules.
 */
import React from "react";
import ReactDOM from "react-dom";
import Modal from "react-modal";

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

// Run thunks sequentially; each thunk receives the previous step's resolved
// value and may return a promise.
const sequence = steps =>
  steps.reduce(
    (promise, step) => promise.then(value => step(value)),
    Promise.resolve()
  );

function assert(condition, message) {
  if (!condition) {
    throw new Error(message || "assertion failed");
  }
}

function assertEqual(actual, expected, message) {
  if (actual !== expected) {
    throw new Error(
      `${message || "assertEqual"}: expected ${String(expected)}, ` +
        `got ${String(actual)}`
    );
  }
}

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

// A controllable `beforeRequestClose` implementation. In "deferred" mode each
// call returns a fresh promise whose settlement is driven by the test.
class ConfirmController {
  constructor(label, mode) {
    this.label = label;
    this.mode = mode || "deferred";
    this.calls = [];
    this.pending = null;
  }

  beforeRequestClose = request => {
    this.calls.push(request);
    if (this.mode === "sync-true") return true;
    if (this.mode === "sync-false") return false;
    if (this.mode === "sync-throw") {
      throw new Error(`${this.label} confirmation threw`);
    }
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
    if (d) d.reject(error || new Error(`${this.label} confirmation rejected`));
  }
}

class CloseRequestHarness extends React.Component {
  constructor(props) {
    super(props);
    this.state = {
      openA: props.initialA !== false,
      openB: props.initialB !== false
    };
    this.modalA = React.createRef();
    this.modalB = React.createRef();
    this.eventsA = [];
    this.eventsB = [];
  }

  setOpen(which, open) {
    this.setState(which === "A" ? { openA: open } : { openB: open });
  }

  handleRequestClose(which) {
    return event => {
      if (which === "A") {
        this.eventsA.push(event);
        this.setState({ openA: false });
      } else {
        this.eventsB.push(event);
        this.setState({ openB: false });
      }
    };
  }

  render() {
    const { ctrlA, ctrlB, closeTimeoutMS, extraA, childrenA } = this.props;

    return (
      <div className="cr-harness">
        <button
          type="button"
          id="cr-external-close-a"
          onClick={() => this.setOpen("A", false)}
        >
          External close A
        </button>
        <button
          type="button"
          id="cr-reopen-a"
          onClick={() => this.setOpen("A", true)}
        >
          Reopen A
        </button>
        <Modal
          ref={this.modalA}
          id="cr-content-a"
          contentLabel="Close request modal A"
          isOpen={this.state.openA}
          closeTimeoutMS={closeTimeoutMS || 0}
          beforeRequestClose={ctrlA.beforeRequestClose}
          onRequestClose={this.handleRequestClose("A")}
          {...extraA}
        >
          {childrenA || (
            <div>
              <p>Editor A with unsaved content</p>
              <button type="button" id="cr-a-inner-button">
                A inner focusable
              </button>
              <button
                type="button"
                id="cr-a-close-btn"
                onClick={() => this.modalA.current.requestClose()}
              >
                Close A via ref
              </button>
            </div>
          )}
        </Modal>
        <Modal
          ref={this.modalB}
          id="cr-content-b"
          contentLabel="Close request modal B"
          isOpen={this.state.openB}
          closeTimeoutMS={closeTimeoutMS || 0}
          beforeRequestClose={ctrlB.beforeRequestClose}
          onRequestClose={this.handleRequestClose("B")}
        >
          <div>
            <p>Editor B with unsaved content</p>
            <button
              type="button"
              id="cr-b-close-btn"
              onClick={() => this.modalB.current.requestClose()}
            >
              Close B via ref
            </button>
          </div>
        </Modal>
      </div>
    );
  }
}

const contentA = () => document.getElementById("cr-content-a");
const contentB = () => document.getElementById("cr-content-b");
const overlayOf = content => content && content.parentElement;

function dispatchKeydown(el, init) {
  el.dispatchEvent(
    new KeyboardEvent(
      "keydown",
      Object.assign({ bubbles: true, cancelable: true }, init)
    )
  );
}

function dispatchClick(el) {
  el.dispatchEvent(
    new MouseEvent("click", { bubbles: true, cancelable: true })
  );
}

function dispatchMouseDown(el) {
  el.dispatchEvent(
    new MouseEvent("mousedown", { bubbles: true, cancelable: true })
  );
}

function dispatchMouseUp(el) {
  el.dispatchEvent(
    new MouseEvent("mouseup", { bubbles: true, cancelable: true })
  );
}

export default () => {
  let hosts = [];
  let unhandledRejections = [];
  const onUnhandledRejection = event => {
    unhandledRejections.push(event.reason);
  };

  const mountHarness = props => {
    const host = document.createElement("div");
    document.body.appendChild(host);
    const instance = ReactDOM.render(
      React.createElement(CloseRequestHarness, props),
      host
    );
    hosts.push(host);
    return { host, instance };
  };

  const unmountHost = host => {
    ReactDOM.unmountComponentAtNode(host);
    if (host.parentNode) host.parentNode.removeChild(host);
    hosts = hosts.filter(item => item !== host);
  };

  let appElement = null;

  before(() => {
    // Stable background element shared by every modal in this suite so the
    // aria-hidden / body-open coordination across two modals is observable.
    appElement = document.createElement("main");
    appElement.id = "cr-close-request-app";
    appElement.textContent = "Background application";
    document.body.appendChild(appElement);
    Modal.setAppElement(appElement);
    window.addEventListener("unhandledrejection", onUnhandledRejection);
  });

  after(() => {
    window.removeEventListener("unhandledrejection", onUnhandledRejection);
    if (appElement && appElement.parentNode) {
      appElement.parentNode.removeChild(appElement);
    }
  });

  afterEach(() => {
    hosts.forEach(host => {
      try {
        ReactDOM.unmountComponentAtNode(host);
      } catch (error) {
        // already unmounted by the test
      }
      if (host.parentNode) host.parentNode.removeChild(host);
    });
    hosts = [];
  });

  it("reports escape/overlay/programmatic reasons and keeps the earliest event", () => {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    const mounted = mountHarness({ ctrlA, ctrlB });
    const { instance } = mounted;

    const nativeEscape = new KeyboardEvent("keydown", {
      code: "Escape",
      keyCode: 27,
      bubbles: true,
      cancelable: true
    });

    let mergedA;
    let pB;

    return sequence([
      () => wait(0),
      () => {
        assertEqual(
          document.querySelectorAll(".ReactModal__Content").length,
          2,
          "two modals rendered"
        );
        assert(
          document.body.classList.contains("ReactModal__Body--open"),
          "body open class"
        );
        assert(
          appElement.getAttribute("aria-hidden") === "true",
          "app aria-hidden"
        );
        assert(
          contentA().contains(document.activeElement) ||
            contentB().contains(document.activeElement),
          "focus stays inside one of the open modals"
        );
      },
      () => {
        contentA().dispatchEvent(nativeEscape);
        assertEqual(ctrlA.calls.length, 1, "escape starts one confirmation");
        assertEqual(ctrlA.calls[0].reason, "escape", "reason is escape");
        assert(
          ctrlA.calls[0].event &&
            ctrlA.calls[0].event.nativeEvent === nativeEscape,
          "escape event is forwarded"
        );
      },
      () => {
        // Overlay and repeated programmatic entries merge into the round.
        dispatchClick(overlayOf(contentA()));
        const p1 = instance.modalA.current.requestClose();
        const p2 = instance.modalA.current.requestClose();
        mergedA = [p1, p2];
        assert(p1 === p2, "button entries return the same promise");
        assert(
          p1 === instance.modalA.current.portal.closeRequestRound.promise,
          "shared promise is the active round promise"
        );
        assertEqual(ctrlA.calls.length, 1, "only one confirmation call");
        assertEqual(ctrlA.calls[0].reason, "escape", "earliest reason kept");
        assert(
          ctrlA.calls[0].event.nativeEvent === nativeEscape,
          "earliest event kept"
        );
        assertEqual(
          instance.eventsA.length,
          0,
          "no notification while pending"
        );
      },
      () => {
        ctrlA.resolve(true);
        return Promise.all(mergedA);
      },
      values => {
        assertEqual(values[0], true, "merged promise 1 resolves true");
        assertEqual(values[1], true, "merged promise 2 resolves true");
        assertEqual(instance.eventsA.length, 1, "onRequestClose notified once");
        assert(
          instance.eventsA[0] === ctrlA.calls[0].event,
          "notification uses the retained earliest event"
        );
        return wait(20);
      },
      () => {
        assert(contentA() === null, "A closed after owner set isOpen false");
        assert(Boolean(contentB()), "B remains open");
        assert(
          document.body.classList.contains("ReactModal__Body--open"),
          "body class retained by B"
        );
        assert(
          appElement.getAttribute("aria-hidden") === "true",
          "aria-hidden retained by B"
        );

        // The real custom close button drives the programmatic entry (event null).
        document.getElementById("cr-b-close-btn").click();
        assertEqual(ctrlB.calls.length, 1, "B button starts confirmation");
        assertEqual(
          ctrlB.calls[0].reason,
          "programmatic",
          "B reason programmatic"
        );
        assertEqual(ctrlB.calls[0].event, null, "button entry event is null");
        pB = instance.modalB.current.requestClose();
        assert(
          pB === instance.modalB.current.portal.closeRequestRound.promise,
          "B coalesces"
        );
        ctrlB.resolve(true);
        return pB;
      },
      value => {
        assertEqual(value, true, "B requestClose resolves true");
        return wait(20);
      },
      () => {
        assert(contentB() === null, "B closed");
        assert(
          !document.body.classList.contains("ReactModal__Body--open"),
          "body class removed"
        );
        assert(
          appElement.hasAttribute("aria-hidden") === false,
          "aria-hidden removed after last modal"
        );
        assertEqual(unhandledRejections.length, 0, "no unhandled rejections");
      }
    ]);
  });

  it("rejects a confirmation, cancels the request and allows retry", () => {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    const mounted = mountHarness({ ctrlA, ctrlB });
    const { instance } = mounted;

    let firstPromise;
    return sequence([
      () => wait(0),
      () => {
        firstPromise = instance.modalA.current.requestClose();
        assertEqual(ctrlA.calls.length, 1, "confirmation started");
        ctrlA.reject(new Error("user declined"));
        return firstPromise;
      },
      value => {
        assertEqual(value, false, "rejected confirmation resolves false");
        assertEqual(instance.eventsA.length, 0, "rejection does not notify");
        assert(Boolean(contentA()), "modal stays open after rejection");
        assertEqual(ctrlA.calls.length, 1, "one confirmation attempted");
      },
      () => {
        const secondPromise = instance.modalA.current.requestClose();
        assert(
          secondPromise !== firstPromise,
          "retry creates a new round promise"
        );
        assertEqual(ctrlA.calls.length, 2, "retry starts a fresh confirmation");
        ctrlA.resolve(true);
        return secondPromise;
      },
      value => {
        assertEqual(value, true, "retry succeeds");
        return wait(20);
      },
      () => {
        assertEqual(instance.eventsA.length, 1, "retry notifies exactly once");
        assertEqual(
          instance.eventsA[0],
          null,
          "programmatic notification event null"
        );
        assert(contentA() === null, "A closes after successful retry");
      }
    ]);
  });

  it("cancels on synchronous false and on thrown confirmation errors", () => {
    const ctrlFalse = new ConfirmController("A", "sync-false");
    const falseMount = mountHarness({
      ctrlA: ctrlFalse,
      ctrlB: new ConfirmController("B")
    });

    return sequence([
      () => wait(0),
      () => falseMount.instance.modalA.current.requestClose(),
      value => {
        assertEqual(value, false, "sync false resolves false");
        assertEqual(ctrlFalse.calls.length, 1, "sync confirmation ran");
        assertEqual(
          falseMount.instance.eventsA.length,
          0,
          "sync false no notification"
        );
        assert(Boolean(contentA()), "modal stays open");
        // Switch the controller to deferred mode and retry successfully.
        ctrlFalse.mode = "deferred";
        const p = falseMount.instance.modalA.current.requestClose();
        assertEqual(
          ctrlFalse.calls.length,
          2,
          "retry after sync false runs again"
        );
        ctrlFalse.resolve(true);
        return p;
      },
      value => {
        assertEqual(value, true, "retry after sync false succeeds");
        return wait(10);
      },
      () => {
        assertEqual(
          falseMount.instance.eventsA.length,
          1,
          "retry notifies once"
        );
        unmountHost(falseMount.host);
      }
    ]).then(() => {
      const ctrlThrow = new ConfirmController("A", "sync-throw");
      const throwMount = mountHarness({
        ctrlA: ctrlThrow,
        ctrlB: new ConfirmController("B")
      });
      const before = unhandledRejections.length;
      return sequence([
        () => wait(0),
        () => throwMount.instance.modalA.current.requestClose(),
        value => {
          assertEqual(value, false, "thrown confirmation resolves false");
          assertEqual(
            ctrlThrow.calls.length,
            1,
            "throwing confirmation ran once"
          );
          assertEqual(
            throwMount.instance.eventsA.length,
            0,
            "throw no notification"
          );
          assert(Boolean(contentA()), "modal stays open after throw");
          assertEqual(
            unhandledRejections.length,
            before,
            "no unhandled rejection from sync throw"
          );
        },
        () => unmountHost(throwMount.host)
      ]);
    });
  });

  it("drives two timed modals through merge, rejection retry and background state", () => {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    const mounted = mountHarness({ ctrlA, ctrlB, closeTimeoutMS: 40 });
    const { instance } = mounted;

    const nativeEscape = new KeyboardEvent("keydown", {
      code: "Escape",
      keyCode: 27,
      bubbles: true,
      cancelable: true
    });

    let mergedA;
    return sequence([
      () => wait(0),
      () => {
        // Both modals are open with the shared background state.
        assertEqual(
          document.querySelectorAll(".ReactModal__Content").length,
          2,
          "two modals open"
        );
        assert(
          document.body.classList.contains("ReactModal__Body--open"),
          "body open class"
        );
        assert(
          appElement.getAttribute("aria-hidden") === "true",
          "aria-hidden"
        );

        // Entry 1 for A: Escape (earliest reason/event).
        contentA().dispatchEvent(nativeEscape);
        // Entries 2/3: overlay click and two programmatic calls.
        dispatchClick(overlayOf(contentA()));
        const p1 = instance.modalA.current.requestClose();
        const p2 = instance.modalA.current.requestClose();
        mergedA = [p1, p2];
        assert(p1 === p2, "same promise across entries");
        assertEqual(
          ctrlA.calls.length,
          1,
          "single confirmation for merged entries"
        );
        assertEqual(ctrlA.calls[0].reason, "escape", "earliest reason escape");
      },
      () => {
        // Reject the shared round: every merged caller gets false.
        ctrlA.reject(new Error("merge scenario decline"));
        return Promise.all(mergedA);
      },
      values => {
        assertEqual(values[0], false, "merged promise 1 false after reject");
        assertEqual(values[1], false, "merged promise 2 false after reject");
        assertEqual(
          instance.eventsA.length,
          0,
          "no close notification after rejection"
        );
        assert(
          contentA() && !contentA().className.includes("before-close"),
          "A still open without close animation"
        );
      },
      () => {
        // Retry A through the overlay (new round, overlay reason).
        dispatchClick(overlayOf(contentA()));
        assertEqual(ctrlA.calls.length, 2, "retry starts new confirmation");
        assertEqual(ctrlA.calls[1].reason, "overlay", "retry reason overlay");
        const p = instance.modalA.current.requestClose();
        assert(
          p === instance.modalA.current.portal.closeRequestRound.promise,
          "retry joins the new round"
        );
        ctrlA.resolve(true);
        return p;
      },
      value => {
        assertEqual(value, true, "A retry confirmed");
        return wait(15);
      },
      () => {
        assertEqual(instance.eventsA.length, 1, "A notified once");
        assert(
          contentA().className.includes("ReactModal__Content--before-close"),
          "A close timer adds before-close class"
        );
        return wait(70); // closeTimeoutMS 40 + margin
      },
      () => {
        assert(contentA() === null, "A removed after close timer");
        assert(Boolean(contentB()), "B still open while A animates/closes");
        assert(
          document.body.classList.contains("ReactModal__Body--open"),
          "body class kept by B"
        );
        assert(
          appElement.getAttribute("aria-hidden") === "true",
          "aria kept by B"
        );

        // B is driven by its real custom button (programmatic, null event),
        // then an Escape merges into the same round.
        document.getElementById("cr-b-close-btn").click();
        assertEqual(ctrlB.calls.length, 1, "B button starts confirmation");
        assertEqual(
          ctrlB.calls[0].reason,
          "programmatic",
          "B reason programmatic"
        );
        assertEqual(ctrlB.calls[0].event, null, "B event null");
        dispatchKeydown(contentB(), { code: "Escape", keyCode: 27 });
        assertEqual(ctrlB.calls.length, 1, "B Escape merges into button round");
        const pB = instance.modalB.current.requestClose();
        assert(
          pB === instance.modalB.current.portal.closeRequestRound.promise,
          "B button promise shared"
        );
        ctrlB.resolve(true);
        return pB;
      },
      value => {
        assertEqual(value, true, "B confirmed");
        return wait(80);
      },
      () => {
        assert(contentB() === null, "B removed after close timer");
        assert(
          !document.body.classList.contains("ReactModal__Body--open"),
          "body class cleared"
        );
        assert(
          appElement.hasAttribute("aria-hidden") === false,
          "aria cleared"
        );
        assertEqual(
          unhandledRejections.length,
          0,
          "no unhandled rejections across the flow"
        );
      }
    ]);
  });

  it("invalidates a pending request on external isOpen=false and a reopen starts fresh", () => {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    const mounted = mountHarness({ ctrlA, ctrlB, closeTimeoutMS: 30 });
    const { instance } = mounted;

    let pendingValue = "pending";
    let pA;
    return sequence([
      () => wait(0),
      () => {
        pA = instance.modalA.current.requestClose();
        pA.then(value => {
          pendingValue = value;
        });
        assertEqual(ctrlA.calls.length, 1, "round pending");
      },
      () => {
        // External forced close through the harness control (not onRequestClose).
        document.getElementById("cr-external-close-a").click();
        return wait(10);
      },
      () => {
        assertEqual(
          pendingValue,
          false,
          "waiting request settles false on external close"
        );
        assertEqual(
          instance.eventsA.length,
          0,
          "external close never calls onRequestClose"
        );
        // The confirmation promise settles late with `true`; it must be ignored.
        ctrlA.resolve(true);
        return wait(70); // let the 30ms close timer finish
      },
      () => {
        assertEqual(
          instance.eventsA.length,
          0,
          "late confirmation does not notify"
        );
        assert(contentA() === null, "A gone after its close timer");
        assert(Boolean(contentB()), "B unaffected");
        assert(
          document.body.classList.contains("ReactModal__Body--open"),
          "background kept by B"
        );
        assert(
          appElement.getAttribute("aria-hidden") === "true",
          "aria kept by B"
        );

        // Reopen A (also covers the close-animation/reopen window).
        document.getElementById("cr-reopen-a").click();
        return wait(70);
      },
      () => {
        assert(Boolean(contentA()), "A reopened");
        const p2 = instance.modalA.current.requestClose();
        assertEqual(ctrlA.calls.length, 2, "fresh confirmation after reopen");
        assertEqual(
          ctrlA.calls[1].reason,
          "programmatic",
          "new round is programmatic"
        );
        ctrlA.resolve(true);
        return p2;
      },
      value => {
        assertEqual(value, true, "new round succeeds");
        return wait(80);
      },
      () => {
        assertEqual(
          instance.eventsA.length,
          1,
          "only the new round notified once"
        );
        assert(contentA() === null, "A closes via the new round");

        // Tear B down so global background state returns to baseline.
        const pB = instance.modalB.current.requestClose();
        ctrlB.resolve(true);
        return pB;
      },
      value => {
        assertEqual(value, true, "B closes");
        return wait(60);
      },
      () => {
        assert(contentB() === null, "B gone");
        assert(
          !document.body.classList.contains("ReactModal__Body--open"),
          "background classes cleared"
        );
        assert(
          appElement.hasAttribute("aria-hidden") === false,
          "aria cleared"
        );
      }
    ]);
  });

  it("unmounts with pending confirmations: requests settle false and cleanup runs", () => {
    const ctrlA = new ConfirmController("A");
    const ctrlB = new ConfirmController("B");
    const mounted = mountHarness({ ctrlA, ctrlB });
    const { host, instance } = mounted;
    const beforeUnhandled = unhandledRejections.length;

    let valueA = "pending";
    let valueB = "pending";
    let pA;
    let pB;

    return sequence([
      () => wait(0),
      () => {
        pA = instance.modalA.current.requestClose();
        pB = instance.modalB.current.requestClose();
        pA.then(v => {
          valueA = v;
        });
        pB.then(v => {
          valueB = v;
        });
        assertEqual(ctrlA.calls.length, 1, "A round pending");
        assertEqual(ctrlB.calls.length, 1, "B round pending");
      },
      () => {
        // Unmount the whole tree while both confirmations are outstanding.
        unmountHost(host);
        return wait(10);
      },
      () => {
        assertEqual(valueA, false, "A request settled false on unmount");
        assertEqual(valueB, false, "B request settled false on unmount");
        assertEqual(
          document.querySelectorAll(".ReactModalPortal").length,
          0,
          "portal nodes removed"
        );
        assert(
          !document.body.classList.contains("ReactModal__Body--open"),
          "body class removed on unmount"
        );
        assert(
          appElement.hasAttribute("aria-hidden") === false,
          "aria removed on unmount"
        );
        assertEqual(instance.eventsA.length, 0, "A never notified");
        assertEqual(instance.eventsB.length, 0, "B never notified");

        // Late settlements after unmount must be harmless and rejection-free.
        ctrlA.resolve(true);
        ctrlB.reject(new Error("late after unmount"));
        return wait(30);
      },
      () => {
        assertEqual(
          unhandledRejections.length,
          beforeUnhandled,
          "no unhandled rejection after unmount"
        );
      }
    ]);
  });

  it("returns false from requestClose for closed, closing and unmounted instances", () => {
    const ctrlClosed = new ConfirmController("closed");
    let closedRef = null;
    const closedHost = document.createElement("div");
    document.body.appendChild(closedHost);
    hosts.push(closedHost);

    return sequence([
      () => {
        ReactDOM.render(
          React.createElement(Modal, {
            ref: ref => {
              closedRef = ref;
            },
            id: "cr-content-closed",
            isOpen: false,
            beforeRequestClose: ctrlClosed.beforeRequestClose,
            onRequestClose: () => {}
          }),
          closedHost
        );
        return wait(0);
      },
      () => closedRef.requestClose(),
      value => {
        assertEqual(value, false, "closed instance -> false");
        assertEqual(
          ctrlClosed.calls.length,
          0,
          "closed instance does not confirm"
        );
      },
      () => {
        // Retain the instance: React invokes the ref callback with `null`
        // during unmount, which would clear `closedRef`.
        const retainedInstance = closedRef;
        ReactDOM.unmountComponentAtNode(closedHost);
        if (closedHost.parentNode)
          closedHost.parentNode.removeChild(closedHost);
        hosts = hosts.filter(item => item !== closedHost);
        return retainedInstance.requestClose();
      },
      value => {
        assertEqual(value, false, "unmounted instance -> false");
      }
    ]).then(() => {
      // Closing instance: confirmed close starts the close timer; a new
      // request during the animation must report false and not re-confirm.
      const ctrlClosing = new ConfirmController("closing");
      let closingRef = null;
      const closingHost = document.createElement("div");
      document.body.appendChild(closingHost);
      hosts.push(closingHost);

      const renderClosing = isOpen => {
        ReactDOM.render(
          React.createElement(Modal, {
            ref: ref => {
              closingRef = ref;
            },
            id: "cr-content-closing",
            isOpen,
            closeTimeoutMS: 120,
            beforeRequestClose: ctrlClosing.beforeRequestClose,
            onRequestClose: () => renderClosing(false)
          }),
          closingHost
        );
      };

      return sequence([
        () => {
          renderClosing(true);
          return wait(0);
        },
        () => {
          const p = closingRef.requestClose();
          ctrlClosing.resolve(true);
          return p;
        },
        value => {
          assertEqual(value, true, "first confirmed close succeeds");
          return wait(15);
        },
        () => {
          assert(
            Boolean(
              document.querySelector(".ReactModal__Content--before-close")
            ),
            "before-close animation class"
          );
          return closingRef.requestClose();
        },
        value => {
          assertEqual(value, false, "closing instance -> false");
          assertEqual(
            ctrlClosing.calls.length,
            1,
            "no new confirmation while closing"
          );
          return wait(170);
        },
        () => {
          assert(
            document.getElementById("cr-content-closing") === null,
            "closing modal removed after timer"
          );
          ReactDOM.unmountComponentAtNode(closingHost);
          if (closingHost.parentNode)
            closingHost.parentNode.removeChild(closingHost);
          hosts = hosts.filter(item => item !== closingHost);
        }
      ]);
    });
  });

  it("keeps the synchronous legacy path and the existing close switch/drag rules", () => {
    let requests = 0;
    let lastEvent;
    let legacyRef = null;
    const legacyHost = document.createElement("div");
    document.body.appendChild(legacyHost);
    hosts.push(legacyHost);

    return sequence([
      () => {
        ReactDOM.render(
          React.createElement(
            Modal,
            {
              ref: ref => {
                legacyRef = ref;
              },
              id: "cr-content-legacy",
              isOpen: true,
              onRequestClose: event => {
                requests += 1;
                lastEvent = event;
              }
            },
            React.createElement("button", { type: "button" }, "x")
          ),
          legacyHost
        );
        return wait(0);
      },
      () => {
        // Synchronous callback behavior without a confirmation function.
        dispatchKeydown(document.getElementById("cr-content-legacy"), {
          code: "Escape",
          keyCode: 27
        });
        assertEqual(
          requests,
          1,
          "legacy Escape calls onRequestClose synchronously"
        );
        assert(
          lastEvent && lastEvent.nativeEvent.code === "Escape",
          "legacy Escape event"
        );

        dispatchClick(overlayOf(document.getElementById("cr-content-legacy")));
        assertEqual(
          requests,
          2,
          "legacy overlay calls onRequestClose synchronously"
        );
        assert(
          lastEvent && lastEvent.nativeEvent.type === "click",
          "legacy overlay event"
        );

        const p = legacyRef.requestClose();
        assert(
          p instanceof Promise,
          "programmatic entry always returns a Promise"
        );
        return p;
      },
      value => {
        assertEqual(value, true, "legacy programmatic resolves true");
        assertEqual(requests, 3, "legacy programmatic notifies");
        assertEqual(lastEvent, null, "legacy programmatic event is null");
        ReactDOM.unmountComponentAtNode(legacyHost);
        if (legacyHost.parentNode)
          legacyHost.parentNode.removeChild(legacyHost);
        hosts = hosts.filter(item => item !== legacyHost);
      }
    ])
      .then(() => {
        // No onRequestClose at all: programmatic resolves false and gestures
        // do not throw or close anything.
        let noHandlerRef = null;
        const noHandlerHost = document.createElement("div");
        document.body.appendChild(noHandlerHost);
        hosts.push(noHandlerHost);
        return sequence([
          () => {
            ReactDOM.render(
              React.createElement(Modal, {
                ref: ref => {
                  noHandlerRef = ref;
                },
                id: "cr-content-no-handler",
                isOpen: true
              }),
              noHandlerHost
            );
            return wait(0);
          },
          () => noHandlerRef.requestClose(),
          value => {
            assertEqual(value, false, "missing onRequestClose -> false");
            dispatchKeydown(document.getElementById("cr-content-no-handler"), {
              code: "Escape",
              keyCode: 27
            });
            dispatchClick(
              overlayOf(document.getElementById("cr-content-no-handler"))
            );
            assert(
              Boolean(document.getElementById("cr-content-no-handler")),
              "modal remains without handler"
            );
            ReactDOM.unmountComponentAtNode(noHandlerHost);
            if (noHandlerHost.parentNode)
              noHandlerHost.parentNode.removeChild(noHandlerHost);
            hosts = hosts.filter(item => item !== noHandlerHost);
          }
        ]);
      })
      .then(() => {
        // Switch rules and content/overlay drag semantics are unchanged.
        let switchRequests = 0;
        const switchHost = document.createElement("div");
        document.body.appendChild(switchHost);
        hosts.push(switchHost);
        return sequence([
          () => {
            ReactDOM.render(
              React.createElement(Modal, {
                id: "cr-content-switches",
                isOpen: true,
                shouldCloseOnEsc: false,
                shouldCloseOnOverlayClick: false,
                onRequestClose: () => {
                  switchRequests += 1;
                }
              }),
              switchHost
            );
            return wait(0);
          },
          () => {
            const content = document.getElementById("cr-content-switches");
            dispatchKeydown(content, { code: "Escape", keyCode: 27 });
            dispatchClick(overlayOf(content));
            assertEqual(switchRequests, 0, "esc/overlay switches respected");

            // Plain click inside content must not close.
            dispatchClick(content);
            assertEqual(
              switchRequests,
              0,
              "plain content click does not close"
            );

            // Drag from content to overlay (mousedown content, mouseup +
            // click on overlay) must not close.
            dispatchMouseDown(content);
            dispatchMouseUp(overlayOf(content));
            dispatchClick(overlayOf(content));
            assertEqual(
              switchRequests,
              0,
              "content->overlay drag does not close"
            );

            ReactDOM.unmountComponentAtNode(switchHost);
            if (switchHost.parentNode)
              switchHost.parentNode.removeChild(switchHost);
            hosts = hosts.filter(item => item !== switchHost);
          }
        ]).then(() => {
          // With overlay clicks enabled, the same drag is suppressed but a
          // subsequent plain overlay click closes.
          let dragRequests = 0;
          const dragHost = document.createElement("div");
          document.body.appendChild(dragHost);
          hosts.push(dragHost);
          return sequence([
            () => {
              ReactDOM.render(
                React.createElement(Modal, {
                  id: "cr-content-drag",
                  isOpen: true,
                  onRequestClose: () => {
                    dragRequests += 1;
                  }
                }),
                dragHost
              );
              return wait(0);
            },
            () => {
              const content = document.getElementById("cr-content-drag");
              const overlay = overlayOf(content);
              dispatchMouseDown(content);
              dispatchMouseUp(overlay);
              dispatchClick(overlay);
              assertEqual(dragRequests, 0, "content->overlay drag suppressed");
              dispatchClick(overlay);
              assertEqual(dragRequests, 1, "plain overlay click closes");
              ReactDOM.unmountComponentAtNode(dragHost);
              if (dragHost.parentNode)
                dragHost.parentNode.removeChild(dragHost);
              hosts = hosts.filter(item => item !== dragHost);
            }
          ]);
        });
      });
  });
};
