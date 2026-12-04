import * as singleSpa from "single-spa";

jest.setTimeout(15000);

/*
 * Spec for single-spa's retryApplication(name) API.
 *
 * Every application in this file is driven by controllable promises so that
 * failure boundaries (mount rejection, compensatory cleanup of the parent and
 * child parcels, loader timing, unregister while waiting) are deterministic.
 * Route changes are real location.hash changes: jsdom fires the hashchange
 * event and single-spa's patched history/listeners run the normal reroute.
 */

function deferred() {
  let resolve, reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

function tick(ms = 0) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

async function waitFor(predicate, { timeout = 3000, interval = 5 } = {}) {
  const start = Date.now();
  while (!predicate()) {
    if (Date.now() - start > timeout) {
      throw new Error("waitFor timed out waiting for condition");
    }
    await tick(interval);
  }
}

let sequence = 0;
const registeredNames = [];

// Creates a registered application whose loader returns a fresh controlled
// gate on every call. The test resolves each gate with a lifecycle bundle
// built by lifecycleConfig().
function setupApp(options = {}) {
  sequence += 1;
  const name = options.name || `retry-spec-app-${sequence}`;
  const activeHash = options.activeHash || `#${name}`;
  const activeWhen =
    options.activeWhen || ((location) => location.hash === activeHash);

  const h = {
    name,
    activeHash,
    activeWhen,
    loadCalls: 0,
    bootstrapCalls: 0,
    mountCalls: 0,
    unmountCalls: 0,
    unloadCalls: 0,
    loadGates: [],
    bundles: [],
    parcels: [],
    domNodes: [],
    resolveLastLoad(config) {
      this.loadGates[this.loadGates.length - 1].resolve(config);
    },
    rejectLastLoad(error) {
      this.loadGates[this.loadGates.length - 1].reject(error);
    },
  };

  h.loader = jest.fn(() => {
    h.loadCalls += 1;
    const gate = deferred();
    h.loadGates.push(gate);
    return gate.promise;
  });

  singleSpa.registerApplication(name, h.loader, activeWhen);
  registeredNames.push(name);
  return h;
}

// Builds a lifecycle bundle (the object a loader resolves with) whose functions
// are jest spies and whose DOM/parcel side effects are tracked on the harness.
function lifecycleConfig(h, round, opts = {}) {
  const config = {
    bootstrap: jest.fn(() => {
      h.bootstrapCalls += 1;
      return opts.bootstrap ? opts.bootstrap(h, round) : Promise.resolve();
    }),
    mount: jest.fn((props) => {
      h.mountCalls += 1;

      const node = document.createElement("div");
      node.setAttribute("data-app", h.name);
      node.setAttribute("data-round", String(round));
      node.textContent = opts.mountText || `${h.name} round ${round}`;
      document.body.appendChild(node);
      h.domNodes.push(node);

      if (opts.parcel) {
        const parcelHost = document.createElement("div");
        parcelHost.setAttribute("data-parcel-host", h.name);
        node.appendChild(parcelHost);
        const parcel = props.mountParcel(opts.parcel.config, {
          domElement: parcelHost,
        });
        opts.parcel.external = parcel;
        h.parcels.push(parcel);
        // The parcel's unmountPromise rejects when its unmount fails; make sure
        // that rejection is observed even when the app cleanup consumes the
        // internal unmount chain.
        parcel.unmountPromise.catch(() => {});
      }

      if (opts.mount) {
        return opts.mount(h, round, props, node);
      }
      return Promise.resolve();
    }),
    unmount: jest.fn(() => {
      h.unmountCalls += 1;
      h.domNodes.forEach((node) => {
        if (node.parentNode) {
          node.parentNode.removeChild(node);
        }
      });
      h.domNodes = [];
      if (opts.unmount) {
        return opts.unmount(h, round);
      }
      return Promise.resolve();
    }),
    unload: jest.fn(() => {
      h.unloadCalls += 1;
      if (opts.unload) {
        return opts.unload(h, round);
      }
      return Promise.resolve();
    }),
  };

  h.bundles.push(config);
  return config;
}

// A child parcel config with counted lifecycles and optional failures.
function createParcelControl(name, options = {}) {
  const calls = { bootstrap: 0, mount: 0, unmount: 0 };
  const control = { name, calls, external: null };

  control.config = {
    name,
    bootstrap: jest.fn(() => {
      calls.bootstrap += 1;
      return Promise.resolve();
    }),
    mount: jest.fn((props) => {
      calls.mount += 1;
      const content = document.createElement("span");
      content.setAttribute("data-parcel-content", name);
      content.textContent = `parcel:${name}`;
      props.domElement.appendChild(content);
      if (options.mountError) {
        return Promise.reject(options.mountError);
      }
      return Promise.resolve();
    }),
    unmount: jest.fn(() => {
      calls.unmount += 1;
      const content = document.querySelector(`[data-parcel-content="${name}"]`);
      if (content && content.parentNode) {
        content.parentNode.removeChild(content);
      }
      if (options.unmountError) {
        return Promise.reject(options.unmountError);
      }
      return Promise.resolve();
    }),
  };

  return control;
}

// Drives an application through its first routing round and its mount failure
// with the standard compensatory cleanup, waiting until single-spa has settled
// the broken state.
async function mountFailsCleanly(h, options = {}) {
  const error = options.error || new Error(`${h.name} mount failed`);

  location.hash = h.activeHash;
  const change = singleSpa.triggerAppChange();

  await waitFor(() => h.loadCalls >= 1);

  const mountGate = deferred();
  const config = lifecycleConfig(h, 1, {
    mount: () => mountGate.promise,
    parcel: options.parcel || null,
    unmount: options.unmount || null,
  });

  h.resolveLastLoad(config);

  await waitFor(() => h.mountCalls >= 1);

  if (options.parcel && options.parcel.external) {
    await options.parcel.external.mountPromise.catch(() => {});
  }

  mountGate.reject(error);

  // A non-hardFail app mount failure is reported through error handlers and
  // the reroute promise resolves after the compensatory cleanup.
  await change.catch(() => {});
  await tick();

  return { mountGate, config };
}

describe("retryApplication", () => {
  let errs;
  const handleError = (err) => {
    errs.push(err);
  };

  beforeAll(() => {
    singleSpa.start();
  });

  beforeEach(() => {
    errs = [];
    singleSpa.addErrorHandler(handleError);
  });

  afterEach(async () => {
    singleSpa.removeErrorHandler(handleError);

    // Reset the route BEFORE unregistering. unregister's cleanup consults
    // checkActivityFunctions(), which invokes every app's activeWhen; keeping
    // the previous hash around could make a test's throwing activeWhen abort
    // cleanup of unrelated apps and leave them registered.
    location.hash = "";

    const namesToCleanup = registeredNames.splice(0);
    for (let i = 0; i < namesToCleanup.length; i++) {
      const name = namesToCleanup[i];
      try {
        await singleSpa.unregisterApplication(name);
      } catch (err) {
        // The test may already have unregistered the current incarnation.
      }
    }

    await tick(5);
    document.body.innerHTML = "";
  });

  it("recovers a clean mount failure by re-calling the original loader and remounting, while a healthy same-screen app keeps its instance and DOM", async () => {
    const healthy = setupApp({
      name: "retry-healthy-neighbor",
      activeWhen: (location) => location.hash.indexOf("#retry-scene") === 0,
    });
    const flaky = setupApp({
      name: "retry-flaky-main",
      activeHash: "#retry-scene",
    });

    location.hash = "#retry-scene";
    const change = singleSpa.triggerAppChange();

    await waitFor(() => healthy.loadCalls === 1 && flaky.loadCalls === 1);

    const healthyConfig = lifecycleConfig(healthy, 1, {
      mountText: "healthy-neighbor-content",
    });
    healthy.resolveLastLoad(healthyConfig);

    const child = createParcelControl("main-child-parcel");
    const firstMountGate = deferred();
    const flakyConfig1 = lifecycleConfig(flaky, 1, {
      mountText: "flaky-round-one",
      mount: () => firstMountGate.promise,
      parcel: child,
    });
    flaky.resolveLastLoad(flakyConfig1);

    await waitFor(() => healthy.mountCalls === 1 && flaky.mountCalls === 1);
    await child.external.mountPromise.catch(() => {});

    // The child parcel really mounted into the app's DOM region.
    expect(
      document.querySelector('[data-parcel-content="main-child-parcel"]')
    ).not.toBeNull();

    const healthyNode = healthy.domNodes[0];
    expect(healthyNode.isConnected).toBe(true);

    // The app's mount promise explicitly rejects after its child parcel mounted.
    firstMountGate.reject(new Error("main mount boom"));
    await change;
    await tick();

    expect(singleSpa.getAppStatus("retry-flaky-main")).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(errs.some((err) => /main mount boom/.test(err.message))).toBe(true);

    // The original mount failure's cleanup ran exactly once: parent unmount
    // and the child parcel unmount both succeeded.
    expect(flaky.unmountCalls).toBe(1);
    expect(child.calls.unmount).toBe(1);
    expect(
      document.querySelector('[data-parcel-content="main-child-parcel"]')
    ).toBeNull();

    // The healthy neighbor was never affected.
    expect(healthy.mountCalls).toBe(1);
    expect(healthy.bootstrapCalls).toBe(1);
    expect(healthy.domNodes[0]).toBe(healthyNode);
    expect(healthyNode.isConnected).toBe(true);

    // Now ask the shell-style retry entry point to reopen the region.
    const retryPromise = singleSpa.retryApplication("retry-flaky-main");

    await waitFor(() => flaky.loadCalls === 2);

    const child2 = createParcelControl("main-child-parcel-round2");
    const flakyConfig2 = lifecycleConfig(flaky, 2, {
      mountText: "flaky-recovered-round-two",
      parcel: child2,
    });
    flaky.resolveLastLoad(flakyConfig2);

    await expect(retryPromise).resolves.toBeUndefined();
    await child2.external.mountPromise.catch(() => {});

    expect(singleSpa.getAppStatus("retry-flaky-main")).toBe(singleSpa.MOUNTED);
    // The original loader was called again and fresh lifecycles ran.
    expect(flaky.loadCalls).toBe(2);
    expect(flaky.bootstrapCalls).toBe(2);
    expect(flaky.mountCalls).toBe(2);
    // The already-completed first cleanup is not repeated.
    expect(flaky.unmountCalls).toBe(1);
    expect(child.calls.unmount).toBe(1);
    // The new round mounted its own child parcel.
    expect(child2.calls.mount).toBe(1);
    expect(child2.calls.unmount).toBe(0);
    expect(
      document.querySelector('[data-app="retry-flaky-main"][data-round="2"]')
    ).not.toBeNull();
    expect(
      document.querySelector('[data-parcel-content="main-child-parcel-round2"]')
    ).not.toBeNull();

    // The healthy same-screen application keeps the very same DOM node/instance.
    expect(healthy.mountCalls).toBe(1);
    expect(healthy.bootstrapCalls).toBe(1);
    expect(healthy.domNodes[0]).toBe(healthyNode);
    expect(healthyNode.isConnected).toBe(true);
    expect(singleSpa.getMountedApps()).toEqual(
      expect.arrayContaining(["retry-healthy-neighbor", "retry-flaky-main"])
    );
  });

  it("shares one retry round between duplicate clicks and resolves every caller with the same outcome", async () => {
    const app = setupApp({ name: "retry-duplicate-clicks" });
    await mountFailsCleanly(app, {
      error: new Error("dup first mount failure"),
    });

    const promise1 = singleSpa.retryApplication(app.name);
    const promise2 = singleSpa.retryApplication(app.name);

    // Same shared promise object.
    expect(promise1).toBe(promise2);

    await waitFor(() => app.loadCalls === 2);
    expect(app.loadCalls).toBe(2);

    const config2 = lifecycleConfig(app, 2, { mountText: "dup recovered" });
    app.resolveLastLoad(config2);

    const results = await Promise.allSettled([promise1, promise2]);
    expect(results.map((r) => r.status)).toEqual(["fulfilled", "fulfilled"]);

    // One loader invocation, one new mount for the shared round.
    expect(app.loadCalls).toBe(2);
    expect(app.mountCalls).toBe(2);
    expect(config2.mount).toHaveBeenCalledTimes(1);
    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.MOUNTED);

    // A later click after settlement starts a fresh eligible round record
    // state is cleared on success, so a healthy mounted app is not retryable.
    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
  });

  it("refuses recovery for a bootstrap rejection and keeps the broken state and loader count", async () => {
    const app = setupApp({ name: "retry-refuse-bootstrap" });

    location.hash = app.activeHash;
    const change = singleSpa.triggerAppChange();
    await waitFor(() => app.loadCalls === 1);

    const bootstrapGate = deferred();
    app.resolveLastLoad(
      lifecycleConfig(app, 1, {
        bootstrap: () => bootstrapGate.promise,
      })
    );

    await waitFor(() => app.bootstrapCalls === 1);
    bootstrapGate.reject(new Error("bootstrap boom"));
    await change.catch(() => {});
    await tick();

    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(errs.some((err) => /bootstrap boom/.test(err.message))).toBe(true);

    const loadCount = app.loadCalls;
    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );

    expect(app.loadCalls).toBe(loadCount);
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
  });

  it("refuses recovery when the loader resolves with invalid lifecycle functions", async () => {
    const consoleErrorSpy = jest
      .spyOn(console, "error")
      .mockImplementation(() => {});

    const app = setupApp({ name: "retry-refuse-invalid-lifecycle" });

    location.hash = app.activeHash;
    const change = singleSpa.triggerAppChange();
    await waitFor(() => app.loadCalls === 1);

    // Missing the required unmount lifecycle.
    app.resolveLastLoad({
      bootstrap() {},
      mount() {},
    });

    await change.catch(() => {});
    await tick();
    consoleErrorSpy.mockRestore();

    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );

    const loadCount = app.loadCalls;
    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
    expect(app.loadCalls).toBe(loadCount);
  });

  it("refuses recovery when the activeWhen function throws", async () => {
    const throwingHash = "#retry-activity-throws";
    const app = setupApp({
      name: "retry-refuse-activity",
      activeWhen: (location) => {
        // Only throw on this app's route so afterEach cleanup (which resets the
        // hash first) can still unregister the application.
        if (location.hash === throwingHash) {
          throw new Error("activeWhen boom");
        }
        return location.hash === throwingHash;
      },
    });

    location.hash = throwingHash;
    await singleSpa.triggerAppChange().catch(() => {});
    await tick();

    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(app.loadCalls).toBe(0);
    expect(errs.some((err) => /activeWhen boom/.test(err.message))).toBe(true);

    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
  });

  it("refuses recovery when a child parcel cleanup fails, and never repeats the finished cleanup", async () => {
    const app = setupApp({ name: "retry-refuse-parcel-cleanup" });
    const badChild = createParcelControl("bad-child-parcel", {
      unmountError: new Error("child parcel unmount boom"),
    });

    await mountFailsCleanly(app, {
      error: new Error("parent mount boom before bad cleanup"),
      parcel: badChild,
    });

    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(app.unmountCalls).toBe(1);
    expect(badChild.calls.unmount).toBe(1);

    const loadCount = app.loadCalls;
    const parentUnmounts = app.unmountCalls;
    const childUnmounts = badChild.calls.unmount;

    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );

    // No new loader call and no repeated cleanup.
    expect(app.loadCalls).toBe(loadCount);
    expect(app.unmountCalls).toBe(parentUnmounts);
    expect(badChild.calls.unmount).toBe(childUnmounts);
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
  });

  it("refuses recovery when the parent unmount during mount-failure cleanup fails", async () => {
    const app = setupApp({ name: "retry-refuse-parent-cleanup" });

    await mountFailsCleanly(app, {
      error: new Error("mount rejected then parent cleanup fails"),
      unmount: () => Promise.reject(new Error("parent unmount boom")),
    });

    expect(app.unmountCalls).toBe(1);
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );

    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
    expect(app.loadCalls).toBe(1);
    expect(app.unmountCalls).toBe(1);
  });

  it("refuses recovery when the mount lifecycle times out with dieOnTimeout, even though cleanup succeeds", async () => {
    const consoleWarnSpy = jest
      .spyOn(console, "warn")
      .mockImplementation(() => {});

    const app = setupApp({ name: "retry-refuse-mount-timeout" });

    location.hash = app.activeHash;
    const change = singleSpa.triggerAppChange();
    await waitFor(() => app.loadCalls === 1);

    const config = lifecycleConfig(app, 1, {
      // The mount lifecycle never settles; the timeout race rejects instead.
      mount: () => new Promise(() => {}),
    });
    // Short dying mount timeout with frequent warnings that all expire quickly.
    config.timeouts = {
      mount: { millis: 20, dieOnTimeout: true, warningMillis: 5 },
    };
    app.resolveLastLoad(config);

    await waitFor(() => app.mountCalls === 1);
    await waitFor(
      () => singleSpa.getAppStatus(app.name) === singleSpa.SKIP_BECAUSE_BROKEN,
      { timeout: 3000 }
    );
    await change.catch(() => {});
    await tick();
    consoleWarnSpy.mockRestore();

    // The mount-failure cleanup still ran successfully (parent unmount).
    expect(app.unmountCalls).toBe(1);
    expect(
      errs.some((err) => /did not resolve or reject/.test(err.message))
    ).toBe(true);

    const loadCount = app.loadCalls;
    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
    expect(app.loadCalls).toBe(loadCount);
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
  });

  it("refuses recovery after an unload lifecycle failure", async () => {
    const app = setupApp({ name: "retry-refuse-unload" });

    location.hash = app.activeHash;
    const change = singleSpa.triggerAppChange();
    await waitFor(() => app.loadCalls === 1);
    app.resolveLastLoad(
      lifecycleConfig(app, 1, {
        unload: () => Promise.reject(new Error("unload boom")),
      })
    );
    await change;

    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.MOUNTED);

    // Navigate away for real: the app unmounts cleanly into NOT_MOUNTED.
    location.hash = "";
    await singleSpa.triggerAppChange();
    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.NOT_MOUNTED);

    // Forced unload runs the failing unload lifecycle.
    await expect(singleSpa.unloadApplication(app.name)).rejects.toThrow(
      /unload boom/
    );
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(app.unloadCalls).toBe(1);

    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
    expect(app.loadCalls).toBe(1);
  });

  it("uses the current route when the new loader finishes: no ghost mount after navigating away, and normal entry later mounts", async () => {
    const app = setupApp({ name: "retry-route-switch" });
    await mountFailsCleanly(app, {
      error: new Error("route app first failure"),
    });

    const retryPromise = singleSpa.retryApplication(app.name);
    await waitFor(() => app.loadCalls === 2);

    // Real route switch while the new loader is still pending.
    location.hash = "#retry-route-away";
    await tick(10); // let the jsdom hashchange event drive the real reroute
    await singleSpa.triggerAppChange();
    await tick(10);

    const config2 = lifecycleConfig(app, 2, { mountText: "route-round-two" });
    app.resolveLastLoad(config2);

    await expect(retryPromise).resolves.toBeUndefined();

    // The user left the route before recovery completed: the freshly loaded
    // app stays in NOT_BOOTSTRAPPED and is neither bootstrapped nor mounted
    // at the old URL.
    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.NOT_BOOTSTRAPPED);
    expect(config2.bootstrap).not.toHaveBeenCalled();
    expect(config2.mount).not.toHaveBeenCalled();
    expect(
      document.querySelector('[data-app="retry-route-switch"][data-round="2"]')
    ).toBeNull();

    // Returning to the route later goes through the ordinary routing pipeline.
    location.hash = app.activeHash;
    await tick(10);
    await singleSpa.triggerAppChange();
    await tick();

    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.MOUNTED);
    expect(config2.bootstrap).toHaveBeenCalledTimes(1);
    expect(config2.mount).toHaveBeenCalledTimes(1);
    expect(
      document.querySelector('[data-app="retry-route-switch"][data-round="2"]')
    ).not.toBeNull();
  });

  it("retains the new failure reason when a retried mount fails again, and allows another retry when that cleanup succeeds", async () => {
    const app = setupApp({ name: "retry-second-mount-failure" });
    await mountFailsCleanly(app, { error: new Error("first mount failure") });

    const firstRetry = singleSpa.retryApplication(app.name);
    await waitFor(() => app.loadCalls === 2);

    const secondMountGate = deferred();
    const config2 = lifecycleConfig(app, 2, {
      mount: () => secondMountGate.promise,
    });
    app.resolveLastLoad(config2);
    await waitFor(() => config2.mount.mock.calls.length === 1);

    secondMountGate.reject(new Error("second mount failure"));

    await expect(firstRetry).rejects.toThrow(/second mount failure/);
    await tick();

    // The new round's reason went through the existing error handler entry.
    expect(singleSpa.getAppStatus(app.name)).toBe(
      singleSpa.SKIP_BECAUSE_BROKEN
    );
    expect(errs.some((err) => /second mount failure/.test(err.message))).toBe(
      true
    );
    expect(app.loadCalls).toBe(2);

    // The second mount failure also had fully successful cleanup, so the same
    // conditions still permit one more retry.
    const secondRetry = singleSpa.retryApplication(app.name);
    await waitFor(() => app.loadCalls === 3);

    const config3 = lifecycleConfig(app, 3, { mountText: "third round ok" });
    app.resolveLastLoad(config3);

    await expect(secondRetry).resolves.toBeUndefined();
    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.MOUNTED);
    expect(app.loadCalls).toBe(3);
    expect(config3.mount).toHaveBeenCalledTimes(1);
  });

  it("sends a failed new loader through error handlers and refuses the following retry", async () => {
    const app = setupApp({ name: "retry-loader-rejects" });
    await mountFailsCleanly(app, { error: new Error("failure before retry") });

    const retryPromise = singleSpa.retryApplication(app.name);
    await waitFor(() => app.loadCalls === 2);

    app.rejectLastLoad(new Error("new loader exploded"));

    await expect(retryPromise).rejects.toThrow(/new loader exploded/);
    await tick();

    expect(singleSpa.getAppStatus(app.name)).toBe(singleSpa.LOAD_ERROR);
    expect(errs.some((err) => /new loader exploded/.test(err.message))).toBe(
      true
    );

    await expect(singleSpa.retryApplication(app.name)).rejects.toThrow(
      /refused/i
    );
  });

  it("rejects retry waiters on unregister; a late loader result cannot revive the old app or affect a same-name re-registration", async () => {
    const name = "retry-unregister-reregister";
    const first = setupApp({ name });
    await mountFailsCleanly(first, {
      error: new Error("unregister round failure"),
    });

    const retry1 = singleSpa.retryApplication(name);
    const retry2 = singleSpa.retryApplication(name);
    expect(retry1).toBe(retry2);

    await waitFor(() => first.loadCalls === 2);

    const unregisterPromise = singleSpa.unregisterApplication(name);

    const settled = await Promise.allSettled([retry1, retry2]);
    expect(settled[0].status).toBe("rejected");
    expect(settled[1].status).toBe("rejected");
    expect(settled[0].reason.message).toMatch(/unregistered while retry/i);

    await unregisterPromise;

    expect(singleSpa.getAppNames()).not.toContain(name);
    expect(singleSpa.getAppStatus(name)).toBeNull();

    // The old loader resolves late, after the app was removed from the registry.
    const lateConfig = lifecycleConfig(first, 2, { mountText: "late old app" });
    first.resolveLastLoad(lateConfig);
    await tick(20);

    // The detached old application must never bootstrap or mount.
    expect(lateConfig.bootstrap).not.toHaveBeenCalled();
    expect(lateConfig.mount).not.toHaveBeenCalled();
    expect(document.querySelector(`[data-app="${name}"]`)).toBeNull();

    // Register a brand-new application under the same name.
    const newMount = jest.fn(() => {
      const node = document.createElement("div");
      node.id = "new-incarnation-dom";
      node.textContent = "new incarnation";
      document.body.appendChild(node);
      return Promise.resolve();
    });
    const newApp = {
      bootstrap: jest.fn(() => Promise.resolve()),
      mount: newMount,
      unmount: jest.fn(() => {
        const node = document.getElementById("new-incarnation-dom");
        if (node && node.parentNode) {
          node.parentNode.removeChild(node);
        }
        return Promise.resolve();
      }),
    };

    singleSpa.registerApplication(
      name,
      newApp,
      (location) => location.hash === `#${name}`
    );

    location.hash = `#${name}`;
    await singleSpa.triggerAppChange();
    await tick();

    expect(singleSpa.getAppStatus(name)).toBe(singleSpa.MOUNTED);
    expect(newMount).toHaveBeenCalledTimes(1);
    expect(document.getElementById("new-incarnation-dom")).not.toBeNull();

    // Retry state is per application object: the healthy new incarnation has
    // no recoverable failure record.
    await expect(singleSpa.retryApplication(name)).rejects.toThrow(/refused/i);
  });

  it("rejects calls for unknown names and invalid name arguments", async () => {
    await expect(
      singleSpa.retryApplication("never-registered-retry-app")
    ).rejects.toThrow();
    await expect(singleSpa.retryApplication()).rejects.toThrow();
    await expect(singleSpa.retryApplication(123)).rejects.toThrow();
  });
});
