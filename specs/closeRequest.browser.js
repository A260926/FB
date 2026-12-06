/* eslint-env mocha */
import React from "react";
import ReactDOM from "react-dom";
import should from "should";
import sinon from "sinon";
import Modal from "react-modal";
import * as ariaAppHider from "react-modal/helpers/ariaAppHider";
import { resetState as bodyTrapReset } from "react-modal/helpers/bodyTrap";
import { resetState as classListReset } from "react-modal/helpers/classList";
import { resetState as focusManagerReset } from "react-modal/helpers/focusManager";
import { resetState as portalInstancesReset } from "react-modal/helpers/portalOpenInstances";
import { mcontent, moverlay, clickAt, escKeyDown } from "./helper";

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

const bodyHasOpenClass = () =>
  document.body.classList.contains("ReactModal__Body--open");

/**
 * A helper around a controlled Modal. The modal is rendered into its own node
 * so two of them can stay open at the same time. `isOpen` is only ever changed
 * by the caller (`update`), reproducing a real controlled component.
 */
function createModal(initialProps) {
  const node = document.createElement("div");
  document.body.appendChild(node);
  const props = { ariaHideApp: false, isOpen: true, ...initialProps };
  let instance = null;
  const render = next => {
    ReactDOM.render(
      <Modal ref={ref => (instance = ref)} {...props} {...next} />,
      node
    );
  };
  render({});
  return {
    get instance() {
      return instance;
    },
    update: next => render(next),
    unmount: () => {
      ReactDOM.unmountComponentAtNode(node);
      node.parentNode && node.parentNode.removeChild(node);
    }
  };
}

/** A confirm function whose returned promises the test settles by hand. */
function createDeferredConfirm() {
  const calls = [];
  const confirm = ({ reason, event }) =>
    new Promise(resolve => calls.push({ reason, event, resolve }));
  confirm.calls = calls;
  return confirm;
}

export default () => {
  afterEach(() => {
    bodyTrapReset();
    classListReset();
    focusManagerReset();
    portalInstancesReset();
    ariaAppHider.resetState();
  });

  it("drives two open modals with a controllable promise and close timer", async () => {
    const appElement = document.createElement("div");
    document.body.appendChild(appElement);
    Modal.setAppElement(appElement);

    const firstRequest = sinon.spy();
    const secondRequest = sinon.spy();
    const firstConfirm = createDeferredConfirm();

    const first = createModal({
      ariaHideApp: true,
      onRequestClose: firstRequest,
      beforeRequestClose: firstConfirm
    });
    const second = createModal({
      ariaHideApp: true,
      onRequestClose: secondRequest
    });

    try {
      // Two modals are open at once and share the background state.
      document.querySelectorAll(".ReactModal__Content").length.should.eql(2);
      appElement.getAttribute("aria-hidden").should.eql("true");
      bodyHasOpenClass().should.be.ok();

      // 1. A rejected confirmation cancels the request; the next action retries.
      escKeyDown(mcontent(first.instance));
      firstConfirm.calls.length.should.eql(1);
      firstConfirm.calls[0].reason.should.eql("escape");
      firstConfirm.calls[0].event.should.be.ok();
      firstConfirm.calls[0].resolve(false);
      await wait(0);
      firstRequest.called.should.not.be.ok();
      document.querySelectorAll(".ReactModal__Content").length.should.eql(2);

      // 2. All entry points merge into one in-flight confirmation and share
      //    its promise; the earliest reason/event is kept.
      escKeyDown(mcontent(first.instance));
      clickAt(moverlay(first.instance));
      const buttonPromise = first.instance.requestClose();
      firstConfirm.calls.length.should.eql(2);
      firstConfirm.calls[1].reason.should.eql("escape");
      buttonPromise.should.equal(first.instance.requestClose());
      firstConfirm.calls[1].resolve(true);
      (await buttonPromise).should.eql(true);
      firstRequest.calledOnce.should.be.ok();
      secondRequest.called.should.not.be.ok();
      // Still controlled: the component did not close itself.
      document.querySelectorAll(".ReactModal__Content").length.should.eql(2);

      // 3. External close bypasses confirmation and invalidates the pending
      //    request; reopening allows a fresh request. Step 2 left a confirmed
      //    request locked, so force-close and reopen first.
      first.update({ isOpen: false });
      first.update({ isOpen: true });

      const pending = first.instance.requestClose();
      firstConfirm.calls.length.should.eql(3);
      firstConfirm.calls[2].reason.should.eql("programmatic");
      first.update({ isOpen: false });
      // The interrupted wait ends immediately, before the confirmer settles.
      (await pending).should.eql(false);
      firstConfirm.calls[2].resolve(true);
      await wait(0);
      firstRequest.calledOnce.should.be.ok();

      first.update({ isOpen: true });
      const retry = first.instance.requestClose();
      firstConfirm.calls.length.should.eql(4);
      firstConfirm.calls[3].reason.should.eql("programmatic");
      should(firstConfirm.calls[3].event).be.exactly(null);
      firstConfirm.calls[3].resolve(true);
      (await retry).should.eql(true);
      firstRequest.calledTwice.should.be.ok();

      // 4. Close timer: while closing, requestClose() reports false and the
      //    background state is only released once the timer fires.
      first.update({ isOpen: false, closeTimeoutMS: 30 });
      (await first.instance.requestClose()).should.eql(false);
      document
        .querySelectorAll(".ReactModal__Content--before-close")
        .length.should.eql(1);
      bodyHasOpenClass().should.be.ok();
      appElement.getAttribute("aria-hidden").should.eql("true");
      await wait(50);
      document.querySelectorAll(".ReactModal__Content").length.should.eql(1);
      bodyHasOpenClass().should.be.ok();
      appElement.getAttribute("aria-hidden").should.eql("true");
    } finally {
      first.unmount();
      second.unmount();
      appElement.parentNode && appElement.parentNode.removeChild(appElement);
    }
  });

  it("resolves pending confirmations as false on unmount", async () => {
    const appElement = document.createElement("div");
    document.body.appendChild(appElement);
    Modal.setAppElement(appElement);

    const survivor = createModal({ ariaHideApp: true });
    const transient = createModal({ ariaHideApp: true });
    const transientRequest = sinon.spy();
    const transientConfirm = createDeferredConfirm();
    transient.update({
      onRequestClose: transientRequest,
      beforeRequestClose: transientConfirm
    });

    try {
      const pending = transient.instance.requestClose();
      transient.unmount();
      // Interrupted waits settle immediately as cancelled...
      (await pending).should.eql(false);
      // ...and the late confirmation neither notifies nor clears background
      // state still owned by the surviving modal.
      transientConfirm.calls[0].resolve(true);
      await wait(0);
      transientRequest.called.should.not.be.ok();
      appElement.getAttribute("aria-hidden").should.eql("true");
      bodyHasOpenClass().should.be.ok();
      survivor.instance.portal.state.isOpen.should.be.ok();
    } finally {
      survivor.unmount();
      should(appElement.getAttribute("aria-hidden")).not.be.ok();
      bodyHasOpenClass().should.not.be.ok();
      appElement.parentNode && appElement.parentNode.removeChild(appElement);
    }
  });

  it("clears background state on unmount when no other modal remains", async () => {
    const appElement = document.createElement("div");
    document.body.appendChild(appElement);
    Modal.setAppElement(appElement);

    const confirm = createDeferredConfirm();
    const request = sinon.spy();
    const modal = createModal({
      ariaHideApp: true,
      onRequestClose: request,
      beforeRequestClose: confirm
    });

    const pending = modal.instance.requestClose();
    modal.unmount();
    (await pending).should.eql(false);
    confirm.calls[0].resolve(true);
    await wait(0);
    request.called.should.not.be.ok();
    should(appElement.getAttribute("aria-hidden")).not.be.ok();
    bodyHasOpenClass().should.not.be.ok();
    appElement.parentNode && appElement.parentNode.removeChild(appElement);
  });
};
