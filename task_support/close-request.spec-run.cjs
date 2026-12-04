/* Local runner that executes the REAL Karma close-request spec bundle
 * (specs/Modal.closeRequest.spec.js compiled by
 * scripts/webpack.close-request.config.js) under jsdom with a tiny Mocha
 * shim. Used because the sandbox blocks the TCP/Unix socket binding Karma
 * and Chrome need. In a host environment `npm run test:close-request` runs
 * the same spec in ChromeHeadless via Karma.
 *
 * Build the bundle first:
 *   NODE_OPTIONS=--openssl-legacy-provider NODE_ENV=test \
 *     node_modules/.bin/webpack --config scripts/webpack.close-request.config.js
 * Then: node task_support/close-request.spec-run.cjs
 */
const { JSDOM } = require("jsdom");

const dom = new JSDOM(
  '<!doctype html><html><body></body></html>',
  { pretendToBeVisual: true, url: "http://localhost/" }
);
for (const name of [
  "window",
  "document",
  "HTMLElement",
  "HTMLCollection",
  "NodeList",
  "Node",
  "Element",
  "DocumentFragment",
  "Text",
  "Comment",
  "KeyboardEvent",
  "MouseEvent",
  "Event",
  "FocusEvent",
  "MessageChannel"
]) {
  global[name] = dom.window[name] || global[name];
}
global.self = dom.window;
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

const tests = [];
const hooks = { before: [], after: [], beforeEach: [], afterEach: [] };
global.describe = (name, fn) => {
  // eslint-disable-next-line no-console
  console.log(`describe: ${name}`);
  fn();
};
global.it = (name, fn) => tests.push({ name, fn });
global.before = fn => hooks.before.push(fn);
global.after = fn => hooks.after.push(fn);
global.beforeEach = fn => hooks.beforeEach.push(fn);
global.afterEach = fn => hooks.afterEach.push(fn);

const unhandled = [];
process.on("unhandledRejection", error => {
  unhandled.push(error);
});

require("../scripts/examples/__build__/main.js");

const withTimeout = (promise, ms, label) =>
  new Promise((resolve, reject) => {
    const timer = setTimeout(
      () => reject(new Error(`test timed out after ${ms}ms: ${label}`)),
      ms
    );
    promise.then(
      value => {
        clearTimeout(timer);
        resolve(value);
      },
      error => {
        clearTimeout(timer);
        reject(error);
      }
    );
  });

(async () => {
  let passed = 0;
  let failed = 0;
  for (const fn of hooks.before) {
    await fn();
  }
  for (const test of tests) {
    try {
      for (const fn of hooks.beforeEach) await fn();
      await withTimeout(Promise.resolve(test.fn()), 30000, test.name);
      for (const fn of hooks.afterEach) await fn();
      passed += 1;
      // eslint-disable-next-line no-console
      console.log(`PASS: ${test.name}`);
    } catch (error) {
      failed += 1;
      for (const fn of hooks.afterEach) {
        try {
          await fn();
        } catch (cleanupError) {
          // eslint-disable-next-line no-console
          console.error("afterEach cleanup error:", cleanupError);
        }
      }
      // eslint-disable-next-line no-console
      console.error(`FAIL: ${test.name}\n${(error && error.stack) || error}`);
    }
  }
  for (const fn of hooks.after) {
    try {
      await fn();
    } catch (error) {
      // eslint-disable-next-line no-console
      console.error("after hook error:", error);
    }
  }
  // eslint-disable-next-line no-console
  console.log(
    `\nSPEC RUNNER RESULT: ${passed} passed, ${failed} failed, ` +
      `registered=${tests.length}, unhandledRejections=${unhandled.length}`
  );
  if (unhandled.length) {
    // eslint-disable-next-line no-console
    console.error("UNHANDLED:", unhandled);
  }
  dom.window.close();
  process.exitCode = failed > 0 || unhandled.length > 0 ? 1 : 0;
})().catch(error => {
  // eslint-disable-next-line no-console
  console.error("RUNNER FATAL:", error);
  dom.window.close();
  process.exitCode = 1;
});
