// Browser-level checks for the drag-to-preview feature.
//
// Cypress runs a real browser, so this is where an in-flight CSS transition is
// actually observable (jsdom can't paint). The page under test is
// test/height-drag.html, served by test/height-drag-browser.js together with
// the esbuild output of test/height-drag.tsx.
//
// Pointer events are dispatched as real `PointerEvent`s from the browser window
// instead of using Cypress' generic `.trigger()`, so `pointerId`, `isPrimary`,
// `button` and coordinates behave like a primary mouse/touch drag. Pointer
// capture itself is exercised by the unit suite; here we only care about what
// is painted.

function dispatchPointer(handle, type, init = {}) {
  const win = handle.ownerWindow;
  const event = new win.PointerEvent(type, {
    bubbles: true,
    cancelable: true,
    pointerId: 1,
    pointerType: 'mouse',
    isPrimary: true,
    button: 0,
    buttons: type === 'pointerup' || type === 'pointercancel' ? 0 : 1,
    clientX: 0,
    clientY: 0,
    ...init,
  });

  handle.dispatchEvent(event);
  return event;
}

function dragPointer(type, clientY) {
  // Let React flush the state update triggered by the previous pointer event.
  cy.wait(0);
  return cy.get('#drag-handle').then(($handle) => {
    dispatchPointer($handle[0], type, { clientY });
  });
}

function keyDownOnHandle(key) {
  return cy.get('#drag-handle').then(($handle) => {
    $handle[0].dispatchEvent(
      new $handle[0].ownerWindow.KeyboardEvent('keydown', {
        key,
        bubbles: true,
      }),
    );
  });
}

function panelElement() {
  return cy.get('#drag-panel').then(($panel) => $panel[0]);
}

function inlineHeight() {
  return cy.get('#drag-panel').then(($panel) => parseFloat($panel[0].style.height));
}

function paintedHeight() {
  return cy
    .get('#drag-panel')
    .then(($panel) => $panel[0].getBoundingClientRect().height);
}

// The component measures its content wrapper (the panel's first child) for the
// natural height, so tests do the same instead of guessing.
function naturalContentHeight() {
  return cy
    .get('#drag-panel')
    .then(($panel) => $panel[0].firstElementChild.offsetHeight);
}

describe('AnimateHeight drag handle preview', () => {
  beforeEach(() => {
    cy.visit('http://localhost:8080/height-drag.html');
    cy.get('#drag-panel').should('have.css', 'height', '0px');
  });

  it('takes over an unfinished height transition without a jump and settles on release', () => {
    // Slow motion (2000ms) makes the mid-flight window easy to hit.
    cy.get('#drag-slow').click();
    cy.get('#drag-open').click();
    cy.wait(2300);
    cy.get('#drag-panel').should('have.css', 'height', 'auto');

    const openedEnd = cy.get('#drag-last-animation-end').invoke('text');
    openedEnd.then((text) => cy.wrap(parseFloat(text)).as('openedEnd'));

    // Collapse and interrupt it while it is visibly in flight.
    cy.get('#drag-collapse').click();
    cy.wait(250);

    cy.get('#drag-handle').then(($handle) => {
      const handle = $handle[0];
      const panel = handle.ownerDocument.getElementById('drag-panel');

      // Measure and grab in the same synchronous tick: the painted height at
      // pointerdown is exactly what the preview has to hold.
      const before = panel.getBoundingClientRect().height;
      expect(before).to.be.greaterThan(0);

      dispatchPointer(handle, 'pointerdown', { clientY: 300 });

      // Let React flush, then verify the frozen height.
      cy.wait(0).then(() => {
        const afterDown = panel.getBoundingClientRect().height;
        expect(afterDown).to.be.closeTo(before, 3);
        expect(afterDown).to.be.greaterThan(0);
        expect(parseFloat(panel.style.height)).to.be.closeTo(before, 3);

        // The preview follows the pointer from there, not the transition.
        dispatchPointer(handle, 'pointermove', { clientY: 380 });
        cy.wait(0).then(() => {
          const afterMove = panel.getBoundingClientRect().height;
          expect(afterMove).to.be.closeTo(before + 80, 4);

          // The interrupted collapse never reported completion into the
          // preview; the last end callback is still the earlier `auto` open.
          cy.get('#drag-last-animation-end').then(($value) => {
            cy.get('@openedEnd').then((openedEndValue) => {
              expect(parseFloat($value.text())).to.be.closeTo(openedEndValue, 1);
            });
          });
          cy.get('#drag-last-drag-end').should('have.text', 'none');

          const candidate = afterMove;
          dispatchPointer(handle, 'pointerup', { clientY: 380 });
          cy.wrap(candidate).as('candidate');
        });
      });
    });

    cy.get('#drag-status').should('contain', 'adopted');
    cy.get('#drag-last-drag-end').then(($value) => {
      cy.get('@candidate').then((candidate) => {
        expect(parseFloat($value.text())).to.be.closeTo(candidate, 3);
      });
    });

    // The adoption animation settles at the committed candidate - it must not
    // animate to the collapse target (0) nor back to the old auto layout.
    cy.wait(2300);
    cy.get('@candidate').then((candidate) => {
      paintedHeight().should('be.closeTo', candidate, 3);
      inlineHeight().should('be.closeTo', candidate, 3);
      cy.get('#drag-last-animation-end').then(($value) => {
        expect(parseFloat($value.text())).to.be.closeTo(candidate, 3);
      });
    });
  });

  it('previews continuously while dragging and commits on release', () => {
    dragPointer('pointerdown', 200);
    cy.wait(0);
    inlineHeight().should('equal', 0);

    dragPointer('pointermove', 250);
    cy.wait(0);
    inlineHeight().should('be.closeTo', 50, 2);

    dragPointer('pointermove', 300);
    cy.wait(0);
    inlineHeight().should('be.closeTo', 100, 2);
    cy.get('#drag-last-animation-end').should('have.text', 'none');

    dragPointer('pointerup', 300);
    cy.get('#drag-last-drag-end').should('have.text', '100');

    // The committed value is already rendered; no flash back to 0.
    inlineHeight().should('be.closeTo', 100, 2);
    cy.get('#drag-status').should('contain', 'adopted');

    // The adoption transition settles at the committed value.
    cy.wait(700);
    inlineHeight().should('be.closeTo', 100, 2);
    cy.get('#drag-last-animation-end').should('have.text', '100');
  });

  it('rejects the candidate and animates back to the controlled height', () => {
    cy.get('#drag-accept-toggle').click();
    cy.get('#drag-set-height').click();
    cy.wait(700);
    inlineHeight().should('be.closeTo', 120, 2);

    dragPointer('pointerdown', 200);
    dragPointer('pointermove', 260);
    cy.wait(0);
    inlineHeight().should('be.closeTo', 180, 2);

    dragPointer('pointerup', 260);
    cy.get('#drag-last-drag-end').should('have.text', '180');
    cy.get('#drag-status').should('contain', 'rejected');

    cy.wait(700);
    inlineHeight().should('be.closeTo', 120, 2);
    cy.get('#drag-last-animation-end').should('have.text', '120');
  });

  it('cancels with Escape and pointercancel without committing', () => {
    cy.get('#drag-set-height').click();
    cy.wait(700);
    inlineHeight().should('be.closeTo', 120, 2);

    dragPointer('pointerdown', 200);
    dragPointer('pointermove', 280);
    cy.wait(0);
    inlineHeight().should('be.closeTo', 200, 2);

    keyDownOnHandle('Escape');
    cy.get('#drag-last-drag-end').should('have.text', 'none');
    cy.wait(700);
    inlineHeight().should('be.closeTo', 120, 2);

    dragPointer('pointerdown', 200);
    dragPointer('pointermove', 280);
    dragPointer('pointercancel', 280);
    cy.get('#drag-last-drag-end').should('have.text', 'none');
    cy.wait(700);
    inlineHeight().should('be.closeTo', 120, 2);
  });

  it('tracks content that shrinks mid-drag and keeps dragging', () => {
    // Start the preview first, so the collapsed content is measurable.
    dragPointer('pointerdown', 200);
    cy.wait(0);

    naturalContentHeight().then((natural) => {
      dragPointer('pointermove', 200 + natural + 100);
      cy.wait(0);
      inlineHeight().should('be.closeTo', natural, 2);

      // Make the content shorter while dragging.
      cy.get('#drag-shrink-content').click();
      cy.wait(0);

      naturalContentHeight().then((shrunkNatural) => {
        expect(shrunkNatural).to.be.lessThan(natural);

        // The out-of-range preview shrinks to the new natural height.
        dragPointer('pointermove', 200 + natural + 100);
        cy.wait(0);
        inlineHeight().should('be.closeTo', shrunkNatural, 2);

        // Further movement can still adjust it (clamped to the short content).
        dragPointer('pointermove', 240);
        cy.wait(0);
        const expected = Math.min(40, shrunkNatural);
        inlineHeight().should('be.closeTo', expected, 2);
      });

      dragPointer('pointerup', 240);
    });
  });
});
