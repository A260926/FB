import React, { Component } from 'react';
import Modal from 'react-modal';

// Shared helper: returns a promise that resolves to `allowed` after `ms`.
const wait = (allowed, ms) =>
  new Promise(resolve => setTimeout(() => resolve(allowed), ms));

// A tiny "unsaved changes" confirmation dialog built from react-modal itself.
class ConfirmDialog extends Component {
  render() {
    return (
      <Modal
        isOpen={this.props.isOpen}
        onRequestClose={() => this.props.onAnswer(false)}
        className="confirm-dialog"
        overlayClassName="confirm-overlay"
        contentLabel="Confirm discard"
      >
        <h3>Discard unsaved changes?</h3>
        <p>{this.props.message}</p>
        <button onClick={() => this.props.onAnswer(true)}>Discard</button>
        <button onClick={() => this.props.onAnswer(false)}>Keep editing</button>
      </Modal>
    );
  }
}

class CloseRequestExample extends Component {
  constructor(props) {
    super(props);
    this.state = {
      firstOpen: true,
      secondOpen: true,
      firstDirty: false,
      secondDirty: false,
      confirm: null,
      log: []
    };
    this.firstModal = null;
    this.secondModal = null;
  }

  say = message =>
    this.setState(prev => ({
      log: [message, ...prev.log].slice(0, 8)
    }));

  // Either resolves immediately (clean) or opens the confirm dialog.
  confirmFirst = ({ reason }) => {
    if (!this.state.firstDirty) {
      this.say(`Editor 1: clean, allowing ${reason} request`);
      return true;
    }
    this.say(`Editor 1: asking before ${reason} request`);
    return this.askToDiscard('Editor 1', reason);
  };

  confirmSecond = ({ reason }) => {
    if (!this.state.secondDirty) {
      this.say(`Editor 2: clean, allowing ${reason} request`);
      return true;
    }
    this.say(`Editor 2: asking before ${reason} request`);
    return this.askToDiscard('Editor 2', reason);
  };

  askToDiscard = (label, reason) =>
    new Promise(resolve => {
      this.setState({
        confirm: {
          label,
          message: `${label}: the "${reason}" request would discard unsaved edits.`,
          resolve
        }
      });
    });

  answerConfirm = allowed => {
    const confirm = this.state.confirm;
    this.setState({ confirm: null });
    confirm && confirm.resolve(allowed);
    this.say(`${confirm.label}: ${allowed ? 'approved' : 'kept open'}`);
  };

  // `requestClose()` uses the same confirmation flow as Escape/overlay.
  closeFirst = () => this.firstModal.requestClose();
  closeSecond = () => this.secondModal.requestClose();

    render() {
      return (
        <div>
          <div className="close-request-controls">
            <label>
              <input
                type="checkbox"
                checked={this.state.firstDirty}
                onChange={event =>
                  this.setState({ firstDirty: event.target.checked })
                }
              />{' '}
              Editor 1 has unsaved changes
            </label>
            <label>
              <input
                type="checkbox"
                checked={this.state.secondDirty}
                onChange={event =>
                  this.setState({ secondDirty: event.target.checked })
                }
              />{' '}
              Editor 2 has unsaved changes
            </label>
            <button onClick={() => this.setState({ firstOpen: false })}>
              Force-close Editor 1 (bypasses confirmation)
            </button>
            <button onClick={() => this.setState({ secondOpen: false })}>
              Force-close Editor 2 (bypasses confirmation)
            </button>
          </div>

          <Modal
            ref={modal => (this.firstModal = modal)}
            id="editor-1"
            isOpen={this.state.firstOpen}
            onRequestClose={() => this.setState({ firstOpen: false })}
            beforeRequestClose={this.confirmFirst}
            shouldCloseOnEsc
            shouldCloseOnOverlayClick
            closeTimeoutMS={150}
            contentLabel="Editor 1"
          >
            <h2>Editor 1 (unsaved content)</h2>
            <p>Press Escape, click the overlay or use the button below.</p>
            <button onClick={this.closeFirst}>Close Editor 1</button>
          </Modal>

          <Modal
            ref={modal => (this.secondModal = modal)}
            id="editor-2"
            isOpen={this.state.secondOpen}
            onRequestClose={() => this.setState({ secondOpen: false })}
            beforeRequestClose={this.confirmSecond}
            closeTimeoutMS={150}
            contentLabel="Editor 2"
          >
            <h2>Editor 2 (also open at the same time)</h2>
            <p>Each modal confirms independently.</p>
            <button onClick={this.closeSecond}>Close Editor 2</button>
          </Modal>

          <ConfirmDialog
            isOpen={Boolean(this.state.confirm)}
            message={this.state.confirm && this.state.confirm.message}
            onAnswer={this.answerConfirm}
          />

          <h4>Activity</h4>
          <ul>
            <li>Editor 1: {this.state.firstOpen ? 'open' : 'closed'}</li>
            <li>Editor 2: {this.state.secondOpen ? 'open' : 'closed'}</li>
            {this.state.log.map((entry, index) => (
              <li key={index}>{entry}</li>
            ))}
          </ul>
        </div>
      );
    }
}

export default {
  label: 'Async close confirmation with two open modals.',
  app: CloseRequestExample
};
