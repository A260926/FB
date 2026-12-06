import NavigoRouter from "../../index";
import Navigo from "../index";

type Deferred = {
  promise: Promise<any>;
  resolve: (value?: any) => void;
};

function defer(): Deferred {
  let resolve: (value?: any) => void;
  const promise = new Promise<any>((r) => {
    resolve = r;
  });
  return { promise, resolve };
}

// Lets every pending microtask/timer of the hook chains run before asserting.
// Expressed with promise chaining because the Babel target has no regenerator.
function flush(): Promise<void> {
  let chain: Promise<any> = Promise.resolve();
  for (let i = 0; i < 5; i++) {
    chain = chain.then(() => new Promise((r) => setTimeout(r, 0)));
  }
  return chain;
}

function createLink(href: string) {
  const link = document.createElement("a");
  link.setAttribute("data-navigo", "");
  link.setAttribute("href", href);
  document.body.appendChild(link);
  return link;
}

function clickLink(link: HTMLAnchorElement) {
  const event = new MouseEvent("click", {
    bubbles: true,
    cancelable: true,
    button: 0,
  });
  link.dispatchEvent(event);
  return event;
}

describe("Given the Navigo library", () => {
  beforeEach(() => {
    history.pushState({}, "", "/");
    document.body.innerHTML = "";
  });

  describe("when destroying the router while a `before` hook is pending", () => {
    it("should not call the page handler when the hook resolves afterwards", (done) => {
      const r: NavigoRouter = new Navigo("/");
      const handler = jest.fn();
      const before = jest.fn();
      const gate = defer();

      before.mockImplementation((hookDone) => {
        gate.promise.then(() => hookDone());
      });
      r.on("/foo", handler, { before });

      r.resolve("/foo");

      expect(before).toBeCalledTimes(1);
      expect(handler).not.toBeCalled();

      r.destroy();
      gate.resolve();
      flush().then(() => {
        expect(handler).not.toBeCalled();
        expect(r.lastResolved()).toBeNull();
        done();
      });
    });

    it("should keep running the queue until the hook is released if the router is not destroyed", (done) => {
      const r: NavigoRouter = new Navigo("/");
      const order: string[] = [];
      const gate = defer();

      r.on("/foo", () => order.push("handler"), {
        before: (hookDone) => {
          gate.promise.then(() => {
            order.push("before");
            hookDone();
          });
        },
        after: () => order.push("after"),
      });

      r.resolve("/foo");
      expect(order).toStrictEqual([]);

      gate.resolve();
      flush().then(() => {
        expect(order).toStrictEqual(["before", "handler", "after"]);
        done();
      });
    });
  });

  describe("when destroying the router while a `leave` hook is pending", () => {
    it("should not call the next handler, write the history or start the queued navigation", (done) => {
      const pushState = jest.spyOn(window.history, "pushState");
      const r: NavigoRouter = new Navigo("/");
      const home = jest.fn();
      const foo = jest.fn();
      const bar = jest.fn();
      const gate = defer();

      r.on("/", home, {
        leave: (hookDone) => gate.promise.then(() => hookDone()),
      });
      r.on("/foo", foo);
      r.on("/bar", bar);

      r.navigate("/");
      expect(home).toBeCalledTimes(1);
      expect(pushState).toBeCalledTimes(1);

      r.navigate("/foo"); // blocked on the leave hook
      r.navigate("/bar"); // queued behind the blocked navigation
      expect(foo).not.toBeCalled();

      r.destroy();
      gate.resolve();
      flush().then(() => {
        expect(foo).not.toBeCalled();
        expect(bar).not.toBeCalled();
        // Only the initial "/" was written; the cancelled run never reached
        // updateBrowserURL.
        expect(pushState).toBeCalledTimes(1);
        expect(pushState).toHaveBeenCalledWith({}, "", "/");

        pushState.mockRestore();
        done();
      });
    });

    it("should keep the original leave-then-handler order if the router is not destroyed", (done) => {
      const r: NavigoRouter = new Navigo("/");
      const order: string[] = [];
      const gate = defer();

      r.on("/", () => order.push("handler:/"), {
        leave: (hookDone) => {
          gate.promise.then(() => {
            order.push("leave:/");
            hookDone();
          });
        },
      });
      r.on("/foo", () => order.push("handler:foo"));

      r.navigate("/");
      expect(order).toStrictEqual(["handler:/"]);

      r.navigate("/foo");
      expect(order).toStrictEqual(["handler:/"]);

      gate.resolve();
      flush().then(() => {
        expect(order).toStrictEqual(["handler:/", "leave:/", "handler:foo"]);
        done();
      });
    });
  });

  describe("when a hook calls its callback twice", () => {
    it("should run the `before` continuation only once", (done) => {
      const r: NavigoRouter = new Navigo("/");
      const handler = jest.fn();
      const after = jest.fn();
      const gate = defer();

      r.on("/foo", handler, {
        before: (hookDone) => {
          gate.promise.then(() => {
            hookDone();
            hookDone();
          });
        },
        after,
      });

      r.resolve("/foo");
      expect(handler).not.toBeCalled();

      gate.resolve();
      flush().then(() => {
        expect(handler).toBeCalledTimes(1);
        expect(after).toBeCalledTimes(1);
        done();
      });
    });

    it("should advance past the `leave` hook only once", (done) => {
      const r: NavigoRouter = new Navigo("/");
      const foo = jest.fn();
      const gate = defer();

      r.on("/", () => {}, {
        leave: (hookDone) => {
          gate.promise.then(() => {
            hookDone();
            hookDone();
          });
        },
      });
      r.on("/foo", foo);

      r.navigate("/");
      r.navigate("/foo");
      expect(foo).not.toBeCalled();

      gate.resolve();
      flush().then(() => {
        expect(foo).toBeCalledTimes(1);
        done();
      });
    });
  });

  describe("when a page handler destroys the router", () => {
    it("should not re-bind page links after the handler returns", () => {
      const link = createLink("/foo");
      const r: NavigoRouter = new Navigo("/");

      r.on("/foo", () => r.destroy());

      clickLink(link);

      expect(r.destroyed).toBe(true);
      expect(link.hasListenerAttached).toBe(false);
      expect(link.navigoHandler).toBeUndefined();
    });
  });

  describe("when calling destroy repeatedly", () => {
    it("should be idempotent", () => {
      const remove = jest.spyOn(window, "removeEventListener");
      const r: NavigoRouter = new Navigo("/");
      r.on("/foo", () => {});

      r.destroy();

      expect(() => r.destroy()).not.toThrow();
      expect(r.routes).toHaveLength(0);
      expect(r.destroyed).toBe(true);
      expect(remove).toBeCalledWith("popstate", expect.any(Function));

      remove.mockRestore();
    });

    it("should ignore resolve/navigate attempts made after destroy", () => {
      const pushState = jest.spyOn(window.history, "pushState");
      const r: NavigoRouter = new Navigo("/");
      const handler = jest.fn();
      r.on("/foo", handler);

      r.destroy();

      r.navigate("/foo");
      r.resolve("/foo");

      expect(handler).not.toBeCalled();
      expect(pushState).not.toBeCalled();

      pushState.mockRestore();
    });
  });

  describe("when a destroyed instance had a pending hook and a new instance is created", () => {
    it("should not let the late callback reach either instance", (done) => {
      const gate = defer();
      const oldHandler = jest.fn();
      const newHandler = jest.fn();

      const old: NavigoRouter = new Navigo("/");
      old.on("/foo", oldHandler, {
        before: (hookDone) => gate.promise.then(() => hookDone()),
      });
      old.resolve("/foo");

      old.destroy();

      const fresh: NavigoRouter = new Navigo("/");
      fresh.on("/foo", newHandler);
      fresh.navigate("/foo");

      expect(newHandler).toBeCalledTimes(1);
      expect(fresh.routes).toHaveLength(1);

      gate.resolve();
      flush().then(() => {
        expect(oldHandler).not.toBeCalled();
        expect(newHandler).toBeCalledTimes(1);
        expect(fresh.routes).toHaveLength(1);
        expect(fresh.lastResolved()).toStrictEqual([
          expect.objectContaining({ url: "foo" }),
        ]);
        done();
      });
    });
  });

  describe("when page links were bound to the router", () => {
    it("should detach the click listener on destroy", () => {
      const link = createLink("/foo");
      const handler = jest.fn();
      const r: NavigoRouter = new Navigo("/");
      r.on("/foo", handler);

      expect(link.hasListenerAttached).toBe(true);

      r.destroy();

      expect(link.hasListenerAttached).toBe(false);
      expect(link.navigoHandler).toBeUndefined();

      const event = clickLink(link);

      expect(handler).not.toBeCalled();
      // The destroyed instance must not swallow the click either.
      expect(event.defaultPrevented).toBe(false);
    });

    it("should not complete a link-triggered navigation cancelled by destroy", (done) => {
      const pushState = jest.spyOn(window.history, "pushState");
      const link = createLink("/foo");
      const gate = defer();
      const handler = jest.fn();
      const r: NavigoRouter = new Navigo("/");

      r.on("/foo", handler, {
        before: (hookDone) => gate.promise.then(() => hookDone()),
      });

      const event = clickLink(link);
      expect(event.defaultPrevented).toBe(true);
      expect(handler).not.toBeCalled();

      r.destroy();
      gate.resolve();
      flush().then(() => {
        expect(handler).not.toBeCalled();
        expect(pushState).not.toBeCalled();

        pushState.mockRestore();
        done();
      });
    });

    it("should let only the new instance handle a DOM node that is handed over again", () => {
      const link = createLink("/foo");
      const oldHandler = jest.fn();
      const newHandler = jest.fn();

      const old: NavigoRouter = new Navigo("/");
      old.on("/foo", oldHandler);
      old.destroy();

      const fresh: NavigoRouter = new Navigo("/");
      fresh.on("/foo", newHandler);

      expect(link.hasListenerAttached).toBe(true);

      clickLink(link);

      expect(oldHandler).not.toBeCalled();
      expect(newHandler).toBeCalledTimes(1);
    });
  });
});
