import { readFileSync } from 'node:fs';
import { join } from 'node:path';

import { waitFor } from '@testing-library/dom';

// jsdom performs no layout, so tabbable's default visibility checks report
// every control as hidden. The real demo runs in a laid-out browser (and is
// covered by cypress/e2e/migration.cy.js); for this wiring smoke test force the
// same display check the unit suites use.
jest.mock('tabbable', () => {
  const actual = jest.requireActual('tabbable');
  return {
    ...actual,
    tabbable: (container, options) =>
      actual.tabbable(container, { ...options, displayCheck: 'none' }),
    focusable: (container, options) =>
      actual.focusable(container, { ...options, displayCheck: 'none' }),
  };
});

// Mounts the actual #demo-migration section from docs/index.html and drives the
// demo controller (docs/js/migration-between-iframes.js) in jsdom. The two
// iframe pages are static documents served by the demo server; here their slot
// elements are created in the about:blank iframe documents the same way the
// real pages provide #migration-slot.

const demoHtml = readFileSync(join(__dirname, '../../docs/index.html'), 'utf8');
const sectionStart = demoHtml.indexOf('<div id="demo-migration">');
const sectionEnd = demoHtml.indexOf('<div id="demo-aesd">');
const demoSectionHtml = demoHtml
  .slice(sectionStart, sectionEnd)
  // jsdom in Jest does not load the static iframe pages; drop only their src
  // so the parsed <iframe> elements keep their ids and get an about:blank doc.
  .replace(/\s*src="\.\/migration-frame-[ab]\.html"/g, '');

const mountDemo = () => {
  document.body.innerHTML = demoSectionHtml;

  // Provide the slots that docs/migration-frame-{a,b}.html render inside the
  // real same-origin iframe documents.
  for (const frameId of ['migration-frame-a', 'migration-frame-b']) {
    const frame = document.getElementById(frameId);
    const slot = frame.contentDocument.createElement('div');
    slot.id = 'migration-slot';
    frame.contentDocument.body.appendChild(slot);
  }

  require('../../docs/js/migration-between-iframes')();

  return window.__migrationDemo;
};

const pressKey = (doc, element, init) => {
  const event = new doc.defaultView.KeyboardEvent('keydown', {
    bubbles: true,
    cancelable: true,
    ...init,
  });
  element.dispatchEvent(event);
  return event;
};

afterEach(() => {
  window.__migrationDemo?.trap?.deactivate({ returnFocus: false });
  delete window.__migrationDemo;
});

it('demo controller opens, migrates through both iframe documents, and closes with Escape', async () => {
  const demo = mountDemo();
  const docA = document.getElementById('migration-frame-a').contentDocument;
  const docB = document.getElementById('migration-frame-b').contentDocument;

  const activateButton = document.getElementById('activate-migration');
  const title = document.getElementById('migration-title');
  const closeButton = document.getElementById('migration-panel-close');

  // A real click (Cypress/user) focuses the trigger first; jsdom's .click()
  // does not, so focus it explicitly to mirror the activation gesture.
  activateButton.focus();
  activateButton.click();
  expect(demo.trap.active).toBe(true);
  expect(document.activeElement).toBe(title);
  expect(document.getElementById('migration-status').textContent).toContain(
    'main document'
  );

  await demo.moveTo('a');
  expect(demo.currentTarget).toBe('a');
  expect(demo.trap.active).toBe(true);
  expect(docA.querySelector('#migration-slot #migration-panel')).not.toBeNull();
  expect(docA.activeElement).toBe(title);
  expect(document.getElementById('migration-status').textContent).toContain(
    'iframe A'
  );

  // Tab wrap inside iframe A is driven by the demo's migrated listeners.
  closeButton.focus();
  pressKey(docA, closeButton, { key: 'Tab', keyCode: 9 });
  expect(docA.activeElement).toBe(title);

  await demo.moveTo('b');
  expect(demo.currentTarget).toBe('b');
  expect(docB.querySelector('#migration-slot #migration-panel')).not.toBeNull();
  expect(docB.activeElement).toBe(title);

  // Escape in iframe B closes the demo trap and returns focus to the trigger.
  // The demo keeps the default delayed return-focus (one frame), so wait for it.
  title.focus();
  pressKey(docB, title, { key: 'Escape', keyCode: 27 });
  await waitFor(() => expect(demo.trap.active).toBe(false));
  await waitFor(() => expect(document.activeElement).toBe(activateButton));
});

it('demo gate checkbox arms a controllable migration that resumes via the gate button', async () => {
  const demo = mountDemo();
  const docA = document.getElementById('migration-frame-a').contentDocument;

  document.getElementById('activate-migration').click();
  document.getElementById('migration-slow-gate').checked = true;
  document
    .getElementById('migration-slow-gate')
    .dispatchEvent(new Event('change', { bubbles: true }));

  const movePromise = demo.moveTo('a');
  expect(demo.gatePending).toBe(true);
  expect(demo.trap.migrating).toBe(true);
  expect(document.getElementById('migration-resume-gate').hidden).toBe(false);
  expect(document.getElementById('migration-status').textContent).toContain(
    'Migrating'
  );

  demo.resolveGate();
  await movePromise;
  expect(demo.gatePending).toBe(false);
  expect(demo.trap.migrating).toBe(false);
  expect(docA.activeElement.id).toBe('migration-title');
});
