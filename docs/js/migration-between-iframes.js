const { createFocusTrap } = require('../../index');

/**
 * Demo: migrate one already-open focus trap between the main document and two
 * real same-origin iframes without destroying/recreating the trap.
 *
 * The same `#migration-panel` node is physically moved into the destination
 * document's slot and `trap.migrate(panel, options)` switches the trap's
 * listeners, active-element queries, and return-focus target to that document.
 * The optional readiness gate is a controllable Promise so the ordering of
 * migration / cancellation can be exercised manually (and from Cypress).
 */
module.exports = () => {
  const root = document.getElementById('demo-migration');
  if (!root) {
    return;
  }

  const activateButton = document.getElementById('activate-migration');
  const deactivateButton = document.getElementById('migration-deactivate');
  const moveToFrameAButton = document.getElementById('migrate-to-frame-a');
  const moveToFrameBButton = document.getElementById('migrate-to-frame-b');
  const moveBackToMainButton = document.getElementById('migrate-back-main');
  const slowGateCheckbox = document.getElementById('migration-slow-gate');
  const resolveGateButton = document.getElementById('migration-resume-gate');
  const statusElement = document.getElementById('migration-status');
  const logElement = document.getElementById('migration-log');
  const panel = document.getElementById('migration-panel');
  const mainSlot = document.getElementById('migration-main-slot');
  const frameA = document.getElementById('migration-frame-a');
  const frameB = document.getElementById('migration-frame-b');
  const panelCloseButton = document.getElementById('migration-panel-close');

  /** @type {'main'|'a'|'b'} */
  let currentTarget = 'main';
  /** @type {{ promise: Promise<void>, resolve: () => void } | null} */
  let readinessGate = null;
  let migrationInFlight = false;

  const log = (message) => {
    const entry = document.createElement('li');
    entry.textContent = `${new Date().toLocaleTimeString()} — ${message}`;
    logElement.prepend(entry);
    while (logElement.children.length > 10) {
      logElement.lastElementChild.remove();
    }
  };

  const setStatus = (message) => {
    statusElement.textContent = message;
  };

  const targetLabel = (target) => {
    if (target === 'main') {
      return 'main document';
    }
    return `same-origin iframe ${target.toUpperCase()}`;
  };

  /** Reports which demo document currently owns the moved panel node. */
  const detectTarget = () => {
    const ownerDoc = panel.ownerDocument;
    if (ownerDoc === frameA?.contentDocument) {
      return 'a';
    }
    if (ownerDoc === frameB?.contentDocument) {
      return 'b';
    }
    return 'main';
  };

  const getSlot = (target) => {
    if (target === 'main') {
      return mainSlot;
    }
    const frame = target === 'a' ? frameA : frameB;
    return frame?.contentDocument?.getElementById('migration-slot') || null;
  };

  const setControlsEnabled = (active) => {
    moveToFrameAButton.disabled = !active;
    moveToFrameBButton.disabled = !active;
    moveBackToMainButton.disabled = !active;
    deactivateButton.disabled = !active;
    activateButton.disabled = active;
  };

  const resolveReadinessGate = () => {
    if (readinessGate) {
      readinessGate.resolve();
      readinessGate = null;
    }
    resolveGateButton.hidden = true;
  };

  const trap = createFocusTrap(panel, {
    // Keep focus restoration synchronous in the demo so the effect of a
    // migration is immediately visible (the library default delay is covered
    // by the unit/E2E suites).
    delayInitialFocus: false,
    onActivate: () => {
      setControlsEnabled(true);
      currentTarget = detectTarget();
      setStatus(`Trapped in ${targetLabel(currentTarget)}`);
      log(`Trap activated in ${targetLabel(currentTarget)}`);
    },
    onDeactivate: () => {
      setControlsEnabled(false);
      resolveReadinessGate();
      setStatus('Idle — focus returned to the "Open tool panel" button');
      log('Trap deactivated; original trigger regained focus');
    },
    onMigrate: () => {
      setStatus(
        `Migrating — old document interception suspended (${targetLabel(currentTarget)})`
      );
      log(`Migration started toward ${targetLabel(currentTarget)}`);
    },
    onPostMigrate: () => {
      setStatus(`Trapped in ${targetLabel(currentTarget)}`);
      log(
        `Migration complete; listeners active in ${targetLabel(currentTarget)}`
      );
    },
  });

  const movePanelTo = async (target) => {
    if (!trap.active || migrationInFlight) {
      return;
    }

    const slot = getSlot(target);
    if (!slot) {
      log(`Target ${targetLabel(target)} is not ready yet`);
      return;
    }

    migrationInFlight = true;
    currentTarget = target;

    // Physically move the SAME panel node into the destination document.
    // appendChild adopts the node into the slot's ownerDocument.
    slot.appendChild(panel);

    const migrateOptions = {};
    if (slowGateCheckbox.checked) {
      let resolveGate;
      const promise = new Promise((resolve) => {
        resolveGate = resolve;
      });
      readinessGate = { promise, resolve: resolveGate };
      resolveGateButton.hidden = false;
      migrateOptions.checkCanFocusTrap = () => promise;
      log(
        'Slow readiness gate armed — press "Resolve readiness gate" to resume'
      );
    }

    try {
      await trap.migrate(panel, migrateOptions);
      log(
        `migrate() settled (active=${trap.active}, migrating=${trap.migrating})`
      );
    } catch (error) {
      log(`Migration failed: ${error.message}`);
      setStatus(`Migration failed: ${error.message}`);
    } finally {
      migrationInFlight = false;
      if (!slowGateCheckbox.checked) {
        resolveGateButton.hidden = true;
      }
    }
  };

  activateButton.addEventListener('click', () => {
    trap.activate();
  });

  deactivateButton.addEventListener('click', () => {
    // Resolve any held gate first so a stale wait can settle as cancelled;
    // deactivate() itself cancels the migration token regardless.
    resolveReadinessGate();
    trap.deactivate();
  });

  panelCloseButton.addEventListener('click', () => {
    trap.deactivate();
  });

  moveToFrameAButton.addEventListener('click', () => movePanelTo('a'));
  moveToFrameBButton.addEventListener('click', () => movePanelTo('b'));
  moveBackToMainButton.addEventListener('click', () => movePanelTo('main'));
  resolveGateButton.addEventListener('click', resolveReadinessGate);

  // Exposed for automated checks / manual debugging from the console.
  window.__migrationDemo = {
    trap,
    moveTo: movePanelTo,
    get currentTarget() {
      return currentTarget;
    },
    get gatePending() {
      return readinessGate !== null;
    },
    resolveGate: resolveReadinessGate,
  };

  log('Migration demo ready — open the tool panel to begin');
};
