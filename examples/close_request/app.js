import React, { Component } from "react";
import ReactDOM from "react-dom";
import Modal from "react-modal";

// Make sure the background app is hidden from screen readers while a modal
// is open (see https://reactcommunity.org/react-modal/accessibility/).
Modal.setAppElement("#example");

const CONFIRM_DELAY_MS = 350;

/**
 * One editor modal. Its close gestures (Escape, overlay click and the
 * custom footer button) all flow through react-modal's coordinated
 * `beforeRequestClose` confirmation. The confirmation answer is produced by
 * the in-modal "Discard / Keep editing" bar, so the example shows a real
 * Promise<boolean> and lets you retry after a cancellation.
 */
class EditorModal extends Component {
  constructor(props) {
    super(props);
    this.modalRef = React.createRef();
    this.state = {
      dirty: false,
      // "idle" | "checking" | "asking"
      confirmStage: "idle",
      lastReason: null,
      confirmationsStarted: 0,
      lastResult: null
    };
    this.confirmResolver = null;
    this.checkTimer = null;
  }

  componentDidUpdate(prevProps) {
    // An external `isOpen={false}` is a forced close: it bypasses the
    // confirmation and invalidates any pending round. Reset the inline
    // confirmation UI so a later reopen starts clean.
    if (prevProps.isOpen && !this.props.isOpen) {
      this.resetConfirmation();
    }
  }

  componentWillUnmount() {
    clearTimeout(this.checkTimer);
  }

  resetConfirmation = () => {
    clearTimeout(this.checkTimer);
    if (this.confirmResolver) {
      const resolve = this.confirmResolver;
      this.confirmResolver = null;
      // The modal has already invalidated this round; resolving the example
      // promise too keeps the demo's own bookkeeping consistent.
      resolve(false);
    }
    this.setState({ confirmStage: "idle" });
  };

  // Called by react-modal for EVERY close entry (escape / overlay /
  // programmatic). While a round is pending the component only gets called
  // once: repeated gestures merge into the same round and keep the earliest
  // reason/event.
  beforeRequestClose = ({ reason }) => {
    this.setState(prev => ({
      lastReason: reason,
      confirmationsStarted: prev.confirmationsStarted + 1,
      lastResult: null,
      confirmStage: "checking"
    }));

    return new Promise(resolve => {
      this.confirmResolver = resolve;
      this.checkTimer = setTimeout(() => {
        this.setState({ confirmStage: "asking" });
      }, CONFIRM_DELAY_MS);
    });
  };

  finishConfirmation = allowed => {
    clearTimeout(this.checkTimer);
    const resolve = this.confirmResolver;
    this.confirmResolver = null;
    this.setState({
      confirmStage: "idle",
      lastResult: allowed ? "confirmed" : "cancelled"
    });
    if (resolve) {
      resolve(allowed);
    }
  };

  // Custom close button: go through Modal#requestClose() so it shares the
  // exact same coordination (and receives event: null / reason
  // "programmatic").
  handleButtonClose = () => {
    const request = this.modalRef.current.requestClose();
    request.then(allowed => {
      this.setState({
        lastResult: allowed ? "notified onRequestClose" : "request returned false"
      });
    });
  };

  handleTextChange = event => {
    this.setState({ dirty: event.target.value.length > 0 });
  };

  renderConfirmBar() {
    const { confirmStage } = this.state;
    if (confirmStage === "idle") return null;

    return (
      <div className="cr-confirm" role="alert" data-testid="confirm-bar">
        {confirmStage === "checking" ? (
          <p className="cr-confirm__text">Checking unsaved changes…</p>
        ) : (
          <React.Fragment>
            <p className="cr-confirm__text">
              Discard the unsaved changes in {this.props.label}?
            </p>
            <div className="cr-confirm__actions">
              <button
                type="button"
                className="cr-btn cr-btn--danger"
                onClick={() => this.finishConfirmation(true)}
              >
                Discard &amp; close
              </button>
              <button
                type="button"
                className="cr-btn cr-btn--ghost"
                onClick={() => this.finishConfirmation(false)}
              >
                Keep editing
              </button>
            </div>
          </React.Fragment>
        )}
      </div>
    );
  }

  render() {
    const { id, label, isOpen, onRequestClose, closeTimeoutMS } = this.props;
    const {
      dirty,
      confirmStage,
      lastReason,
      confirmationsStarted,
      lastResult
    } = this.state;

    return (
      <Modal
        ref={this.modalRef}
        id={id}
        className="cr-modal__content"
        overlayClassName="cr-modal__overlay"
        contentLabel={`${label} editor`}
        isOpen={isOpen}
        closeTimeoutMS={closeTimeoutMS || 220}
        beforeRequestClose={this.beforeRequestClose}
        onRequestClose={onRequestClose}
      >
        <header className="cr-modal__header">
          <h2>{label}</h2>
          <button
            type="button"
            className="cr-icon-close"
            aria-label={`Close ${label}`}
            onClick={this.handleButtonClose}
          >
            ×
          </button>
        </header>

        <p className="cr-modal__hint">
          Try <kbd>Esc</kbd>, clicking the overlay, dragging from the editor
          to the overlay, or the close button. Each gesture routes through
          <code> beforeRequestClose</code>.
        </p>

        <textarea
          className="cr-editor"
          defaultValue={`Draft for ${label}. Edit me to create unsaved content…`}
          onChange={this.handleTextChange}
          aria-label={`${label} text`}
        />
        <p className="cr-dirty">
          {dirty ? "● Unsaved changes" : "No changes yet"}
        </p>

        {this.renderConfirmBar()}

        <dl className="cr-status">
          <dt>Last entry</dt>
          <dd>{lastReason || "—"}</dd>
          <dt>Confirmations started</dt>
          <dd>{confirmationsStarted}</dd>
          <dt>Last result</dt>
          <dd>{lastResult || "—"}</dd>
          <dt>Confirmation state</dt>
          <dd>{confirmStage}</dd>
        </dl>

        <footer className="cr-modal__footer">
          <button
            type="button"
            className="cr-btn cr-btn--primary"
            onClick={this.handleButtonClose}
          >
            Close via <code>modalRef.requestClose()</code>
          </button>
        </footer>
      </Modal>
    );
  }
}

class CloseRequestExample extends Component {
  constructor(props) {
    super(props);
    this.state = { openA: true, openB: true };
  }

  open = which => this.setState({ [which === "A" ? "openA" : "openB"]: true });
  close = which => this.setState({ [which === "A" ? "openA" : "openB"]: false });

  render() {
    const { openA, openB } = this.state;
    return (
      <div className="cr-page">
        <section className="cr-launcher" aria-label="Modal launchers">
          <h1>Async close confirmation with two modals</h1>
          <p>
            Both editors use the optional{" "}
            <code>beforeRequestClose(&#123; reason, event &#125;)</code> prop
            and the <code>requestClose()</code> instance method. Open both at
            once: repeated Escape / overlay / button presses while the
            confirmation is pending merge into a single round and share one
            promise.
          </p>
          <div className="cr-launcher__buttons">
            <button
              type="button"
              className="cr-btn cr-btn--primary"
              onClick={() => this.open("A")}
            >
              Open editor A
            </button>
            <button
              type="button"
              className="cr-btn cr-btn--primary"
              onClick={() => this.open("B")}
            >
              Open editor B
            </button>
            <button
              type="button"
              className="cr-btn cr-btn--ghost"
              onClick={() => this.close("A")}
            >
              Force-close A (external isOpen=false)
            </button>
            <button
              type="button"
              className="cr-btn cr-btn--ghost"
              onClick={() => this.close("B")}
            >
              Force-close B (external isOpen=false)
            </button>
          </div>
          <ul className="cr-notes">
            <li>
              <code>reason</code> is <code>escape</code>,{" "}
              <code>overlay</code> or <code>programmatic</code>; button
              entries pass <code>event: null</code>.
            </li>
            <li>
              Resolve the confirmation with strictly <code>true</code> to
              notify <code>onRequestClose</code>; <code>false</code> keeps
              the modal open and allows a retry.
            </li>
            <li>
              The component never closes itself — <code>onRequestClose</code>{" "}
              updates <code>isOpen</code> in this parent.
            </li>
          </ul>
        </section>

        <EditorModal
          id="close-request-modal-a"
          label="Editor A"
          isOpen={openA}
          onRequestClose={() => this.close("A")}
        />
        <EditorModal
          id="close-request-modal-b"
          label="Editor B"
          isOpen={openB}
          onRequestClose={() => this.close("B")}
        />
      </div>
    );
  }
}

ReactDOM.render(<CloseRequestExample />, document.getElementById("example"));

export default {
  label: "Async close confirmation (beforeRequestClose + requestClose)",
  app: CloseRequestExample
};
