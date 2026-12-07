/**
 * @license
 * Copyright The Lit Project Contributors.
 * SPDX-License-Identifier: BSD-3-Clause
 */

import {ReactiveElement, PropertyValues} from '@lit/reactive-element';
import {generateElementName} from './test-helpers.js';
import {assert} from 'chai';

// Note, since tests are not built with production support, detect DEV_MODE
// by checking if warning API is available.
const DEV_MODE = !!ReactiveElement.enableWarning;

if (DEV_MODE) {
  ReactiveElement.disableWarning?.('change-in-update');
}

const microtask = () =>
  new Promise<void>((resolve) => queueMicrotask(() => resolve()));
const flushMicrotasks = async (count = 8) => {
  for (let i = 0; i < count; i++) {
    await microtask();
  }
};

const assertRejects = async (
  promise: Promise<unknown>,
  matcher?: (error: unknown) => boolean
): Promise<unknown> => {
  try {
    await promise;
  } catch (error) {
    if (matcher !== undefined) {
      assert.isTrue(matcher(error));
    }
    return error;
  }
  assert.fail('Expected the promise to reject');
};

/**
 * Test elements use constructor assignments (rather than class fields) for
 * reactive properties so the accessors installed by `createProperty` are not
 * shadowed.
 */
class BaseElement extends ReactiveElement {
  declare value: number;
  declare label: string;
  updateCount = 0;
  willUpdateCount = 0;
  updatedCount = 0;
  shouldUpdateCount = 0;
  seenChanges: PropertyValues[] = [];

  constructor() {
    super();
    this.value = 0;
    this.label = '';
  }

  override shouldUpdate(changedProperties: PropertyValues) {
    this.shouldUpdateCount++;
    return super.shouldUpdate(changedProperties);
  }

  override willUpdate(changedProperties: PropertyValues) {
    this.willUpdateCount++;
    super.willUpdate(changedProperties);
  }

  override update(changedProperties: PropertyValues) {
    this.updateCount++;
    this.seenChanges.push(new Map(changedProperties));
    super.update(changedProperties);
  }

  override updated(changedProperties: PropertyValues) {
    this.updatedCount++;
    super.updated(changedProperties);
  }
}

class ParentElement extends BaseElement {
  static override properties = {
    value: {type: Number},
    label: {type: String},
  };
}

class ChildElement extends BaseElement {
  static override properties = {
    value: {type: Number},
    label: {type: String},
  };
  parent: ParentElement | null = null;
  parentValuesSeen: number[] = [];

  override willUpdate() {
    super.willUpdate(new Map());
    this.parentValuesSeen.push(this.parent?.value ?? NaN);
  }
}

// Shared element classes can only be registered with a registry once, so do
// it at module scope; tests that need bespoke classes define fresh classes.
const parentElementName = generateElementName();
const childElementName = generateElementName();
customElements.define(parentElementName, ParentElement);
customElements.define(childElementName, ChildElement);

suite('ReactiveElement update transactions', () => {
  let container: HTMLElement;

  setup(() => {
    container = document.createElement('div');
    document.body.appendChild(container);
  });

  teardown(() => {
    if (container.parentNode) {
      container.parentNode.removeChild(container);
    }
  });

  const connect = <T extends ReactiveElement>(element: T): T => {
    container.appendChild(element);
    return element;
  };

  test('property assignments accumulate without updating while open', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
      el.value = 2;
      el.label = 'a';
      assert.isFalse(
        el.isUpdatePending,
        'no update may be scheduled while the transaction is open'
      );
      assert.equal(el.updateCount, 0);
    });
    await flushMicrotasks();
    assert.equal(el.updateCount, 1);
    assert.equal(el.value, 2);
    assert.equal(el.label, 'a');
    assert.sameMembers([...el.seenChanges.at(-1)!.keys()], ['value', 'label']);
  });

  test('argument-less requestUpdate accumulates without changed properties', async () => {
    class E extends ReactiveElement {
      updateCount = 0;
      override update(changedProperties: PropertyValues) {
        this.updateCount++;
        super.update(changedProperties);
      }
    }
    customElements.define(generateElementName(), E);
    const el = connect(new E());
    await el.updateComplete;
    el.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.requestUpdate();
      assert.isFalse(el.isUpdatePending);
    });
    await flushMicrotasks();
    assert.equal(el.updateCount, 1);
    assert.isFalse(el.isUpdatePending);
  });

  test('hasChanged=false changes are not accumulated', async () => {
    class E extends ReactiveElement {
      static override properties = {
        value: {hasChanged: () => false},
      };
      updateCount = 0;
      declare value: number;
      constructor() {
        super();
        this.value = 0;
      }
      override update(changedProperties: PropertyValues) {
        this.updateCount++;
        super.update(changedProperties);
      }
    }
    customElements.define(generateElementName(), E);
    const el = connect(new E());
    await el.updateComplete;
    el.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
    });
    await flushMicrotasks();
    assert.equal(el.updateCount, 0, 'no update when hasChanged returns false');
  });

  test('commit updates parent before child with final parent value', async () => {
    const parent = connect(new ParentElement());
    const child = connect(new ChildElement());
    child.parent = parent;
    await Promise.all([parent.updateComplete, child.updateComplete]);
    parent.updateCount = child.updateCount = 0;
    child.parentValuesSeen.length = 0;

    const order: string[] = [];
    const parentUpdate = parent.update.bind(parent);
    parent.update = (changedProperties: PropertyValues) => {
      order.push('parent');
      parentUpdate(changedProperties);
    };
    const childUpdate = child.update.bind(child);
    child.update = (changedProperties: PropertyValues) => {
      order.push('child');
      childUpdate(changedProperties);
    };

    await ReactiveElement.runInUpdateTransaction(() => {
      // Intermediate values must never be observed by the child.
      parent.value = 1;
      parent.value = 2;
      parent.value = 3;
      child.value = 10;
    });
    await flushMicrotasks();

    assert.deepEqual(order, ['parent', 'child']);
    assert.equal(parent.updateCount, 1);
    assert.equal(child.updateCount, 1);
    assert.deepEqual(child.parentValuesSeen, [3]);
    assert.equal(child.value, 10);
  });

  test('nested transactions share the outer commit', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
      return ReactiveElement.runInUpdateTransaction(() => {
        el.value = 2;
        return ReactiveElement.runInUpdateTransaction(() => {
          el.label = 'nested';
        });
      });
    });
    await flushMicrotasks();

    assert.equal(el.updateCount, 1, 'only the outermost commit runs an update');
    assert.equal(el.value, 2);
    assert.equal(el.label, 'nested');
  });

  test('a throwing nested transaction does not abort the outer one', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;
    const innerError = new Error('inner failure');

    await ReactiveElement.runInUpdateTransaction(async () => {
      el.value = 1;
      try {
        await ReactiveElement.runInUpdateTransaction(() => {
          el.label = 'kept';
          throw innerError;
        });
        assert.fail('inner transaction should reject');
      } catch (error) {
        assert.equal(error, innerError);
      }
      el.value = 2;
    });
    await flushMicrotasks();

    assert.equal(el.updateCount, 1);
    assert.equal(el.value, 2);
    assert.equal(el.label, 'kept');
  });

  test('callback exception keeps assigned values, releases scheduling, rethrows', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;
    const boom = new Error('boom');

    await assertRejects(
      ReactiveElement.runInUpdateTransaction(() => {
        el.value = 42;
        el.label = 'retained';
        throw boom;
      }),
      (error: unknown) => error === boom
    );
    // Values assigned before the exception are kept (no rollback).
    assert.equal(el.value, 42);
    assert.equal(el.label, 'retained');
    // The scheduling is released: the element still converges on its own.
    await flushMicrotasks();
    assert.equal(el.updateCount, 1);
    assert.isFalse(el.isUpdatePending);
    assert.equal(await el.updateComplete, true);
  });

  test('the next independent update works after a failed transaction', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;

    await assertRejects(
      ReactiveElement.runInUpdateTransaction(() => {
        el.value = 1;
        throw new Error('boom');
      })
    );
    await flushMicrotasks();

    el.value = 2;
    assert.equal(await el.updateComplete, true);
    assert.equal(el.value, 2);
    const changes = el.seenChanges.at(-1)!;
    assert.isTrue(changes.has('value'));
  });

  test('updateComplete requested during the transaction waits for the commit', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;

    let pendingResult: Promise<boolean> | undefined;
    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 5;
      pendingResult = el.updateComplete;
      assert.isTrue(el.isUpdatePending === false);
    });
    assert.isDefined(pendingResult);
    assert.equal(await pendingResult, true);
    assert.equal(await el.updateComplete, true);
    assert.equal(el.value, 5);
  });

  test('updateComplete waits on the last of sequential transactions', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;

    const first = ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
    });
    const second = ReactiveElement.runInUpdateTransaction(async () => {
      await first;
      el.value = 2;
    });
    await second;
    await flushMicrotasks();
    assert.equal(await el.updateComplete, true);
    assert.equal(el.value, 2);
  });

  test('without a transaction the normal microtask scheduling is unchanged', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;

    el.value = 1;
    el.value = 2;
    assert.isTrue(el.isUpdatePending);
    await el.updateComplete;
    assert.equal(el.updateCount, 1);
    assert.equal(el.value, 2);
  });

  test('re-requesting an update while updating converges inside the commit', async () => {
    class E extends ReactiveElement {
      static override properties = {
        a: {type: Number},
        b: {type: Number},
      };
      declare a: number;
      declare b: number;
      updateCount = 0;
      constructor() {
        super();
        this.a = 0;
        this.b = 0;
      }
      override updated() {
        this.updateCount++;
        if (this.a === 9 && this.b !== 90) {
          this.b = this.a * 10;
        }
      }
    }
    customElements.define(generateElementName(), E);
    const el = connect(new E());
    await el.updateComplete;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.a = 9;
    });
    assert.equal(await el.updateComplete, true);
    assert.equal(el.a, 9);
    assert.equal(el.b, 90);
    assert.isAtLeast(el.updateCount, 1);
  });

  test('changedProperties coalesce intermediate writes with original old values', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.seenChanges.length = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
      el.value = 2;
      el.label = 'x';
      el.label = 'y';
    });
    await flushMicrotasks();

    assert.equal(el.seenChanges.length, 1);
    const changes = el.seenChanges[0];
    assert.equal(changes.get('value'), 0);
    assert.equal(changes.get('label'), '');
    assert.equal(changes.size, 2);
  });

  test('successive transactions produce fresh changedProperties maps', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.seenChanges.length = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
    });
    await flushMicrotasks();
    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 2;
    });
    await flushMicrotasks();

    assert.equal(el.seenChanges.length, 2);
    assert.equal(el.seenChanges[0].get('value'), 0);
    assert.equal(el.seenChanges[1].get('value'), 1);
  });

  test('shouldUpdate=false skips the update but the transaction still converges', async () => {
    class E extends ParentElement {
      override shouldUpdate() {
        this.shouldUpdateCount++;
        return false;
      }
    }
    customElements.define(generateElementName(), E);
    const el = connect(new E());
    await el.updateComplete;
    el.shouldUpdateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
    });
    assert.equal(await el.updateComplete, true);
    assert.isAtLeast(el.shouldUpdateCount, 1);
    assert.isFalse(
      el.hasUpdated,
      'shouldUpdate=false must not mark the element updated'
    );
    assert.equal(el.updateCount, 0);
    assert.equal(el.value, 1, 'assigned property values are still applied');
  });

  test('first connection inside a transaction performs one first update', async () => {
    class FirstConnectionElement extends ParentElement {
      firstUpdatedProps: PropertyValues[] = [];
      override firstUpdated(changedProperties: PropertyValues) {
        super.firstUpdated(changedProperties);
        this.firstUpdatedProps.push(new Map(changedProperties));
      }
    }
    customElements.define(generateElementName(), FirstConnectionElement);
    const el = new FirstConnectionElement();

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 7;
      connect(el);
    });
    assert.equal(await el.updateComplete, true);
    assert.isTrue(el.hasUpdated);
    assert.equal(el.updateCount, 1);
    assert.equal(el.firstUpdatedProps.length, 1);
    assert.isTrue(el.firstUpdatedProps[0].has('value'));
    assert.equal(el.value, 7);
  });

  test('disconnect and reconnect during a transaction still converge', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    el.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      el.value = 1;
      el.disconnectedCallback();
      el.connectedCallback();
      el.label = 'reconnected';
    });
    assert.equal(await el.updateComplete, true);
    assert.isAtLeast(el.updateCount, 1);
    assert.equal(el.value, 1);
    assert.equal(el.label, 'reconnected');
  });

  test('an element already updating is not permanently blocked by a transaction', async () => {
    class SlowElement extends ReactiveElement {
      static override properties = {
        a: {type: String},
        b: {type: String},
      };
      declare a: string;
      declare b: string;
      updateCount = 0;
      constructor() {
        super();
        this.a = '';
        this.b = '';
      }
      override async scheduleUpdate() {
        await new Promise<void>((resolve) => queueMicrotask(() => resolve()));
        super.scheduleUpdate();
      }
      override updated() {
        this.updateCount++;
      }
    }
    customElements.define(generateElementName(), SlowElement);
    const el = connect(new SlowElement());
    await el.updateComplete;
    el.updateCount = 0;

    // Kick off a normal (non-transactional) update. The transaction starts
    // while that update is still queued, so its chain also processes the
    // transactional change. The important guarantee is convergence: the
    // element must never be stuck with a pending update.
    el.a = 'normal';
    const transaction = ReactiveElement.runInUpdateTransaction(() => {
      el.b = 'transactional';
    });
    await transaction;
    assert.equal(await el.updateComplete, true);
    assert.equal(el.a, 'normal');
    assert.equal(el.b, 'transactional');
    assert.isAtLeast(el.updateCount, 1);
    assert.isFalse(el.isUpdatePending);

    // A later independent update still works normally.
    el.a = 'again';
    assert.equal(await el.updateComplete, true);
    assert.equal(el.a, 'again');
    assert.isFalse(el.isUpdatePending);
  });

  test('a custom scheduler controls when update passes run', async () => {
    const parent = connect(new ParentElement());
    const child = connect(new ChildElement());
    child.parent = parent;
    await Promise.all([parent.updateComplete, child.updateComplete]);
    parent.updateCount = child.updateCount = 0;
    child.parentValuesSeen.length = 0;

    let passCount = 0;
    let releasePass: () => void = () => {};
    let passGate = new Promise<void>((resolve) => {
      releasePass = resolve;
    });
    const scheduler = async (performUpdates: () => Promise<void>) => {
      await passGate;
      passCount++;
      await performUpdates();
      // Any follow-up pass should run immediately.
      passGate = Promise.resolve();
      releasePass = () => {};
    };

    const transaction = ReactiveElement.runInUpdateTransaction(() => {
      parent.value = 1;
      child.value = 2;
    }, scheduler);

    await flushMicrotasks();
    assert.equal(passCount, 0, 'the scheduler must be able to delay the pass');
    assert.equal(parent.updateCount, 0);
    assert.equal(child.updateCount, 0);
    releasePass();
    await transaction;
    await flushMicrotasks();

    assert.isAtLeast(passCount, 1);
    assert.equal(parent.value, 1);
    assert.equal(child.value, 2);
    assert.deepEqual(child.parentValuesSeen.at(-1), 1);
    assert.equal(await parent.updateComplete, true);
    assert.equal(await child.updateComplete, true);
  });

  test('a throwing scheduler does not strand participating elements', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;
    const schedulerError = new Error('scheduler failure');

    // The transaction promise itself resolves once the callback settles and
    // the commit is released; the scheduler error surfaces through the
    // participating elements' `updateComplete`.
    await ReactiveElement.runInUpdateTransaction(
      () => {
        el.value = 1;
      },
      () => {
        throw schedulerError;
      }
    );
    await assertRejects(
      el.updateComplete,
      (error: unknown) => error === schedulerError
    );
    // The commit runs the pass directly, so the element still converges.
    assert.equal(el.value, 1);
    assert.isFalse(el.isUpdatePending);
    // A later, independent update is unaffected.
    el.value = 2;
    assert.equal(await el.updateComplete, true);
    assert.equal(el.value, 2);
  });

  test('elements not participating in the transaction are unaffected', async () => {
    const participating = connect(new ParentElement());
    const bystander = connect(new ParentElement());
    await Promise.all([participating.updateComplete, bystander.updateComplete]);
    participating.updateCount = bystander.updateCount = 0;

    await ReactiveElement.runInUpdateTransaction(() => {
      participating.value = 1;
    });
    await flushMicrotasks();

    assert.equal(participating.updateCount, 1);
    assert.equal(bystander.updateCount, 0);
    assert.equal(bystander.value, 0);
  });

  test('the callback return value is resolved by the transaction promise', async () => {
    const el = connect(new ParentElement());
    await el.updateComplete;

    const syncResult = await ReactiveElement.runInUpdateTransaction(() => 42);
    assert.equal(syncResult, 42);
    const asyncResult = await ReactiveElement.runInUpdateTransaction(
      async () => 'answer'
    );
    assert.equal(asyncResult, 'answer');
  });
});
