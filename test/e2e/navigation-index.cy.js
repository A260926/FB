/// <reference types="cypress" />

// Browser regression tests for the lifecycle navigation index demonstrated by
// the custom-element page at test/demo/navigation-index.html. The page runs
// the real src/index.js module in the browser (real layout, real shadow DOM,
// real MutationObserver/slotchange).

describe('navigation index custom-element demo', () => {
  beforeEach(() => {
    cy.visit('./test/demo/navigation-index.html');
    cy.window().should('have.property', '__navDemo');
  });

  it('defines the props-panel custom element and matches a full tabbable query', () => {
    cy.get('props-panel#props-panel').should('exist');

    cy.window().then((win) => {
      expect(win.customElements.get('props-panel'), 'custom element registered')
        .to.exist;

      const demo = win.__navDemo;
      const sequence = demo.getSequence();

      expect(
        sequence.length,
        'index should contain tabbable nodes'
      ).to.be.greaterThan(0);
      // The index order must be exactly one complete tabbable() query.
      expect(sequence).to.deep.equal(demo.getStaticSequence());

      // Every id in the sequence resolves to a real connected DOM node
      // (light DOM or the open shadow root).
      sequence.forEach((id) => {
        const node = demo.findNode(id);
        expect(node, `node for ${id}`).to.not.equal(null);
        expect(node.isConnected, `${id} is connected`).to.equal(true);
      });
    });
  });

  it('walks next/previous through the real Tab order and returns original nodes', () => {
    cy.window().then((win) => {
      const demo = win.__navDemo;
      const sequence = demo.getSequence();

      const forward = [];
      for (let i = 0; i < sequence.length; i += 1) {
        forward.push(demo.next());
      }
      expect(forward).to.deep.equal(sequence);

      // Linear (non-wrapping) boundary: the cursor stays on the last node.
      expect(demo.next()).to.equal(null);

      // Walking all the way back returns seq[len-2] ... seq[0].
      const backward = [];
      for (let i = 0; i < sequence.length - 1; i += 1) {
        backward.push(demo.previous());
      }
      expect(backward).to.deep.equal(sequence.slice(0, -1).reverse());

      // At the first node, previous stops at the boundary without moving.
      expect(demo.previous()).to.equal(null);

      const current = demo.getCurrentNode();
      expect(current).to.equal(demo.findNode(sequence[0]));
    });
  });

  it('updates the current indicator when the toolbar buttons are clicked', () => {
    cy.get('#current-id').should('have.text', '—');

    cy.get('#btn-next').click();
    cy.window().then((win) => {
      const first = win.__navDemo.getSequence()[0];
      cy.get('#current-id').should('have.text', first);
      cy.get('.chip.current').should('have.data', 'id', first);
    });

    cy.get('#btn-next').click();
    cy.window().then((win) => {
      const second = win.__navDemo.getSequence()[1];
      cy.get('#current-id').should('have.text', second);
    });

    cy.get('#btn-prev').click();
    cy.window().then((win) => {
      const first = win.__navDemo.getSequence()[0];
      cy.get('#current-id').should('have.text', first);
    });
  });

  it('keeps the index aligned with tabbable() after panel mutations', () => {
    let beforeDisable;
    cy.window().then((win) => {
      beforeDisable = win.__navDemo.getSequence();
    });

    // Disable the shadow fieldset: shadow-native controls inside the disabled
    // fieldset drop (the first legend has no controls), while slotted light
    // nodes keep their own tree ancestry. The async handle flushes the
    // MutationObserver/slotchange round before resolving.
    cy.window().then((win) => win.__navDemo.toggleFieldsetDisabled());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      const sequence = demo.getSequence();
      expect(sequence).to.deep.equal(demo.getStaticSequence());
      expect(sequence).to.not.include('shadow-input');
      expect(sequence).to.not.include('shadow-action');
      // The mutation must actually have changed the indexed order/set.
      expect(sequence).to.not.deep.equal(beforeDisable);
    });

    // Move a slotted node to the end of the host.
    cy.window().then((win) => win.__navDemo.moveFirstFieldToEnd());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.getSequence()).to.deep.equal(demo.getStaticSequence());
    });

    // Add a new slotted field.
    cy.window().then((win) => win.__navDemo.addField());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      const sequence = demo.getSequence();
      expect(sequence).to.deep.equal(demo.getStaticSequence());
      expect(sequence).to.include('field-extra-1');
    });

    // Rename the fields slot (assignment scope changes).
    cy.window().then((win) => win.__navDemo.renameSlot());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.getSequence()).to.deep.equal(demo.getStaticSequence());
    });

    // Re-enable the fieldset and rename the slot back.
    cy.window().then((win) => win.__navDemo.toggleFieldsetDisabled());
    cy.window().then((win) => win.__navDemo.renameSlot());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.getSequence()).to.deep.equal(demo.getStaticSequence());
    });
  });

  it('tracks replacing shadow root content', () => {
    cy.window().then((win) => win.__navDemo.replaceShadowContent());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      const sequence = demo.getSequence();
      expect(sequence).to.deep.equal(demo.getStaticSequence());
      expect(sequence).to.include('replaced-one');
      expect(sequence).to.include('replaced-two');
      expect(sequence).to.include('replaced-three');
      // Old shadow/slot candidates are gone and never returned.
      expect(sequence).to.not.include('shadow-action');
      expect(sequence).to.not.include('field-name');
    });

    // Navigation still returns the new original nodes (positive tabindex first).
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.next()).to.equal('replaced-three');
    });
  });

  it('tracks the container being disconnected and reconnected', () => {
    cy.window().then((win) => win.__navDemo.disconnect());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.isConnected()).to.equal(false);
      // With the default display check, a detached tree has no visible
      // candidates; the index must agree with a fresh static query.
      expect(demo.getSequence()).to.deep.equal(demo.getStaticSequence());
    });

    cy.window().then((win) => win.__navDemo.reconnect());
    cy.window().then((win) => {
      const demo = win.__navDemo;
      expect(demo.isConnected()).to.equal(true);
      const sequence = demo.getSequence();
      expect(sequence.length).to.be.greaterThan(0);
      expect(sequence).to.deep.equal(demo.getStaticSequence());
    });
  });

  it('releases observers and slotchange listeners after dispose and repeated mounts', () => {
    cy.window().then((win) => {
      const demo = win.__navDemo;

      // Start from a clean slate: dispose the auto-mounted index.
      demo.unmount();
      const before = demo.getStats();

      // Five balanced mount/dispose cycles.
      for (let cycle = 0; cycle < 5; cycle += 1) {
        demo.mount();
        demo.unmount();
      }
      const after = demo.getStats();

      // Exactly one observer per mount, one disconnect per dispose.
      expect(after.observersCreated - before.observersCreated).to.equal(5);
      expect(
        after.observersDisconnected - before.observersDisconnected
      ).to.equal(5);

      // Every slot gets a slotchange listener on mount and it is removed on
      // dispose, so the listener counts stay balanced.
      const added = after.slotchangeAdded - before.slotchangeAdded;
      const removed = after.slotchangeRemoved - before.slotchangeRemoved;
      expect(added).to.be.greaterThan(0);
      expect(removed).to.equal(added);

      // Repeated mounting still produces a working, correct index.
      demo.mount();
      const sequence = demo.getSequence();
      expect(sequence.length).to.be.greaterThan(0);
      expect(sequence).to.deep.equal(demo.getStaticSequence());

      // The original static API is unaffected by all the index churn.
      expect(demo.staticIsolationCheck().equal).to.equal(true);

      // Dispose the final mount and verify its own observer/listener release
      // via the stat deltas around that final cycle. The demo panel has three
      // slots (title, fields, footer), each with one slotchange listener.
      const beforeFinalDispose = demo.getStats();
      demo.unmount();
      const afterFinalDispose = demo.getStats();
      expect(
        afterFinalDispose.observersDisconnected -
          beforeFinalDispose.observersDisconnected
      ).to.equal(1);
      expect(
        afterFinalDispose.slotchangeRemoved -
          beforeFinalDispose.slotchangeRemoved
      ).to.equal(3);
      expect(
        afterFinalDispose.slotchangeAdded - beforeFinalDispose.slotchangeAdded
      ).to.equal(0);
    });
  });

  it('does not let index caching affect the static tabbable API', () => {
    cy.window().then((win) => {
      const demo = win.__navDemo;
      const result = demo.staticIsolationCheck();
      expect(result.equal).to.equal(true);
      expect(result.before.length).to.be.greaterThan(0);
      expect(result.after).to.deep.equal(result.before);
    });
  });
});
