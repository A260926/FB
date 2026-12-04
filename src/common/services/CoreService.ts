/**
 * Copyright (c) 2019 The xterm.js authors. All rights reserved.
 * @license MIT
 */

import { Disposable, IDisposable, toDisposable } from '../Lifecycle';
import { IDecPrivateModes, IKittyKeyboardState, IModes } from '../Types';
import { IBufferService, ICoreService, ILogService, IOptionsService, PasteHandler } from './Services';
import { Emitter } from '../Event';
import { preparePasteForSend } from '../input/Paste';

const DEFAULT_MODES: IModes = Object.freeze({
  insertMode: false
});

const DEFAULT_DEC_PRIVATE_MODES: IDecPrivateModes = Object.freeze({
  applicationCursorKeys: false,
  applicationKeypad: false,
  bracketedPasteMode: false,
  colorSchemeUpdates: false,
  cursorBlink: undefined,
  cursorStyle: undefined,
  origin: false,
  reverseWraparound: false,
  sendFocus: false,
  synchronizedOutput: false,
  win32InputMode: false,
  wraparound: true // defaults: xterm - true, vt100 - false
});

const DEFAULT_KITTY_KEYBOARD_STATE = (): IKittyKeyboardState => ({
  flags: 0,
  mainFlags: 0,
  altFlags: 0,
  mainStack: [],
  altStack: []
});

interface IPasteRegistration {
  handler: PasteHandler;
}

/**
 * An entry in the ordered input queue. Text input is created already settled,
 * while pastes are settled once the registered handler approves or cancels
 * them. Entries are only dispatched once every entry that arrived before them
 * has been dispatched or skipped.
 */
interface IInputQueueEntry {
  /**
   * The raw text of the entry. For pastes this is what the handler received,
   * transformations are applied at dispatch time.
   */
  text: string;
  /** Whether the entry is a paste (needs paste transformations at dispatch). */
  isPaste: boolean;
  /** Set once the entry is allowed to be dispatched (or skipped when cancelled). */
  settled: boolean;
  /** Set when the entry must not be dispatched. */
  cancelled: boolean;
  /** The paste registration that produced this entry, if any. */
  registration: IPasteRegistration | undefined;
  /** The approval generation the entry belongs to, used to drop stale results. */
  generation: number;
  /** Aborts the approval for this entry when the entry becomes obsolete. */
  abortController: AbortController | undefined;
  /** Called after the entry has been handled (sent or skipped). */
  onSettled: (() => void) | undefined;
}

export class CoreService extends Disposable implements ICoreService {
  public serviceBrand: any;

  public isCursorInitialized: boolean;
  public isCursorHidden: boolean = false;
  public modes: IModes;
  public decPrivateModes: IDecPrivateModes;
  public kittyKeyboard: IKittyKeyboardState;

  private readonly _onData = this._register(new Emitter<string>());
  public readonly onData = this._onData.event;
  private readonly _onUserInput = this._register(new Emitter<void>());
  public readonly onUserInput = this._onUserInput.event;
  private readonly _onBinary = this._register(new Emitter<string>());
  public readonly onBinary = this._onBinary.event;
  private readonly _onRequestScrollToBottom = this._register(new Emitter<void>());
  public readonly onRequestScrollToBottom = this._onRequestScrollToBottom.event;

  /**
   * The ordered queue of user input waiting to be dispatched. Ordinary text
   * input is settled on arrival, pastes are settled by the registered handler.
   */
  private _queue: IInputQueueEntry[] = [];
  /**
   * Guards against reentrant pumping. Sending an entry fires `onData` which may
   * synchronously enqueue more input; the active loop will pick those up.
   */
  private _pumping: boolean = false;
  /** Incremented whenever pending input is discarded so stale results are ignored. */
  private _generation: number = 0;
  /** The single active paste registration, if any. */
  private _pasteRegistration: IPasteRegistration | undefined;

  constructor(
    @IBufferService private readonly _bufferService: IBufferService,
    @ILogService private readonly _logService: ILogService,
    @IOptionsService private readonly _optionsService: IOptionsService
  ) {
    super();
    this.isCursorInitialized = _optionsService.rawOptions.showCursorImmediately ?? false;
    this.modes = structuredClone(DEFAULT_MODES);
    this.decPrivateModes = structuredClone(DEFAULT_DEC_PRIVATE_MODES);
    this.kittyKeyboard = DEFAULT_KITTY_KEYBOARD_STATE();
  }

  public dispose(): void {
    this._discardQueue();
    super.dispose();
  }

  public reset(): void {
    this.modes = structuredClone(DEFAULT_MODES);
    this.decPrivateModes = structuredClone(DEFAULT_DEC_PRIVATE_MODES);
    this.kittyKeyboard = DEFAULT_KITTY_KEYBOARD_STATE();
    // Reset terminates all pending input and aborts approvals that are still
    // outstanding so late results cannot enter the reset session.
    this._discardQueue();
  }

  public hasPasteHandler(): boolean {
    return this._pasteRegistration !== undefined;
  }

  public registerPasteHandler(handler: PasteHandler): IDisposable {
    if (this._pasteRegistration) {
      throw new Error('A paste handler is already registered');
    }
    const registration: IPasteRegistration = { handler };
    this._pasteRegistration = registration;
    let disposed = false;
    return toDisposable(() => {
      if (disposed) {
        return;
      }
      disposed = true;
      this._disposeRegistration(registration);
    });
  }

  public triggerDataEvent(data: string, wasUserInput: boolean = false): void {
    if (wasUserInput) {
      // User input is ordered relative to pending pastes but must not receive
      // paste transformations (line ending normalization/bracketed wrapping).
      this._enqueueText(data, () => {});
      return;
    }
    // Non-user input (protocol responses, focus reports, etc.) must not be held
    // up by a paste approval window.
    this._dispatchData(data, false);
  }

  public triggerBinaryEvent(data: string): void {
    if (this._optionsService.rawOptions.disableStdin) {
      return;
    }
    this._logService.debug(`sending binary "${data}"`);
    this._logService.trace(`sending binary (codes)`, () => data.split('').map(e => e.charCodeAt(0)));
    this._onBinary.fire(data);
  }

  public triggerPaste(text: string, onSent?: () => void): void {
    const registration = this._pasteRegistration;
    if (!registration) {
      // Preserve the original synchronous paste behavior when no handler is
      // registered. The entry is already settled and therefore dispatched as
      // soon as any earlier input has been dealt with.
      this._enqueuePaste(text, onSent, undefined, true);
      return;
    }

    const abortController = new AbortController();
    const entry: IInputQueueEntry = {
      text,
      isPaste: true,
      settled: false,
      cancelled: false,
      registration,
      generation: this._generation,
      abortController,
      onSettled: onSent
    };
    this._queue.push(entry);

    // Invoke the handler immediately on arrival, independently of earlier
    // pastes that may still be pending, so approvals can overlap.
    let result: string | null | Promise<string | null>;
    try {
      result = registration.handler(text, abortController.signal);
    } catch {
      this._settleEntry(entry, true, null);
      return;
    }

    if (result && typeof (result as Promise<string | null>).then === 'function') {
      (result as Promise<string | null>).then(
        value => this._settleEntry(entry, false, value),
        () => this._settleEntry(entry, true, null)
      );
    } else {
      this._settleEntry(entry, false, result as string | null);
    }
  }

  private _enqueueText(text: string, onSettled: () => void): void {
    this._queue.push({
      text,
      isPaste: false,
      settled: true,
      cancelled: false,
      registration: undefined,
      generation: this._generation,
      abortController: undefined,
      onSettled
    });
    this._pump();
  }

  private _enqueuePaste(text: string, onSettled: (() => void) | undefined, registration: IPasteRegistration | undefined, settled: boolean): void {
    this._queue.push({
      text,
      isPaste: true,
      settled,
      cancelled: false,
      registration,
      generation: this._generation,
      abortController: undefined,
      onSettled
    });
    this._pump();
  }

  private _settleEntry(entry: IInputQueueEntry, failed: boolean, value: string | null): void {
    // Ignore results that belong to an obsolete session or registration, for
    // example a promise resolving after reset() or after the handler was
    // replaced.
    if (entry.generation !== this._generation) {
      return;
    }
    if (entry.registration !== this._pasteRegistration) {
      this._cancelEntry(entry);
      this._pump();
      return;
    }
    if (entry.settled) {
      return;
    }
    entry.settled = true;
    if (failed || value === null || value === undefined) {
      entry.cancelled = true;
      // Not a requested abort, the handler simply cancelled, so the signal is
      // left alone.
    } else {
      entry.text = value;
    }
    this._pump();
  }

  private _disposeRegistration(registration: IPasteRegistration): void {
    if (this._pasteRegistration !== registration) {
      // Already replaced, but its pending pastes still need to be aborted.
      this._cancelPendingPastes(registration);
      this._pump();
      return;
    }
    this._pasteRegistration = undefined;
    this._cancelPendingPastes(registration);
    this._pump();
  }

  /**
   * Cancels every paste belonging to the registration that has not been
   * dispatched yet, including ones that already completed while blocked behind
   * an earlier entry. The order of following text entries is preserved.
   */
  private _cancelPendingPastes(registration: IPasteRegistration): void {
    for (const entry of this._queue) {
      if (entry.isPaste && entry.registration === registration) {
        this._cancelEntry(entry);
      }
    }
  }

  private _cancelEntry(entry: IInputQueueEntry): void {
    if (entry.cancelled && entry.settled) {
      return;
    }
    entry.cancelled = true;
    entry.settled = true;
    // Mark it settled before aborting so a signal listener that enqueues or
    // resets cannot cause this entry to be processed twice.
    entry.abortController?.abort();
  }

  /**
   * Discards all pending input and aborts every outstanding approval. Used by
   * reset() and dispose().
   */
  private _discardQueue(): void {
    this._generation++;
    const entries = this._queue;
    this._queue = [];
    for (const entry of entries) {
      if (!entry.settled) {
        entry.cancelled = true;
        entry.settled = true;
        entry.abortController?.abort();
      } else if (entry.isPaste && !entry.cancelled) {
        // Approved but not yet sent, discard it as well.
        entry.cancelled = true;
        entry.abortController?.abort();
      }
    }
  }

  private _pump(): void {
    if (this._pumping) {
      return;
    }
    this._pumping = true;
    try {
      while (this._queue.length > 0) {
        const entry = this._queue[0];
        if (!entry.settled) {
          // Waiting for the host to approve or cancel this paste.
          break;
        }
        this._queue.shift();
        if (!entry.cancelled) {
          if (entry.isPaste) {
            this._dispatchPaste(entry);
          } else {
            this._dispatchData(entry.text, true);
          }
        }
        try {
          entry.onSettled?.();
        } catch (e) {
          this._logService.error('paste handler threw during cleanup', e);
        }
      }
    } finally {
      this._pumping = false;
    }
  }

  private _dispatchPaste(entry: IInputQueueEntry): void {
    // Transform at the moment of sending so the mode in effect right now (and
    // the ignoreBracketedPasteMode option) are honored.
    const text = preparePasteForSend(
      entry.text,
      this.decPrivateModes.bracketedPasteMode && this._optionsService.rawOptions.ignoreBracketedPasteMode !== true
    );
    this._dispatchData(text, true);
  }

  private _dispatchData(data: string, wasUserInput: boolean): void {
    // Prevents all events to pty process if stdin is disabled
    if (this._optionsService.rawOptions.disableStdin) {
      return;
    }

    // Input is being sent to the terminal, the terminal should focus the prompt.
    const buffer = this._bufferService.buffer;
    if (wasUserInput && this._optionsService.rawOptions.scrollOnUserInput && buffer.ybase !== buffer.ydisp) {
      this._onRequestScrollToBottom.fire();
    }

    // Fire onUserInput so listeners can react as well (eg. clear selection)
    if (wasUserInput) {
      this._onUserInput.fire();
    }

    // Fire onData API
    this._logService.debug(`sending data "${data}"`);
    this._logService.trace(`sending data (codes)`, () => data.split('').map(e => e.charCodeAt(0)));
    this._onData.fire(data);
  }
}
