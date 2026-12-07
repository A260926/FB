/**
 * @license
 * Copyright The Lit Project Contributors.
 * SPDX-License-Identifier: BSD-3-Clause
 */

/**
 * Node-only verification runner for `update-transaction_test.ts`.
 *
 * The canonical test target is the browser Mocha suite run through
 * `@web/test-runner` (see the package's `test:dev`/`test:prod` scripts). This
 * runner lets the same compiled test module execute in plain Node against the
 * `@lit-labs/ssr-dom-shim`, using `node:test` to provide the Mocha-style
 * `suite`/`test`/`setup`/`teardown` globals.
 *
 * Usage: node scripts/run-update-transaction-node-tests.mjs
 */
/* global globalThis */

import {describe, it, beforeEach, afterEach} from 'node:test';
import * as shim from '@lit-labs/ssr-dom-shim';

for (const [key, value] of Object.entries(shim)) {
  if (globalThis[key] === undefined) {
    globalThis[key] = value;
  }
}

// The SSR shim does not model tree mutation or custom element reaction
// callbacks. Add the small surface the transaction tests rely on: appending
// a node connects it, removing it disconnects it. The shim exports `Node`
// (its Node shim class), whose prototype is shared by both elements and
// documents.
const nodePrototype = shim.Node.prototype;
if (nodePrototype.appendChild === undefined) {
  nodePrototype.appendChild = function (child) {
    (this.__shimChildren ??= []).push(child);
    Object.defineProperty(child, 'parentNode', {
      value: this,
      writable: true,
      configurable: true,
    });
    child.connectedCallback?.();
    return child;
  };
  nodePrototype.removeChild = function (child) {
    const children = this.__shimChildren;
    if (children !== undefined) {
      const index = children.indexOf(child);
      if (index >= 0) {
        children.splice(index, 1);
      }
    }
    child.disconnectedCallback?.();
    return child;
  };
  nodePrototype.contains = function (other) {
    if (other === this) {
      return true;
    }
    return (this.__shimChildren ?? []).some(
      (child) =>
        child === other ||
        (typeof child.contains === 'function' && child.contains(other))
    );
  };
}
// The shim's `document.createElement` returns an empty object; make it return
// a real shim element so the test container supports tree mutation.
globalThis.document.createElement = () => new shim.HTMLElement();
if (globalThis.document.body === undefined) {
  globalThis.document.body = new shim.HTMLElement();
  Object.defineProperty(globalThis.document.body, 'parentNode', {
    value: globalThis.document,
    configurable: true,
  });
}

// Mocha TDD-style globals used by the compiled test module.
globalThis.suite = describe;
globalThis.test = it;
globalThis.setup = beforeEach;
globalThis.teardown = afterEach;

await import('../development/test/update-transaction_test.js');
