import { waitFor } from '@testing-library/dom';

import { createFocusTrap } from '../../index';

/**
 * Cross-document migration (`trap.migrate()`):
 *  - the same trap instance moves between same-origin iframe documents,
 *  - listeners / active-element queries / return-focus move with it,
 *  - mixed-document input throws before any state changes,
 *  - a pending migration is cancelled/superseded/deactivated/unloaded safely,
 *  - nested trap stack pause/resume relationships keep working,
 *  - deactivation returns to a connected original trigger and uses an explicit
 *    fallback when the trigger's document was unloaded.
 */

const baseOptions = {
  tabbableOptions: { displayCheck: 'none' },
  delayInitialFocus: false,
  delayReturnFocus: false,
};

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

function createIframe() {
  const iframe = document.createElement('iframe');
  iframe.dataset.test = 'migration';
  document.body.appendChild(iframe);
  const doc = iframe.contentDocument;
  const win = iframe.contentWindow;
  return { iframe, doc, win };
}

/** Builds a small tool panel with tabbable controls inside `doc`. */
function buildPanel(doc, { id = 'panel', withInput = true } = {}) {
  const panel = doc.createElement('div');
  panel.id = id;
  panel.setAttribute('role', 'dialog');
  panel.setAttribute('aria-label', `${id} panel`);

  const first = doc.createElement('button');
  first.type = 'button';
  first.textContent = `${id} first`;
  first.className = `${id}-first`;

  const input = doc.createElement('input');
  input.type = 'text';
  input.value = `${id} draft`;
  input.className = `${id}-input`;

  const last = doc.createElement('button');
  last.type = 'button';
  last.textContent = `${id} last`;
  last.className = `${id}-last`;

  if (withInput) {
    panel.append(first, input, last);
  } else {
    panel.append(first, last);
  }
  doc.body.appendChild(panel);

  return {
    panel,
    first,
    input: withInput ? input : undefined,
    last,
  };
}

function createTrigger(doc, text = 'Open panel') {
  const trigger = doc.createElement('button');
  trigger.type = 'button';
  trigger.textContent = text;
  trigger.className = 'migration-trigger';
  doc.body.appendChild(trigger);
  return trigger;
}

function dispatchKey(doc, element, init) {
  const EventCtor = doc.defaultView.KeyboardEvent;
  const event = new EventCtor('keydown', {
    bubbles: true,
    cancelable: true,
    ...init,
  });
  element.dispatchEvent(event);
  return event;
}

const traps = [];
afterEach(() => {
  // Restore any spy left installed by an assertion that failed mid-test so a
  // wrapped add/removeEventListener can never leak into a later test.
  jest.restoreAllMocks();
  traps.reverse().forEach((trap) => {
    try {
      trap.deactivate({ returnFocus: false });
    } catch {
      // already torn down by the test
    }
  });
  traps.length = 0;
});

/** Calls recorded by an addEventListener spy for one event type. */
const addCallsFor = (spy, type) =>
  spy.mock.calls.filter(([eventType]) => eventType === type);

const TRAP_LISTENER_TYPES = [
  'focusin',
  'mousedown',
  'touchstart',
  'click',
  'keydown',
];

describe('trap.migrate', () => {
  it('is an explicit operation on the same trap instance and keeps the original API', () => {
    const mainTrigger = createTrigger(document, 'main trigger');
    const mainPanel = buildPanel(document, { id: 'main-panel' });
    const trap = createFocusTrap(mainPanel.panel, baseOptions);
    traps.push(trap);

    expect(typeof trap.activate).toBe('function');
    expect(typeof trap.deactivate).toBe('function');
    expect(typeof trap.pause).toBe('function');
    expect(typeof trap.unpause).toBe('function');
    expect(typeof trap.updateContainerElements).toBe('function');
    expect(typeof trap.migrate).toBe('function');
    expect(trap.migrateTo).toBe(trap.migrate);
    expect(trap.moveToDocument).toBe(trap.migrate);

    mainTrigger.focus();
    trap.activate();
    expect(trap.active).toBe(true);
    expect(mainPanel.first).toHaveFocus();

    // Migration does not replace the trap object.
    const migrated = trap.migrate(mainPanel.panel);
    expect(migrated).toBeInstanceOf(Promise);
    return migrated.then((resolvedTrap) => {
      expect(resolvedTrap).toBe(trap);
      expect(trap.active).toBe(true);
      expect(trap.migrating).toBe(false);
    });
  });

  it('moves listeners, active-element queries, and Tab/Escape handling to a same-origin iframe', async () => {
    const mainTrigger = createTrigger(document, 'Open main panel');
    const mainPanel = buildPanel(document, { id: 'main' });
    const frameA = createIframe();

    const trap = createFocusTrap(mainPanel.panel, {
      ...baseOptions,
      onPostMigrate: jest.fn(),
    });
    traps.push(trap);

    mainTrigger.focus();
    trap.activate();
    expect(mainPanel.first).toHaveFocus();

    const oldAddSpy = jest.spyOn(document, 'addEventListener');
    const oldRemoveSpy = jest.spyOn(document, 'removeEventListener');
    const newAddSpy = jest.spyOn(frameA.doc, 'addEventListener');
    const newRemoveSpy = jest.spyOn(frameA.doc, 'removeEventListener');

    // The application moves the open panel into the iframe document, then asks
    // the same trap to migrate.
    frameA.doc.body.appendChild(mainPanel.panel);
    expect(mainPanel.panel.ownerDocument).toBe(frameA.doc);

    await trap.migrate(mainPanel.panel);

    // Old document interception was torn down...
    expect(
      oldRemoveSpy.mock.calls.filter(
        ([type, , capture]) => type === 'keydown' && capture === true
      )
    ).toHaveLength(1);
    expect(addCallsFor(oldRemoveSpy, 'focusin')).toHaveLength(1);
    // ...and the new iframe document now owns the listeners. (jsdom's nwsapi
    // lazily installs its own mouseover/mouseout hooks while querying, so filter
    // to the trap's own event types.)
    expect(addCallsFor(newAddSpy, 'focusin')).toHaveLength(1);
    expect(addCallsFor(newAddSpy, 'focusin')[0][2]).toBe(true);
    const newKeydownCalls = addCallsFor(newAddSpy, 'keydown');
    expect(newKeydownCalls).toHaveLength(2); // capture Tab nav + bubble Escape
    expect(newKeydownCalls[0][2]).toEqual({ capture: true, passive: false });
    expect(newKeydownCalls[1][2]).toBeUndefined();
    expect(
      newAddSpy.mock.calls.filter(([type]) =>
        TRAP_LISTENER_TYPES.includes(type)
      )
    ).toHaveLength(6);
    expect(newRemoveSpy).not.toHaveBeenCalled();

    // Focus followed the travelled node (the first control of the panel).
    expect(frameA.doc.activeElement).toBe(mainPanel.first);

    // Tab at the last control wraps to the first inside the NEW document.
    mainPanel.last.focus();
    expect(mainPanel.last.ownerDocument.activeElement).toBe(mainPanel.last);
    const tabForward = dispatchKey(frameA.doc, mainPanel.last, {
      key: 'Tab',
      keyCode: 9,
    });
    expect(tabForward.defaultPrevented).toBe(true);
    expect(frameA.doc.activeElement).toBe(mainPanel.first);

    // Shift+Tab at the first wraps to the last.
    const tabBackward = dispatchKey(frameA.doc, mainPanel.first, {
      key: 'Tab',
      keyCode: 9,
      shiftKey: true,
    });
    expect(tabBackward.defaultPrevented).toBe(true);
    expect(frameA.doc.activeElement).toBe(mainPanel.last);

    // Escape in the iframe deactivates the same trap and returns focus to the
    // original main-document trigger.
    const triggerFocusSpy = jest.spyOn(mainTrigger, 'focus');
    dispatchKey(frameA.doc, mainPanel.input, { key: 'Escape', keyCode: 27 });

    await waitFor(() => expect(trap.active).toBe(false));
    expect(triggerFocusSpy).toHaveBeenCalled();
    expect(document.activeElement).toBe(mainTrigger);

    oldAddSpy.mockRestore();
    oldRemoveSpy.mockRestore();
    newAddSpy.mockRestore();
    newRemoveSpy.mockRestore();
    triggerFocusSpy.mockRestore();
  });

  it('migrates through two real same-origin iframe documents in sequence', async () => {
    const frameA = createIframe();
    const frameB = createIframe();
    const triggerA = createTrigger(frameA.doc, 'Open in A');
    const panelA = buildPanel(frameA.doc, { id: 'a' });
    const panelB = buildPanel(frameB.doc, { id: 'b' });

    const trap = createFocusTrap(panelA.panel, {
      ...baseOptions,
      document: frameA.doc,
    });
    traps.push(trap);

    triggerA.focus();
    trap.activate();
    expect(frameA.doc.activeElement).toBe(panelA.first);

    await trap.migrate(panelB.panel, { document: frameB.doc });
    expect(trap.migrating).toBe(false);
    expect(frameB.doc.activeElement).toBe(panelB.first);

    // Tab wrap is driven by frame B's document listeners.
    panelB.last.focus();
    dispatchKey(frameB.doc, panelB.last, { key: 'Tab', keyCode: 9 });
    expect(frameB.doc.activeElement).toBe(panelB.first);

    // Migrate again, back to the main document, reusing the moved panel node.
    document.body.appendChild(panelB.panel);
    await trap.migrate(panelB.panel);
    expect(document.activeElement).toBe(panelB.first);

    // Escape returns to the original trigger captured in frame A (still connected).
    dispatchKey(document, panelB.input, { key: 'Escape', keyCode: 27 });
    await waitFor(() => expect(trap.active).toBe(false));
    expect(frameA.doc.activeElement).toBe(triggerA);
  });

  it('throws synchronously on mixed-document input without changing state', () => {
    const mainTrigger = createTrigger(document, 'main trigger');
    const mainPanel = buildPanel(document, { id: 'mixed-main' });
    const frame = createIframe();
    const iframePanel = buildPanel(frame.doc, { id: 'mixed-frame' });

    const trap = createFocusTrap(mainPanel.panel, baseOptions);
    traps.push(trap);
    mainTrigger.focus();
    trap.activate();

    const mainRemoveSpy = jest.spyOn(document, 'removeEventListener');
    const mainAddSpy = jest.spyOn(document, 'addEventListener');

    expect(() => trap.migrate([mainPanel.panel, iframePanel.panel])).toThrow(
      /same document/
    );
    // Explicit document conflicting with a node from another document also throws.
    expect(() =>
      trap.migrate(mainPanel.panel, { document: frame.doc })
    ).toThrow(/same document/);

    // No state transition, no listener teardown, no migration token.
    expect(trap.active).toBe(true);
    expect(trap.migrating).toBe(false);
    expect(
      mainRemoveSpy.mock.calls.filter(([type]) =>
        TRAP_LISTENER_TYPES.includes(type)
      )
    ).toHaveLength(0);
    expect(
      mainAddSpy.mock.calls.filter(([type]) =>
        TRAP_LISTENER_TYPES.includes(type)
      )
    ).toHaveLength(0);

    // The original trap still intercepts Tab in the main document.
    mainPanel.last.focus();
    const event = dispatchKey(document, mainPanel.last, {
      key: 'Tab',
      keyCode: 9,
    });
    expect(event.defaultPrevented).toBe(true);
    expect(document.activeElement).toBe(mainPanel.first);

    mainRemoveSpy.mockRestore();
    mainAddSpy.mockRestore();
  });

  it('adopts a new document when migrating an inactive trap and activates there', async () => {
    const frame = createIframe();
    const panel = buildPanel(frame.doc, { id: 'inactive-move' });
    const trap = createFocusTrap(document.createElement('div'), baseOptions);
    traps.push(trap);

    await trap.migrate(panel.panel, { document: frame.doc });
    expect(trap.active).toBe(false);
    expect(trap.migrating).toBe(false);

    const triggerInFrame = createTrigger(frame.doc, 'frame trigger');
    triggerInFrame.focus();
    trap.activate();
    expect(frame.doc.activeElement).toBe(panel.first);

    panel.last.focus();
    dispatchKey(frame.doc, panel.last, { key: 'Tab', keyCode: 9 });
    expect(frame.doc.activeElement).toBe(panel.first);
  });

  it('supports migrate(targetDocument) reusing the already-adopted container', async () => {
    const trigger = createTrigger(document, 'reuse trigger');
    const panel = buildPanel(document, { id: 'reuse-panel' });
    const frame = createIframe();
    const trap = createFocusTrap(panel.panel, baseOptions);
    traps.push(trap);

    trigger.focus();
    trap.activate();
    expect(document.activeElement).toBe(panel.first);

    // The app moves the same container node into the iframe, then passes only
    // the target document to migrate().
    frame.doc.body.appendChild(panel.panel);
    await trap.migrate(frame.doc);

    expect(trap.migrating).toBe(false);
    expect(panel.panel.ownerDocument).toBe(frame.doc);
    expect(frame.doc.activeElement).toBe(panel.first);

    panel.last.focus();
    dispatchKey(frame.doc, panel.last, { key: 'Tab', keyCode: 9 });
    expect(frame.doc.activeElement).toBe(panel.first);

    trap.deactivate({ returnFocus: false });
  });
});

describe('migration cancellation and ordering', () => {
  it('suspends the old document immediately and waits on the controllable gate', async () => {
    const mainTrigger = createTrigger(document, 'gate trigger');
    const mainPanel = buildPanel(document, { id: 'gate-main' });
    const frame = createIframe();
    const nextPanel = buildPanel(frame.doc, { id: 'gate-next' });
    const gate = deferred();
    const onMigrate = jest.fn();
    const onPostMigrate = jest.fn();

    const trap = createFocusTrap(mainPanel.panel, {
      ...baseOptions,
      onMigrate,
      onPostMigrate,
    });
    traps.push(trap);
    mainTrigger.focus();
    trap.activate();

    const oldRemoveSpy = jest.spyOn(document, 'removeEventListener');
    const newAddSpy = jest.spyOn(frame.doc, 'addEventListener');

    let settled = false;
    const migration = trap
      .migrate(nextPanel.panel, { checkCanFocusTrap: () => gate.promise })
      .then((t) => {
        settled = true;
        return t;
      });

    // Synchronous part: old interception suspended, token active, gate pending.
    expect(trap.migrating).toBe(true);
    expect(onMigrate).toHaveBeenCalledTimes(1);
    expect(onPostMigrate).not.toHaveBeenCalled();
    expect(oldRemoveSpy).toHaveBeenCalledWith(
      'keydown',
      expect.any(Function),
      true
    );
    expect(newAddSpy).not.toHaveBeenCalled();
    expect(settled).toBe(false);

    gate.resolve();
    await migration;
    await waitFor(() => expect(onPostMigrate).toHaveBeenCalledTimes(1));

    expect(settled).toBe(true);
    expect(trap.migrating).toBe(false);
    expect(addCallsFor(newAddSpy, 'keydown')).toHaveLength(2);
    expect(addCallsFor(newAddSpy, 'focusin')).toHaveLength(1);
    expect(frame.doc.activeElement).toBe(nextPanel.first);

    oldRemoveSpy.mockRestore();
    newAddSpy.mockRestore();
  });

  it('lets a newer migration supersede a pending one: stale result installs nothing and steals no focus', async () => {
    const mainTrigger = createTrigger(document, 'supersede trigger');
    const mainPanel = buildPanel(document, { id: 'sup-main' });
    const frameA = createIframe();
    const frameB = createIframe();
    const panelA = buildPanel(frameA.doc, { id: 'sup-a' });
    const panelB = buildPanel(frameB.doc, { id: 'sup-b' });
    const gateA = deferred();
    const gateB = deferred();
    const postA = jest.fn();

    const trap = createFocusTrap(mainPanel.panel, baseOptions);
    traps.push(trap);
    mainTrigger.focus();
    trap.activate();

    const addA = jest.spyOn(frameA.doc, 'addEventListener');
    const addB = jest.spyOn(frameB.doc, 'addEventListener');
    const focusA = jest.spyOn(panelA.first, 'focus');

    const firstMigration = trap.migrate(panelA.panel, {
      checkCanFocusTrap: () => gateA.promise,
      onPostMigrate: postA,
    });

    // Second migration starts while the first gate is pending.
    const secondMigration = trap.migrate(panelB.panel, {
      checkCanFocusTrap: () => gateB.promise,
    });
    expect(trap.migrating).toBe(true);

    // The superseded gate settles first: its continuation must be a no-op.
    gateA.resolve();
    await Promise.resolve();
    await Promise.resolve();
    expect(addA).not.toHaveBeenCalled();
    expect(focusA).not.toHaveBeenCalled();
    expect(postA).not.toHaveBeenCalled();
    expect(trap.migrating).toBe(true);

    // The newer gate then completes and owns the new document.
    gateB.resolve();
    await secondMigration;
    await waitFor(() => expect(addB).toHaveBeenCalled());
    expect(frameB.doc.activeElement).toBe(panelB.first);

    // The stale migration promise still settles (superseded resolution).
    await expect(firstMigration).resolves.toBe(trap);
    expect(postA).not.toHaveBeenCalled();

    addA.mockRestore();
    addB.mockRestore();
    focusA.mockRestore();
  });

  it('cancels a pending migration when the trap is deactivated', async () => {
    const mainTrigger = createTrigger(document, 'cancel trigger');
    const mainPanel = buildPanel(document, { id: 'cancel-main' });
    const frame = createIframe();
    const nextPanel = buildPanel(frame.doc, { id: 'cancel-next' });
    const gate = deferred();

    const trap = createFocusTrap(mainPanel.panel, baseOptions);
    traps.push(trap);
    mainTrigger.focus();
    trap.activate();

    const addNew = jest.spyOn(frame.doc, 'addEventListener');
    const focusNext = jest.spyOn(nextPanel.first, 'focus');

    const migration = trap.migrate(nextPanel.panel, {
      checkCanFocusTrap: () => gate.promise,
    });
    expect(trap.migrating).toBe(true);

    trap.deactivate({ returnFocus: false });
    expect(trap.active).toBe(false);
    expect(trap.migrating).toBe(false);
    await migration; // the cancelled migration promise settles

    gate.resolve();
    await Promise.resolve();
    await Promise.resolve();

    expect(addNew).not.toHaveBeenCalled();
    expect(focusNext).not.toHaveBeenCalled();
    expect(frame.doc.activeElement).not.toBe(nextPanel.first);

    addNew.mockRestore();
    focusNext.mockRestore();
  });

  it('does not resume when the target iframe is unloaded while the gate is pending', async () => {
    const mainTrigger = createTrigger(document, 'unload trigger');
    const mainPanel = buildPanel(document, { id: 'unload-main' });
    const frame = createIframe();
    const deadPanel = buildPanel(frame.doc, { id: 'unload-next' });
    const gate = deferred();

    const trap = createFocusTrap(mainPanel.panel, baseOptions);
    traps.push(trap);
    mainTrigger.focus();
    trap.activate();

    const addNew = jest.spyOn(frame.doc, 'addEventListener');
    const focusDead = jest.spyOn(deadPanel.first, 'focus');

    const migration = trap.migrate(deadPanel.panel, {
      checkCanFocusTrap: () => gate.promise,
    });
    expect(trap.migrating).toBe(true);

    // The iframe (and its document) is torn down while waiting.
    frame.iframe.remove();
    expect(frame.iframe.isConnected).toBe(false);

    gate.resolve();
    await migration;
    await Promise.resolve();
    await Promise.resolve();

    expect(addNew).not.toHaveBeenCalled();
    expect(focusDead).not.toHaveBeenCalled();
    expect(trap.migrating).toBe(false);
    expect(trap.active).toBe(true);

    addNew.mockRestore();
    focusDead.mockRestore();
  });
});

describe('migration with nested trap stacks', () => {
  it('keeps the parent pause relationship and restores the parent document on child exit', async () => {
    const stack = [];

    const parentTrigger = createTrigger(document, 'open parent');
    const parentPanel = buildPanel(document, { id: 'parent-panel' });
    // The child's return target lives inside the parent, as in real nested dialogs.
    const parentReturn = document.createElement('button');
    parentReturn.type = 'button';
    parentReturn.textContent = 'parent return target';
    parentPanel.panel.appendChild(parentReturn);

    const parentEvents = [];
    const parent = createFocusTrap(parentPanel.panel, {
      ...baseOptions,
      trapStack: stack,
      onPause: () => parentEvents.push('parent:pause'),
      onUnpause: () => parentEvents.push('parent:unpause'),
      onPostUnpause: () => parentEvents.push('parent:post-unpause'),
    });
    traps.push(parent);

    const childTrigger = createTrigger(document, 'open child');
    // The child panel starts in the main document and is later moved into an iframe.
    const childPanel = buildPanel(document, { id: 'child-panel' });
    const frame = createIframe();

    const childEvents = [];
    const child = createFocusTrap(childPanel.panel, {
      ...baseOptions,
      trapStack: stack,
      setReturnFocus: parentReturn,
      onDeactivate: () => childEvents.push('child:deactivate'),
      onPostMigrate: () => childEvents.push('child:post-migrate'),
    });
    traps.push(child);

    parentTrigger.focus();
    parent.activate();
    expect(parent.paused).toBe(false);

    childTrigger.focus();
    child.activate();
    // Activating the child auto-pauses the parent on the shared stack.
    expect(parent.paused).toBe(true);
    expect(stack[stack.length - 1]).toBe(child);
    expect(document.activeElement).toBe(childPanel.first);

    const parentAddSpy = jest.spyOn(document, 'addEventListener');
    const frameAddSpy = jest.spyOn(frame.doc, 'addEventListener');

    // Move the already-open child panel into the iframe and migrate the same trap.
    frame.doc.body.appendChild(childPanel.panel);
    expect(childPanel.panel.ownerDocument).toBe(frame.doc);
    await child.migrate(childPanel.panel);
    expect(child.migrating).toBe(false);
    expect(childEvents).toContain('child:post-migrate');
    expect(frame.doc.activeElement).toBe(childPanel.first);
    expect(parent.paused).toBe(true); // nesting relationship untouched by migration

    // Escape inside the iframe closes the child.
    dispatchKey(frame.doc, childPanel.input, {
      key: 'Escape',
      keyCode: 27,
    });

    await waitFor(() => expect(child.active).toBe(false));
    expect(childEvents).toContain('child:deactivate');

    // Stack restoration: the parent resumes and its listeners are back on the
    // MAIN document (its own document), not the iframe.
    await waitFor(() => expect(parent.paused).toBe(false));
    expect(parentEvents).toEqual(
      expect.arrayContaining(['parent:unpause', 'parent:post-unpause'])
    );
    expect(parentAddSpy).toHaveBeenCalledWith(
      'keydown',
      expect.any(Function),
      expect.objectContaining({ capture: true })
    );
    expect(frameAddSpy).toHaveBeenCalledWith(
      'keydown',
      expect.any(Function),
      expect.objectContaining({ capture: true })
    );

    // The child returns to the connected parent-local target.
    expect(document.activeElement).toBe(parentReturn);

    // The restored parent still traps Tab in the main document: Tab from the
    // last tabbable node (the return target itself) wraps to the first.
    parentReturn.focus();
    dispatchKey(document, parentReturn, { key: 'Tab', keyCode: 9 });
    expect(document.activeElement).toBe(parentPanel.first);

    parentAddSpy.mockRestore();
    frameAddSpy.mockRestore();
  });

  it('orders migration completion before stack restoration with a controllable gate', async () => {
    const order = [];
    const stack = [];

    const parentTrigger = createTrigger(document, 'parent');
    const parentPanel = buildPanel(document, { id: 'order-parent' });
    const parent = createFocusTrap(parentPanel.panel, {
      ...baseOptions,
      trapStack: stack,
      onPostUnpause: () => order.push('parent-resumed'),
    });
    traps.push(parent);

    const childTrigger = createTrigger(document, 'child');
    const childPanel = buildPanel(document, { id: 'order-child-main' });
    const frame = createIframe();
    const childInFrame = buildPanel(frame.doc, { id: 'order-child-frame' });
    const gate = deferred();

    const child = createFocusTrap(childPanel.panel, {
      ...baseOptions,
      trapStack: stack,
      onMigrate: () => order.push('migrate-started'),
      onPostMigrate: () => order.push('migrate-resumed'),
    });
    traps.push(child);

    parentTrigger.focus();
    parent.activate();
    childTrigger.focus();
    child.activate();
    expect(parent.paused).toBe(true);

    const migration = child.migrate(childInFrame.panel, {
      checkCanFocusTrap: () => gate.promise,
    });
    order.push('migration-called');
    expect(child.migrating).toBe(true);

    // Cancel the wait by deactivating the child before the gate settles. The
    // parent's stack restoration runs synchronously inside deactivate().
    child.deactivate({ returnFocus: false });
    order.push('child-deactivated');
    await migration;

    gate.resolve();
    // Flush the stale gate continuation (several promise ticks + any timer).
    await new Promise((resolve) => setTimeout(resolve, 0));

    // The stale migration must not log resume or touch the iframe; the parent
    // stack restoration happened in the right place relative to deactivation.
    expect(order).toEqual([
      'migrate-started',
      'migration-called',
      'parent-resumed',
      'child-deactivated',
    ]);
    expect(child.active).toBe(false);
    expect(parent.paused).toBe(false);
    expect(frame.doc.activeElement).not.toBe(childInFrame.first);
  });

  it('keeps stack pause relationships when a migration resolves while the trap is paused', async () => {
    const stack = [];

    const parentTrigger = createTrigger(document, 'pause-parent-trigger');
    const parentPanel = buildPanel(document, { id: 'pause-parent-panel' });
    const parent = createFocusTrap(parentPanel.panel, {
      ...baseOptions,
      trapStack: stack,
    });
    traps.push(parent);

    const childTrigger = createTrigger(document, 'pause-child-trigger');
    const childPanel = buildPanel(document, { id: 'pause-child-main' });
    const frame = createIframe();
    const childFramePanel = buildPanel(frame.doc, {
      id: 'pause-child-frame',
    });
    const child = createFocusTrap(childPanel.panel, {
      ...baseOptions,
      trapStack: stack,
    });
    traps.push(child);

    // A third trap opens while the child's migration gate is pending.
    const thirdPanel = buildPanel(document, { id: 'pause-third-panel' });
    const third = createFocusTrap(thirdPanel.panel, {
      ...baseOptions,
      trapStack: stack,
    });
    traps.push(third);

    parentTrigger.focus();
    parent.activate();
    childTrigger.focus();
    child.activate();
    expect(parent.paused).toBe(true);

    const gate = deferred();
    const frameAddSpy = jest.spyOn(frame.doc, 'addEventListener');

    const migration = child.migrate(childFramePanel.panel, {
      checkCanFocusTrap: () => gate.promise,
    });
    expect(child.migrating).toBe(true);

    // Activating the third trap auto-pauses the migrating child on the stack.
    third.activate();
    expect(child.paused).toBe(true);
    expect(stack[stack.length - 1]).toBe(third);

    // The gate settles while the child is paused: no listeners are attached to
    // the frame yet (the unpause path owns re-attachment).
    gate.resolve();
    await migration;
    expect(child.migrating).toBe(false);
    expect(addCallsFor(frameAddSpy, 'keydown')).toHaveLength(0);

    // Closing the third trap restores the child; its unpause installs listeners
    // against the migrated frame document and focuses the frame panel.
    third.deactivate({ returnFocus: false });
    await waitFor(() => expect(child.paused).toBe(false));
    expect(addCallsFor(frameAddSpy, 'keydown')).toHaveLength(2);
    expect(frame.doc.activeElement).toBe(childFramePanel.first);

    // Tab wrap works in the frame after stack restoration.
    childFramePanel.last.focus();
    dispatchKey(frame.doc, childFramePanel.last, {
      key: 'Tab',
      keyCode: 9,
    });
    expect(frame.doc.activeElement).toBe(childFramePanel.first);

    // Closing the child restores the parent on the main document.
    child.deactivate({ returnFocus: false });
    await waitFor(() => expect(parent.paused).toBe(false));
    parentPanel.last.focus();
    dispatchKey(document, parentPanel.last, { key: 'Tab', keyCode: 9 });
    expect(document.activeElement).toBe(parentPanel.first);

    frameAddSpy.mockRestore();
  });
});

describe('return focus after migration', () => {
  it('returns to the still-connected original trigger', async () => {
    const trigger = createTrigger(document, 'original trigger');
    const panel = buildPanel(document, { id: 'return-main' });
    const frame = createIframe();
    const framePanel = buildPanel(frame.doc, { id: 'return-frame' });

    const trap = createFocusTrap(panel.panel, baseOptions);
    traps.push(trap);

    trigger.focus();
    trap.activate();
    expect(document.activeElement).toBe(panel.first);

    await trap.migrate(framePanel.panel, { document: frame.doc });
    expect(frame.doc.activeElement).toBe(framePanel.first);

    const triggerFocusSpy = jest.spyOn(trigger, 'focus');
    trap.deactivate();

    await waitFor(() => expect(triggerFocusSpy).toHaveBeenCalled());
    expect(trigger.ownerDocument.activeElement).toBe(trigger);
  });

  it('uses an explicit fallback when the original trigger document was unloaded', async () => {
    // The trigger and the initial panel both live inside iframe #1.
    const frame1 = createIframe();
    const triggerInFrame1 = createTrigger(frame1.doc, 'trigger in iframe 1');
    const panel1 = buildPanel(frame1.doc, { id: 'source-panel' });

    // The migrated panel moves to iframe #2; the fallback lives in the main doc.
    const frame2 = createIframe();
    const fallback = createTrigger(document, 'explicit fallback button');

    const trap = createFocusTrap(panel1.panel, {
      ...baseOptions,
      document: frame1.doc,
      returnFocusFallback: fallback,
    });
    traps.push(trap);

    triggerInFrame1.focus();
    trap.activate();
    expect(frame1.doc.activeElement).toBe(panel1.first);

    // Move the panel to the second iframe and migrate.
    frame2.doc.body.appendChild(panel1.panel);
    await trap.migrate(panel1.panel);
    expect(panel1.panel.ownerDocument).toBe(frame2.doc);

    const originalFocusSpy = jest.spyOn(triggerInFrame1, 'focus');
    const fallbackFocusSpy = jest.spyOn(fallback, 'focus');

    // Unload the original trigger's document by removing its iframe.
    frame1.iframe.remove();

    trap.deactivate();
    await waitFor(() => expect(fallbackFocusSpy).toHaveBeenCalled());

    expect(originalFocusSpy).not.toHaveBeenCalled();
    expect(document.activeElement).toBe(fallback);
  });

  it('accepts a per-deactivation fallback and does not focus a detached trigger', async () => {
    const frame1 = createIframe();
    const trigger = createTrigger(frame1.doc, 'doomed trigger');
    const panel1 = buildPanel(frame1.doc, { id: 'doomed-panel' });
    const frame2 = createIframe();
    const panel2 = buildPanel(frame2.doc, { id: 'safe-panel' });
    const fallback = createTrigger(frame2.doc, 'fallback in frame 2');

    const trap = createFocusTrap(panel1.panel, {
      ...baseOptions,
      document: frame1.doc,
    });
    traps.push(trap);

    trigger.focus();
    trap.activate();
    await trap.migrate(panel2.panel, { document: frame2.doc });

    frame1.iframe.remove();

    trap.deactivate({ returnFocusFallback: fallback });
    await waitFor(() => expect(frame2.doc.activeElement).toBe(fallback));
  });
});
