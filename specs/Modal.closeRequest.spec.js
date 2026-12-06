/* eslint-env mocha */
import React from "react";
import ReactDOM from "react-dom";
import should from "should";
import sinon from "sinon";
import Modal from "react-modal";
import { resetState as ariaAppHiderResetState } from "react-modal/helpers/ariaAppHider";
import { resetState as bodyTrapReset } from "react-modal/helpers/bodyTrap";
import { resetState as classListReset } from "react-modal/helpers/classList";
import { resetState as focusManagerReset } from "react-modal/helpers/focusManager";
import { resetState as portalInstancesReset } from "react-modal/helpers/portalOpenInstances";
import { mcontent, moverlay, clickAt, escKeyDown, withModal } from "./helper";

const isDocumentWithReactModalOpenClass = () =>
  document.body.classList.contains("ReactModal__Body--open");

const flush = () => new Promise(resolve => setTimeout(resolve, 0));

/**
 * Render a controlled Modal into a fresh node. The returned object exposes the
 * current modal instance, a way to change props (simulating the caller updating
 * `isOpen`) and a teardown helper. Because `isOpen` is controlled by the
 * caller, `onRequestClose` never changes it implicitly.
 */
function renderControlled(initialProps = {}) {
  const node = document.createElement("div");
  document.body.appendChild(node);
  let modal = null;
  const baseProps = { ariaHideApp: false, isOpen: true, ...initialProps };
  const render = props => {
    ReactDOM.render(
      <Modal ref={ref => (modal = ref)} {...baseProps} {...props} />,
      node
    );
  };
  render({ isOpen: true });
  return {
    get modal() {
      return modal;
    },
    update: props => render(props),
    unmount: () => {
      ReactDOM.unmountComponentAtNode(node);
      node.parentNode && node.parentNode.removeChild(node);
    }
  };
}

/** A confirm function whose returned promises can be settled by the test. */
function createDeferredConfirm() {
  const calls = [];
  const confirm = options =>
    new Promise(resolve => {
      calls.push({ options, resolve });
    });
  confirm.calls = calls;
  return confirm;
}

/** Run async work and always tear down the controlled modals it created. */
async function withControlled(modals, work) {
  try {
    await work();
  } finally {
    modals.forEach(modal => modal.unmount());
  }
}

export default () => {
  afterEach("clean up", () => {
    bodyTrapReset();
    classListReset();
    focusManagerReset();
    portalInstancesReset();
    ariaAppHiderResetState();
  });

  describe("beforeRequestClose", () => {
    it("keeps the sync behavior when no confirmation function is given", () => {
      const onRequestClose = sinon.spy();
      withModal({ isOpen: true, onRequestClose }, null, modal => {
        escKeyDown(mcontent(modal));
        onRequestClose.calledOnce.should.be.ok();
        clickAt(moverlay(modal));
        onRequestClose.calledTwice.should.be.ok();
      });
    });

    it("passes escape reason and event and only notifies after confirmation", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        escKeyDown(mcontent(controlled.modal));
        beforeRequestClose.calls.length.should.eql(1);
        beforeRequestClose.calls[0].options.reason.should.eql("escape");
        beforeRequestClose.calls[0].options.event.should.be.ok();
        onRequestClose.called.should.not.be.ok();

        beforeRequestClose.calls[0].resolve(true);
        await flush();
        onRequestClose.calledOnce.should.be.ok();
        controlled.modal.portal.state.isOpen.should.be.ok();
      });
    });

    it("rejecting the confirmation cancels the request", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = sinon.stub().returns(Promise.resolve(false));
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        (await controlled.modal.requestClose()).should.eql(false);
        onRequestClose.called.should.not.be.ok();
      });
    });

    it("only a strict true confirms; other truthy values cancel", async () => {
      const cases = [false, undefined, null, 1, "true", {}];
      for (const value of cases) {
        const onRequestClose = sinon.spy();
        const beforeRequestClose = sinon.stub().returns(value);
        const controlled = renderControlled({
          onRequestClose,
          beforeRequestClose
        });
        await withControlled([controlled], async () => {
          (await controlled.modal.requestClose()).should.eql(false);
          onRequestClose.called.should.not.be.ok();
        });
      }
    });

    it("passes overlay reason/event and null event for requestClose()", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        clickAt(moverlay(controlled.modal));
        beforeRequestClose.calls[0].options.reason.should.eql("overlay");
        beforeRequestClose.calls[0].options.event.should.be.ok();
        beforeRequestClose.calls[0].resolve(false);
        await flush();
        onRequestClose.called.should.not.be.ok();

        const promise = controlled.modal.requestClose();
        beforeRequestClose.calls[1].options.reason.should.eql("programmatic");
        should(beforeRequestClose.calls[1].options.event).be.exactly(null);
        beforeRequestClose.calls[1].resolve(true);
        (await promise).should.eql(true);
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("does not close the controlled modal by itself", () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = sinon.stub().returns(true);
      withModal(
        { isOpen: true, onRequestClose, beforeRequestClose },
        null,
        modal => {
          escKeyDown(mcontent(modal));
          onRequestClose.calledOnce.should.be.ok();
          modal.portal.state.isOpen.should.be.ok();
          modal.props.isOpen.should.be.ok();
        }
      );
    });
  });

  describe("coalescing concurrent requests", () => {
    it("Escape, overlay click and requestClose() share one confirmation", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        escKeyDown(mcontent(controlled.modal));
        clickAt(moverlay(controlled.modal));
        const buttonPromise = controlled.modal.requestClose();

        beforeRequestClose.calls.length.should.eql(1);
        beforeRequestClose.calls[0].options.reason.should.eql("escape");
        beforeRequestClose.calls[0].options.event.should.be.ok();

        beforeRequestClose.calls[0].resolve(true);
        const results = await Promise.all([
          buttonPromise,
          controlled.modal.requestClose(),
          controlled.modal.requestClose()
        ]);
        results.should.eql([true, true, true]);
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("returns the same promise for coalesced button entries", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        const first = controlled.modal.requestClose();
        const second = controlled.modal.requestClose();
        first.should.equal(second);
        beforeRequestClose.calls[0].resolve(true);
        await Promise.all([first, second]);
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("a rejected confirmation lets the next action retry", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = sinon.stub();
      beforeRequestClose.onFirstCall().returns(Promise.resolve(false));
      beforeRequestClose.onSecondCall().returns(Promise.resolve(true));
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        (await controlled.modal.requestClose()).should.eql(false);
        onRequestClose.called.should.not.be.ok();
        (await controlled.modal.requestClose()).should.eql(true);
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("swallows thrown and rejected confirmations without unhandled rejections", async () => {
      const throwing = sinon.stub().throws(new Error("boom"));
      const controlledA = renderControlled({ beforeRequestClose: throwing });
      await withControlled([controlledA], async () => {
        (await controlledA.modal.requestClose()).should.eql(false);
      });

      const rejecting = sinon.stub().returns(Promise.reject(new Error("nope")));
      const controlledB = renderControlled({ beforeRequestClose: rejecting });
      await withControlled([controlledB], async () => {
        (await controlledB.modal.requestClose()).should.eql(false);
      });
    });

    it("resolves false and rethrows onRequestClose errors asynchronously", async () => {
      const beforeRequestClose = sinon.stub().returns(true);
      const onRequestClose = sinon.stub().throws(new Error("handler boom"));
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        (await controlled.modal.requestClose()).should.eql(false);
        // The lock is released so the caller can try again.
        await flush();
        beforeRequestClose.calledOnce.should.be.ok();
      });
    });
  });

  describe("request lock after a confirmed request", () => {
    it("does not repeat confirmation or notification before isOpen is false", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = sinon.stub().returns(true);
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        (await controlled.modal.requestClose()).should.eql(true);
        beforeRequestClose.calledOnce.should.be.ok();
        onRequestClose.calledOnce.should.be.ok();

        escKeyDown(mcontent(controlled.modal));
        clickAt(moverlay(controlled.modal));
        (await controlled.modal.requestClose()).should.eql(true);
        beforeRequestClose.calledOnce.should.be.ok();
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("does not add the lock without a confirmation function", () => {
      const onRequestClose = sinon.spy();
      withModal({ isOpen: true, onRequestClose }, null, modal => {
        escKeyDown(mcontent(modal));
        escKeyDown(mcontent(modal));
        onRequestClose.calledTwice.should.be.ok();
      });
    });
  });

  describe("external close", () => {
    it("force-closes without confirmation and invalidates the pending request", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        const pending = controlled.modal.requestClose();
        controlled.update({ isOpen: false });

        // The interrupted wait resolves immediately, without the confirmer.
        (await pending).should.eql(false);
        onRequestClose.called.should.not.be.ok();

        // A late confirmation result must not notify anything.
        beforeRequestClose.calls[0].resolve(true);
        await flush();
        onRequestClose.called.should.not.be.ok();
      });
    });

    it("can reopen after an external close and request again", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      await withControlled([controlled], async () => {
        const first = controlled.modal.requestClose();
        controlled.update({ isOpen: false });
        (await first).should.eql(false);

        controlled.update({ isOpen: true });
        const second = controlled.modal.requestClose();
        beforeRequestClose.calls[1].options.reason.should.eql("programmatic");
        beforeRequestClose.calls[1].resolve(true);
        (await second).should.eql(true);
        onRequestClose.calledOnce.should.be.ok();
      });
    });

    it("returns false while closing and after unmount", async () => {
      const onRequestClose = sinon.spy();
      const controlled = renderControlled({ onRequestClose });
      const instance = controlled.modal;
      controlled.update({ isOpen: false, closeTimeoutMS: 50 });
      (await instance.requestClose()).should.eql(false);
      onRequestClose.called.should.not.be.ok();
      should(instance.portal.state.beforeClose).be.ok();
      controlled.unmount();
      (await instance.requestClose()).should.eql(false);
    });
  });

  describe("unmount", () => {
    it("settles a pending confirmation as false and ignores the late result", async () => {
      const onRequestClose = sinon.spy();
      const beforeRequestClose = createDeferredConfirm();
      const controlled = renderControlled({
        onRequestClose,
        beforeRequestClose
      });
      const promise = controlled.modal.requestClose();
      controlled.unmount();
      (await promise).should.eql(false);
      beforeRequestClose.calls[0].resolve(true);
      await flush();
      onRequestClose.called.should.not.be.ok();
      isDocumentWithReactModalOpenClass().should.not.be.ok();
    });
  });

  describe("two simultaneously open modals", () => {
    it("keeps focus, aria-hidden and body class while awaiting confirmation", async () => {
      const appElement = document.createElement("div");
      document.body.appendChild(appElement);
      Modal.setAppElement(appElement);

      const firstRequest = sinon.spy();
      const secondRequest = sinon.spy();
      const firstConfirm = createDeferredConfirm();
      const first = renderControlled({
        ariaHideApp: true,
        onRequestClose: firstRequest,
        beforeRequestClose: firstConfirm
      });
      const second = renderControlled({
        ariaHideApp: true,
        onRequestClose: secondRequest
      });
      try {
        appElement.getAttribute("aria-hidden").should.eql("true");
        isDocumentWithReactModalOpenClass().should.be.ok();
        document.querySelectorAll(".ReactModal__Content").length.should.eql(2);

        escKeyDown(mcontent(first.modal));
        // While waiting, the portal stays interactive and the background
        // state remains in force.
        isDocumentWithReactModalOpenClass().should.be.ok();
        appElement.getAttribute("aria-hidden").should.eql("true");
        document.querySelectorAll(".ReactModal__Content").length.should.eql(2);
        const active = document.activeElement;
        const focusInside =
          mcontent(first.modal).contains(active) ||
          mcontent(second.modal).contains(active);
        focusInside.should.be.ok();

        firstConfirm.calls[0].resolve(true);
        await flush();
        firstRequest.calledOnce.should.be.ok();
        secondRequest.called.should.not.be.ok();
        // Still owned by the caller: no implicit close.
        document.querySelectorAll(".ReactModal__Content").length.should.eql(2);
      } finally {
        second.unmount();
        appElement.getAttribute("aria-hidden").should.eql("true");
        first.unmount();
        should(appElement.getAttribute("aria-hidden")).not.be.ok();
        isDocumentWithReactModalOpenClass().should.not.be.ok();
        appElement.parentNode.removeChild(appElement);
      }
    });

    it("scopes late results to their own modal when both reopen", async () => {
      const firstRequest = sinon.spy();
      const secondRequest = sinon.spy();
      const firstConfirm = createDeferredConfirm();
      const first = renderControlled({
        onRequestClose: firstRequest,
        beforeRequestClose: firstConfirm
      });
      const second = renderControlled({ onRequestClose: secondRequest });
      await withControlled([first, second], async () => {
        first.modal.requestClose();
        first.update({ isOpen: false });
        first.update({ isOpen: true });

        firstConfirm.calls[0].resolve(true);
        await flush();
        firstRequest.called.should.not.be.ok();
        secondRequest.called.should.not.be.ok();
      });
    });

    it("does not clear background state owned by another modal on unmount", async () => {
      const appElement = document.createElement("div");
      document.body.appendChild(appElement);
      Modal.setAppElement(appElement);
      const keepOpen = renderControlled({ ariaHideApp: true });
      try {
        const transient = renderControlled({ ariaHideApp: true });
        transient.unmount();
        appElement.getAttribute("aria-hidden").should.eql("true");
        isDocumentWithReactModalOpenClass().should.be.ok();
      } finally {
        keepOpen.unmount();
        should(appElement.getAttribute("aria-hidden")).not.be.ok();
        appElement.parentNode.removeChild(appElement);
      }
    });
  });

  describe("preserved close rules", () => {
    it("ignores plain content clicks but handles overlay clicks", () => {
      const beforeRequestClose = sinon.spy();
      withModal(
        { isOpen: true, onRequestClose: sinon.spy(), beforeRequestClose },
        null,
        modal => {
          clickAt(mcontent(modal));
          beforeRequestClose.called.should.not.be.ok();
          clickAt(moverlay(modal));
          beforeRequestClose.calledOnce.should.be.ok();
        }
      );
    });

    it("respects shouldCloseOnEsc and shouldCloseOnOverlayClick", () => {
      const beforeRequestClose = sinon.spy();
      withModal(
        {
          isOpen: true,
          beforeRequestClose,
          shouldCloseOnEsc: false,
          shouldCloseOnOverlayClick: false
        },
        null,
        modal => {
          escKeyDown(mcontent(modal));
          clickAt(moverlay(modal));
          beforeRequestClose.called.should.not.be.ok();
        }
      );
    });
  });

  it("requestClose() resolves false when onRequestClose is missing", async () => {
    const controlled = renderControlled({});
    await withControlled([controlled], async () => {
      (await controlled.modal.requestClose()).should.eql(false);
      escKeyDown(mcontent(controlled.modal));
      clickAt(moverlay(controlled.modal));
    });
  });
};
