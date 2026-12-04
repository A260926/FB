// Browser checks for the drag handle API.
//
// These run in a real browser (Cypress) against test/test.tsx, where the
// browser owns layout and CSS transitions. The jsdom suite in
// test/height-drag.tsx covers the math and event edge cases; this file checks
// the visuals: a drag taking over an unfinished transition, the preview not
// jumping, and the release settling on the committed height.
//
// Each command reads from the live DOM at the step it runs, so assertions are
// not based on values sampled before an animation.

const HANDLE = '#test-drag-handle';
const OUTER = '#test-drag';
const CANDIDATES = '#test-drag-candidates';

function dispatchPointer(win, type, clientY) {
  const event = new win.PointerEvent(type, {
    bubbles: true,
    cancelable: true,
    pointerId: 1,
    pointerType: 'mouse',
    isPrimary: true,
    button: 0,
    buttons: type === 'pointerup' ? 0 : 1,
    clientY,
  });

  const target = type === 'pointerdown' ? win.document.querySelector(HANDLE) : win;
  target.dispatchEvent(event);
}

function handleY(win) {
  return win.document.querySelector(HANDLE).getBoundingClientRect().top;
}

function visibleHeight(win) {
  return win.document.querySelector(OUTER).getBoundingClientRect().height;
}

describe('Height drag handle', function () {
  it('follows the pointer and commits the accepted candidate', function () {
    cy.visit('http://localhost:8080');

    cy.get(OUTER).should('have.css', 'height', '0px');

    cy.window().then((win) => {
      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
      dispatchPointer(win, 'pointermove', start + 100);
    });

    cy.get(OUTER).then(($el) => {
      // The preview is direct: the pixel candidate, no transition, no delay.
      cy.expect(parseFloat($el[0].style.height)).to.be.within(99, 101);
      cy.expect($el[0].style.transition).to.equal('none');
    });

    cy.window().then((win) => {
      dispatchPointer(win, 'pointerup', handleY(win) + 100);
    });

    // The page accepted the candidate, so the component commits to it.
    cy.wait(400);
    cy.get(OUTER).should('have.css', 'height', '100px');
    cy.window().its('__lastDragCandidate').should('be.within', 99, 101);
  });

  it('restores the controlled height when the page rejects the candidate', function () {
    cy.visit('http://localhost:8080');

    cy.window().then((win) => {
      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
      dispatchPointer(win, 'pointermove', start + 20);
    });

    cy.get(OUTER).then(($el) => {
      cy.expect(parseFloat($el[0].style.height)).to.be.within(19, 21);
    });

    // Below the page's threshold: the page keeps height 0.
    cy.window().then((win) => {
      dispatchPointer(win, 'pointerup', handleY(win) + 20);
    });

    cy.wait(400);
    cy.get(OUTER).should('have.css', 'height', '0px');
    cy.get('#test-drag-candidates').should('have.text', '20');
  });

  it('takes over an unfinished height transition without jumping', function () {
    cy.visit('http://localhost:8080');

    // Open the details, then ask for a small height while a transition is
    // running to the 220px content. The 300ms transition to 100px is
    // interrupted midway.
    cy.get('#test-drag-apply').click();
    cy.wait(200);
    cy.get('#test-drag-apply-100').click();
    cy.wait(120);

    cy.window().then((win) => {
      // Sample the visible height immediately before starting the drag.
      const visibleBefore = visibleHeight(win);
      cy.expect(visibleBefore).to.be.greaterThan(0);
      cy.expect(visibleBefore).to.be.lessThan(220);
      cy.wrap(visibleBefore).as('visibleBefore');

      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
    });

    cy.get(OUTER).then(($el) => {
      cy.get('@visibleBefore').then((visibleBefore) => {
        // The preview starts from what is actually visible, not from the
        // rendered target, so there is no jump. A small drift is expected
        // because the interrupted transition keeps running until the preview.
        const previewStart = parseFloat($el[0].style.height);
        cy.expect(previewStart).to.be.within(visibleBefore - 8, visibleBefore + 8);
        cy.expect(previewStart).to.be.lessThan(220);
        cy.wrap(previewStart).as('previewStart');
      });
      cy.expect($el[0].style.transition).to.equal('none');
    });

    cy.window().then((win) => {
      dispatchPointer(win, 'pointermove', handleY(win) + 60);
    });

    // The preview moved down by the pointer delta (clamped to the content).
    cy.get('@previewStart').then((previewStart) => {
      cy.get(OUTER).then(($el) => {
        cy.expect(parseFloat($el[0].style.height)).to.be.within(
          Math.min(previewStart + 60, 220) - 1,
          Math.min(previewStart + 60, 220) + 1
        );
        cy.wrap(parseFloat($el[0].style.height)).as('previewHeight');
      });
    });

    // Let the old animation completion fire; the preview must not move.
    cy.wait(250);
    cy.get('@previewHeight').then((previewHeight) => {
      cy.get(OUTER).then(($el) => {
        cy.expect(parseFloat($el[0].style.height)).to.be.within(
          previewHeight - 0.5,
          previewHeight + 0.5
        );
      });
    });

    cy.window().then((win) => {
      dispatchPointer(win, 'pointerup', handleY(win) + 60);
    });

    // The page accepts the candidate, so the height settles there.
    cy.wait(400);
    cy.get('@previewHeight').then((previewHeight) => {
      cy.get(OUTER).then(($el) => {
        cy.expect(parseFloat($el[0].style.height)).to.be.within(
          previewHeight - 1,
          previewHeight + 1
        );
      });
    });
  });

  it('lets the page win when the height changes mid-drag', function () {
    cy.visit('http://localhost:8080');

    cy.window().then((win) => {
      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
      dispatchPointer(win, 'pointermove', start + 100);
    });

    cy.get(OUTER).then(($el) => {
      cy.expect(parseFloat($el[0].style.height)).to.be.within(99, 101);
    });

    // Collapse from the page while the drag is still active.
    cy.get('#test-drag-collapse').click();

    cy.get(OUTER).then(($el) => {
      cy.expect($el[0].style.height).to.equal('0px');
      cy.expect($el[0].style.transition).to.contain('300ms');
    });

    // The late release must not commit.
    cy.window().then((win) => {
      dispatchPointer(win, 'pointerup', handleY(win) + 100);
    });

    cy.wait(400);
    cy.get(OUTER).should('have.css', 'height', '0px');
    cy.get(CANDIDATES).should('have.text', '');
  });

  it('clamps the preview when the content gets shorter mid-drag', function () {
    cy.visit('http://localhost:8080');

    cy.window().then((win) => {
      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
      dispatchPointer(win, 'pointermove', start + 200);
    });

    cy.get('#test-drag-content').then(($content) => {
      const contentHeight = $content[0].offsetHeight;
      cy.get(OUTER).then(($el) => {
        // Clamped to the natural content height, not to the clipped preview.
        cy.expect(parseFloat($el[0].style.height)).to.be.within(
          contentHeight - 1,
          contentHeight + 1
        );
      });
    });

    // Content shrinks; the next pointer move pulls the preview into range.
    cy.get('#test-drag-shrink').click();
    cy.window().then((win) => {
      dispatchPointer(win, 'pointermove', handleY(win) + 200);
    });

    cy.get('#test-drag-content').then(($content) => {
      const shorterContent = $content[0].offsetHeight;
      cy.get(OUTER).then(($el) => {
        cy.expect(parseFloat($el[0].style.height)).to.be.within(
          shorterContent - 1,
          shorterContent + 1
        );
      });
    });

    // Growing the content again does not snap the preview to fill it.
    cy.get('#test-drag-grow').click();
    cy.get(OUTER).then(($el) => {
      cy.expect(parseFloat($el[0].style.height)).to.be.within(59, 61);
    });

    // A later pointer move still adjusts within the larger content bound.
    cy.window().then((win) => {
      dispatchPointer(win, 'pointermove', handleY(win) + 200);
    });
    cy.get('#test-drag-content').then(($content) => {
      const grownContent = $content[0].offsetHeight;
      cy.get(OUTER).then(($el) => {
        cy.expect(parseFloat($el[0].style.height)).to.be.at.most(grownContent + 1);
      });
    });

    cy.window().then((win) => {
      dispatchPointer(win, 'pointerup', handleY(win) + 200);
    });
    cy.wait(400);
  });

  it('cancels the preview on Escape without committing', function () {
    cy.visit('http://localhost:8080');

    cy.window().then((win) => {
      const start = handleY(win);
      dispatchPointer(win, 'pointerdown', start);
      dispatchPointer(win, 'pointermove', start + 100);
    });

    cy.get(OUTER).then(($el) => {
      cy.expect(parseFloat($el[0].style.height)).to.be.within(99, 101);
    });

    cy.window().then((win) => {
      win.dispatchEvent(
        new win.KeyboardEvent('keydown', {
          key: 'Escape',
          bubbles: true,
          cancelable: true,
        })
      );
    });

    cy.wait(400);
    cy.get(OUTER).should('have.css', 'height', '0px');
    cy.get(CANDIDATES).should('have.text', '');
  });
});
