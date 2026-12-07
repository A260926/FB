/// <reference types="Cypress" />

/**
 * Per-channel display capacity, queuing and pause/resume coverage.
 *
 * These specs drive the demo's Notyf instance directly through the global
 * `notyf` reference created by `demo/scripts/script-test.js`, and use Cypress'
 * controllable clock (`cy.clock` / `cy.tick`) plus explicit DOM events
 * (`animationend`, `mouseenter`/`mouseleave`, `visibilitychange`) so no test
 * depends on real animation or wall-clock time.
 */
context('Notyf channels', () => {
  const CAPACITY = {
    duration: 1000,
    channels: { upload: 2, system: 1 },
    dismissible: false,
  };

  const TOASTS = '.notyf__toast';

  function init(config) {
    cy.window().invoke('setConfiguration', config);
    cy.get('#init-btn').click();
  }

  function toastWithMessage(message) {
    return cy.get(TOASTS).filter((_, toast) => {
      return toast.querySelector('.notyf__message').textContent === message;
    });
  }

  beforeEach(() => {
    cy.clock();
    cy.visit('/');
    cy.viewport(800, 800);
  });

  it('shows an upload channel and a system channel in parallel, queueing the overflow', () => {
    init(CAPACITY);
    cy.window().then((win) => {
      win.notyf.success({ message: 'upload 1', channel: 'upload', duration: 1000 });
      win.notyf.success({ message: 'upload 2', channel: 'upload', duration: 1000 });
      win.notyf.success({ message: 'upload 3', channel: 'upload', duration: 1000 });
      win.notyf.error({ message: 'system 1', channel: 'system', duration: 1000 });
      win.notyf.error({ message: 'system 2', channel: 'system', duration: 1000 });

      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 2, visible: 2, queued: 1 });
      expect(win.notyf.getChannel('system')).to.deep.equal({ capacity: 1, visible: 1, queued: 1 });
    });
    cy.get(TOASTS).should('have.length', 3);
    toastWithMessage('upload 3').should('not.exist');
    toastWithMessage('system 2').should('not.exist');

    cy.window().then((win) => {
      const firstUpload = win.notyf.notifications.toArray()[0];
      win.notyf.dismiss(firstUpload);
    });
    cy.get(`${TOASTS}.notyf__toast--disappear`).trigger('animationend');

    // Only the upload slot was released: system is untouched.
    cy.get(TOASTS).should('have.length', 3);
    toastWithMessage('upload 3').should('exist');
    cy.window().then((win) => {
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 2, visible: 2, queued: 0 });
      expect(win.notyf.getChannel('system')).to.deep.equal({ capacity: 1, visible: 1, queued: 1 });
    });
  });

  it('dismissing a queued notification does not evict any other notification', () => {
    init({ duration: 0, channels: { upload: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'a', channel: 'upload' });
      const b = win.notyf.success({ message: 'b', channel: 'upload' });
      const c = win.notyf.success({ message: 'c', channel: 'upload' });
      // Cancelling `b` must leave `c` queued and `a` visible.
      win.notyf.dismiss(b);
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 1, visible: 1, queued: 1 });
      win.messages = { b, c };
      win.notyf.dismiss(win.notyf.notifications.toArray()[0]); // start closing a
    });
    cy.get(`${TOASTS}.notyf__toast--disappear`).trigger('animationend');
    // `c` was promoted by identity; `b` never appears.
    cy.window().then((win) => {
      expect(win.notyf.notifications.indexOf(win.messages.c)).to.equal(0);
      expect(win.notyf.notifications.indexOf(win.messages.b)).to.equal(-1);
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 1, visible: 1, queued: 0 });
    });
    cy.get(TOASTS).should('have.length', 1);
    toastWithMessage('c').should('exist');
    toastWithMessage('b').should('not.exist');
  });

  it('starts the duration only once a queued notification is displayed', () => {
    init({ duration: 1000, channels: { upload: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'first', channel: 'upload', duration: 1000 });
      win.notyf.success({ message: 'second', channel: 'upload', duration: 1000 });
      win.notyf.dismiss(win.notyf.notifications.toArray()[0]);
    });
    cy.get(`${TOASTS}.notyf__toast--disappear`).trigger('animationend');
    toastWithMessage('second').should('exist');

    cy.tick(999);
    toastWithMessage('second').should('exist');

    cy.tick(1); // second's own 1000ms elapsed: closing starts
    cy.tick(600); // fallback removal, since the test environment emits no animation event
    cy.get(TOASTS).should('have.length', 0);
  });

  it('pauses the remaining duration while hovered and resumes without refilling', () => {
    init({ duration: 1000, channels: { upload: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'hover me', channel: 'upload', duration: 1000 });
    });
    cy.tick(400);
    cy.get(TOASTS).trigger('mouseenter');
    cy.tick(5000); // paused: must not close
    cy.get(TOASTS).should('have.length', 1);

    cy.get(TOASTS).trigger('mouseleave');
    cy.tick(599);
    cy.get(TOASTS).should('have.length', 1);
    cy.tick(1);
    cy.tick(600);
    cy.get(TOASTS).should('have.length', 0);
  });

  it('pauses the remaining duration while the page is hidden', () => {
    init({ duration: 1000, channels: { upload: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'hidden page', channel: 'upload', duration: 1000 });
    });
    cy.tick(300);
    cy.window().then((win) => {
      Object.defineProperty(win.document, 'hidden', { configurable: true, value: true });
      win.document.dispatchEvent(new win.Event('visibilitychange'));
    });
    cy.tick(5000);
    cy.get(TOASTS).should('have.length', 1);

    cy.window().then((win) => {
      Object.defineProperty(win.document, 'hidden', { configurable: true, value: false });
      win.document.dispatchEvent(new win.Event('visibilitychange'));
    });
    cy.tick(699);
    cy.get(TOASTS).should('have.length', 1);
    cy.tick(1);
    cy.tick(600);
    cy.get(TOASTS).should('have.length', 0);
  });

  it('releases a channel slot at most once when close events are duplicated', () => {
    init({ duration: 0, channels: { upload: 2 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'u1', channel: 'upload' });
      win.notyf.success({ message: 'u2', channel: 'upload' });
      win.notyf.success({ message: 'u3', channel: 'upload' });
      win.notyf.success({ message: 'u4', channel: 'upload' });
      win.notyf.dismiss(win.notyf.notifications.toArray()[0]);
    });
    cy.get(`${TOASTS}.notyf__toast--disappear`)
      .trigger('animationend')
      .trigger('animationend')
      .trigger('webkitAnimationEnd')
      .trigger('animationend');

    // Exactly one slot released: two listed, one still queued.
    cy.get(TOASTS).should('have.length', 2);
    cy.window().then((win) => {
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 2, visible: 2, queued: 1 });
      expect(win.notyf.notifications.length).to.equal(2);
    });
  });

  it('dismissAll empties queues and does not refill them when animations finish', () => {
    init({ duration: 0, channels: { upload: 1, system: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'u1', channel: 'upload' });
      win.notyf.success({ message: 'u2', channel: 'upload' });
      win.notyf.error({ message: 's1', channel: 'system' });
      win.notyf.dismiss(win.notyf.notifications.toArray()[0]); // closing in flight
      win.notyf.dismissAll();
      expect(win.notyf.notifications.length).to.equal(0);
    });
    cy.get(`${TOASTS}.notyf__toast--disappear`).trigger('animationend');
    cy.tick(600);
    cy.get(TOASTS).should('have.length', 0);
    cy.window().then((win) => {
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 1, visible: 0, queued: 0 });
      expect(win.notyf.getChannel('system')).to.deep.equal({ capacity: 1, visible: 0, queued: 0 });
    });
  });

  it('falls back to a bounded removal when no animation event is emitted', () => {
    init({ duration: 0, channels: { upload: 1 } });
    cy.window().then((win) => {
      win.notyf.success({ message: 'blocking', channel: 'upload' });
      win.notyf.success({ message: 'waiting', channel: 'upload' });
      win.notyf.dismiss(win.notyf.notifications.toArray()[0]);
      expect(win.notyf.getChannel('upload').queued).to.equal(1);
    });
    cy.tick(600); // no animationend emitted on purpose
    toastWithMessage('waiting').should('exist');
    cy.window().then((win) => {
      expect(win.notyf.getChannel('upload')).to.deep.equal({ capacity: 1, visible: 1, queued: 0 });
    });
  });
});
