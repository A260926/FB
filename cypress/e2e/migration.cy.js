import { createFocusTrap } from '../../index';

/**
 * Cross-document migration against the dedicated demo section
 * (#demo-migration) in docs/index.html. The demo page contains two real
 * same-origin iframes (docs/migration-frame-a.html / -b.html); the same trap
 * instance moves the open panel between the main document and those frames.
 *
 * The controllable-Promise ordering of migration / supersession / deactivation /
 * iframe unload and nested stack restoration is covered in jsdom by
 * test/suites/migration.test.js and test/suites/migrationDemo.test.js. This
 * spec drives the real demo in a browser and verifies the keyboard wiring
 * (Tab wrap and Escape) against the actual iframe Documents. Edge navigation
 * is asserted with dispatched key events because the trap itself performs the
 * edge wrap synchronously; the demo page also supports real keyboard Tab for
 * manual verification.
 */
describe('cross-document trap migration', () => {
  beforeEach(() => {
    cy.visit('index.html?bundle=cypress');
    // The demo bundle exposes its controller once the module has initialized.
    cy.window().should('have.property', '__migrationDemo');
  });

  const frameDocument = (frameId) =>
    cy
      .get(`#${frameId}`)
      .then(([iframe]) => iframe.contentDocument)
      .then((doc) => {
        expect(doc, `document of #${frameId}`).to.not.equal(null);
        return doc;
      });

  const dispatchKeyInFrame = (frameId, selector, init) =>
    frameDocument(frameId).then((doc) => {
      const element = doc.querySelector(selector);
      expect(element, `${selector} in ${frameId}`).to.exist;
      element.focus();
      const event = new doc.defaultView.KeyboardEvent('keydown', {
        bubbles: true,
        cancelable: true,
        ...init,
      });
      element.dispatchEvent(event);
      return { doc, event };
    });

  const expectFrameFocus = (frameId, id) =>
    frameDocument(frameId).then((doc) => {
      expect(doc.activeElement && doc.activeElement.id).to.equal(id);
    });

  it('traps Tab wrap and Escape inside real same-origin iframe A', () => {
    // 1) Open the panel in the main document.
    cy.get('#activate-migration').click();
    cy.get('#migration-title').should('be.focused');
    cy.get('#migration-status').should('contain.text', 'main document');

    // 2) Move the same open trap into real same-origin iframe A.
    cy.get('#migrate-to-frame-a').click();
    cy.get('#migration-status').should('contain.text', 'iframe A');
    frameDocument('migration-frame-a').then((doc) => {
      const panelInFrame = doc.querySelector(
        '#migration-slot #migration-panel'
      );
      expect(panelInFrame, 'panel moved into iframe A').to.exist;
      expect(doc.activeElement.id).to.equal('migration-title');
    });

    // Tab at the last control wraps to the first, driven by iframe A's
    // migrated capture listener.
    dispatchKeyInFrame('migration-frame-a', '#migration-panel-close', {
      key: 'Tab',
      keyCode: 9,
    }).then(({ event }) => {
      expect(event.defaultPrevented).to.equal(true);
    });
    expectFrameFocus('migration-frame-a', 'migration-title');

    // Shift+Tab at the first wraps back to the last.
    dispatchKeyInFrame('migration-frame-a', '#migration-title', {
      key: 'Tab',
      keyCode: 9,
      shiftKey: true,
    }).then(({ event }) => {
      expect(event.defaultPrevented).to.equal(true);
    });
    expectFrameFocus('migration-frame-a', 'migration-panel-close');

    // Escape inside iframe A deactivates the same trap and returns focus to the
    // original main-document trigger captured at activation (the demo uses the
    // default delayed return focus, so the focused assertion retries).
    dispatchKeyInFrame('migration-frame-a', '#migration-title', {
      key: 'Escape',
      keyCode: 27,
    });
    cy.get('#activate-migration').should('be.focused');
    cy.get('#migration-status').should('contain.text', 'Idle');
    cy.window().then((win) => {
      expect(win.__migrationDemo.trap.active).to.equal(false);
    });
  });

  it('tabs inside iframe B and after migrating back to the main document', () => {
    // Fresh page: activate in the main document, then migrate straight to B.
    cy.get('#activate-migration').click();
    cy.get('#migration-title').should('be.focused');
    cy.get('#migrate-to-frame-b').click();
    cy.get('#migration-status').should('contain.text', 'iframe B');
    frameDocument('migration-frame-b').then((doc) => {
      const panelInFrame = doc.querySelector(
        '#migration-slot #migration-panel'
      );
      expect(panelInFrame, 'panel moved into iframe B').to.exist;
      expect(doc.activeElement.id).to.equal('migration-title');
    });

    // Tab wrap inside iframe B.
    dispatchKeyInFrame('migration-frame-b', '#migration-panel-close', {
      key: 'Tab',
      keyCode: 9,
    }).then(({ event }) => {
      expect(event.defaultPrevented).to.equal(true);
    });
    expectFrameFocus('migration-frame-b', 'migration-title');

    // Move the panel back to the main document and migrate the same trap.
    cy.get('#migrate-back-main').click();
    cy.get('#migration-status').should('contain.text', 'main document');
    cy.get('#migration-title').should('be.focused');

    // The vendored tab command drives a real Tab through the main document.
    cy.get('#migration-panel-close').focus();
    cy.get('#migration-panel-close').tab();
    cy.get('#migration-title').should('be.focused');

    // Escape in the main document returns to the original activate button.
    cy.get('#migration-title').type('{esc}');
    cy.get('#activate-migration').should('be.focused');
    cy.window().then((win) => {
      expect(win.__migrationDemo.trap.active).to.equal(false);
    });
  });

  it('cancels a pending gated migration via deactivate and never resumes in the frame', () => {
    cy.get('#activate-migration').click();
    cy.get('#migration-title').should('be.focused');

    // Arm a controllable readiness gate, then start a migration to iframe A.
    cy.get('#migration-slow-gate').check();
    cy.get('#migrate-to-frame-a').click();
    cy.get('#migration-status').should('contain.text', 'Migrating');
    cy.get('#migration-resume-gate').should('be.visible');
    cy.window().then((win) => {
      expect(win.__migrationDemo.gatePending).to.equal(true);
      expect(win.__migrationDemo.trap.migrating).to.equal(true);
    });

    // While the gate is pending the old interception is suspended and the new
    // document has no trap listeners yet: Escape dispatched in the frame must
    // not deactivate the trap.
    frameDocument('migration-frame-a').then((doc) => {
      const title = doc.querySelector('#migration-title');
      expect(title, 'moved panel title in iframe A').to.exist;
      title.focus();
      title.dispatchEvent(
        new doc.defaultView.KeyboardEvent('keydown', {
          key: 'Escape',
          keyCode: 27,
          bubbles: true,
          cancelable: true,
        })
      );
    });
    cy.window().then((win) => {
      expect(win.__migrationDemo.trap.active).to.equal(true);
      expect(win.__migrationDemo.trap.migrating).to.equal(true);
    });

    // Deactivate from the main control bar: the demo resolves the gate and the
    // trap cancels the migration token. The stale continuation must not attach
    // listeners or steal focus in iframe A.
    cy.get('#migration-deactivate').click();
    cy.get('#activate-migration').should('be.focused');
    cy.window().then((win) => {
      expect(win.__migrationDemo.trap.active).to.equal(false);
      expect(win.__migrationDemo.trap.migrating).to.equal(false);
    });
    cy.get('#migration-resume-gate').should('not.be.visible');
    // The stale gate continuation must not move focus into the frame panel.
    frameDocument('migration-frame-a').then((doc) => {
      expect(doc.activeElement && doc.activeElement.id).to.not.equal(
        'migration-title'
      );
    });
  });

  it('rejects mixed-document migration input without touching the active trap', () => {
    // Programmatic check using the library copy bundled into the spec.
    cy.document().then((mainDoc) => {
      const iframe = mainDoc.createElement('iframe');
      mainDoc.body.appendChild(iframe);
      const programmaticFrameDoc = iframe.contentDocument;

      const mainPanel = mainDoc.createElement('div');
      const mainButton = mainDoc.createElement('button');
      mainButton.textContent = 'main only';
      mainPanel.appendChild(mainButton);
      mainDoc.body.appendChild(mainPanel);

      const framePanel = programmaticFrameDoc.createElement('div');
      const frameButton = programmaticFrameDoc.createElement('button');
      frameButton.textContent = 'frame only';
      framePanel.appendChild(frameButton);
      programmaticFrameDoc.body.appendChild(framePanel);

      const trigger = mainDoc.createElement('button');
      trigger.textContent = 'mixed trigger';
      mainDoc.body.appendChild(trigger);
      trigger.focus();

      const trap = createFocusTrap(mainPanel, {
        delayInitialFocus: false,
        delayReturnFocus: false,
        tabbableOptions: { displayCheck: 'none' },
      });
      trap.activate();
      expect(trap.active).to.equal(true);

      expect(() => trap.migrate([mainPanel, framePanel])).to.throw(
        /same document/
      );
      expect(trap.active).to.equal(true);
      expect(trap.migrating).to.equal(false);

      trap.deactivate({ returnFocus: false });
      iframe.remove();
    });
  });
});
