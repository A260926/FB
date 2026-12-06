/**
 * Copyright (c) 2026 The xterm.js authors. All rights reserved.
 * @license MIT
 */

import { IPasteApprovalHandler } from '@xterm/xterm';
import { bracketTextForPaste, prepareTextForTerminal } from '../Clipboard';
import { Disposable, IDisposable, toDisposable } from '../../common/Lifecycle';
import { ICoreService, IInputGate, IOptionsService } from '../../common/services/Services';

/**
 * A single slot in the ordered input queue.
 */
interface IPasteEntry {
  kind: 'paste';
  /** Raw, unprocessed paste text as delivered to the handler. */
  rawText: string;
  controller: AbortController;
  signal: AbortSignal;
  state: PasteEntryState;
  /** Replacement text returned by the handler, valid once {@link state} is `ready`. */
  approvedText: string | undefined;
  /** Set once this entry has been sent or discarded. */
  settled: boolean;
}

interface ITextEntry {
  kind: 'text';
  data: string;
  wasUserInput: boolean;
}

type QueueEntry = IPasteEntry | ITextEntry;

const enum PasteEntryState {
  PENDING = 0,
  READY = 1,
  CANCELLED = 2
}

/**
 * Serializes pastes that require asynchronous host approval with ordinary text input while
 * preserving the order everything arrived in.
 *
 * - Every paste is forwarded to the registered {@link IPasteApprovalHandler} immediately, so
 *   out-of-order completions never change ordering: entries leave the queue in arrival order.
 * - Keyboard input, IME composition commits and public `input` calls take their natural position
 *   in the queue; protocol replies, focus reports and mouse events bypass the queue entirely.
 * - Cancelled pastes leave a skippable position: entries behind them still flush in order.
 * - Line ending normalization, ESC sanitization and bracketed paste wrapping are applied at the
 *   moment an approved paste is actually sent, using the modes and options active then.
 */
export class PasteApprovalService extends Disposable implements IInputGate {
  /**
   * The terminal's hidden textarea. It is cleared only when an approved paste is actually sent,
   * matching the side effects of the synchronous paste path.
   */
  public textarea: HTMLTextAreaElement | undefined;

  private readonly _queue: QueueEntry[] = [];
  private _pumpScheduled = false;
  private _isDisposed = false;
  /** Bumped on reset/dispose so late handler completions can never touch the new session. */
  private _generation = 0;

  private _handler: IPasteApprovalHandler | undefined;
  private _registration: { handler: IPasteApprovalHandler } | undefined;

  constructor(
    @ICoreService private readonly _coreService: ICoreService,
    @IOptionsService private readonly _optionsService: IOptionsService
  ) {
    super();
    this._coreService.inputGate = this;
    this._register(toDisposable(() => {
      this._isDisposed = true;
      this._generation++;
      if (this._coreService.inputGate === this) {
        this._coreService.inputGate = undefined;
      }
      this._abortAllPending();
      this._queue.length = 0;
      this._pumpScheduled = false;
    }));
  }

  /**
   * Registers the single active paste handler. Throws while another registration is active; once
   * the returned disposable is disposed a new handler can be registered.
   */
  public registerHandler(handler: IPasteApprovalHandler): IDisposable {
    if (this._handler) {
      throw new Error('A paste handler is already registered; dispose the existing registration first');
    }
    this._handler = handler;
    const registration = { handler };
    this._registration = registration;
    return toDisposable(() => {
      if (this._registration !== registration) {
        return;
      }
      this._handler = undefined;
      this._registration = undefined;
      // Disposing the handler aborts every paste it has not finished sending, including approvals
      // that already resolved but are still blocked behind an earlier entry. Text entries queued
      // behind them keep their positions and continue to be delivered in order.
      this._abortAllPending();
      this._schedulePump();
    });
  }

  /**
   * Queues a raw paste and asks the active handler to approve it. When no handler is registered
   * this returns `false` so callers keep the original synchronous behavior.
   * @returns `true` when the paste was intercepted by the approval flow.
   */
  public requestPaste(rawText: string): boolean {
    // With stdin disabled nothing can reach the process; keep the original synchronous drop
    // behavior instead of asking the handler and queueing work that would never be sent.
    if (!this._handler || this._isDisposed || this._optionsService.rawOptions.disableStdin) {
      return false;
    }
    const controller = new AbortController();
    const entry: IPasteEntry = {
      kind: 'paste',
      rawText,
      controller,
      signal: controller.signal,
      state: PasteEntryState.PENDING,
      approvedText: undefined,
      settled: false
    };
    this._queue.push(entry);
    this._invokeHandler(entry);
    this._schedulePump();
    return true;
  }

  // IInputGate: ordinary text input is queued behind any earlier entries so arrival order is
  // preserved while a paste approval is pending. With an empty queue it passes through directly.
  public interceptInput(data: string, wasUserInput: boolean): boolean {
    if (this._isDisposed || this._optionsService.rawOptions.disableStdin || this._queue.length === 0) {
      return false;
    }
    this._queue.push({ kind: 'text', data, wasUserInput });
    return true;
  }

  /**
   * Discards every queued entry (including ordinary text) and aborts in-flight approvals. Late
   * handler completions belong to an older generation and can no longer affect the terminal.
   */
  public reset(): void {
    this._generation++;
    this._abortAllPending();
    this._queue.length = 0;
    this._pumpScheduled = false;
  }

  private _abortAllPending(): void {
    for (const entry of this._queue) {
      if (entry.kind === 'paste' && !entry.settled) {
        entry.settled = true;
        entry.state = PasteEntryState.CANCELLED;
        entry.controller.abort();
      }
    }
  }

  private _invokeHandler(entry: IPasteEntry): void {
    const generation = this._generation;
    const handler = this._handler!;
    let result: string | null | Promise<string | null>;
    try {
      result = handler(entry.rawText, entry.signal);
    } catch {
      this._settleHandlerResult(entry, generation, null, false);
      return;
    }
    if (result && typeof (result as Promise<string | null>).then === 'function') {
      (result as Promise<string | null>).then(
        text => this._settleHandlerResult(entry, generation, text ?? null, true),
        () => this._settleHandlerResult(entry, generation, null, true)
      );
    } else {
      this._settleHandlerResult(entry, generation, (result as string | null) ?? null, false);
    }
  }

  private _settleHandlerResult(entry: IPasteEntry, generation: number, text: string | null, isAsync: boolean): void {
    // The terminal was reset/disposed or the registration was torn down while the promise was
    // pending. The entry has already been invalidated (its signal aborted), so ignore the result.
    if (generation !== this._generation || entry.settled) {
      return;
    }
    if (text === null) {
      entry.state = PasteEntryState.CANCELLED;
    } else {
      entry.state = PasteEntryState.READY;
      entry.approvedText = text;
    }
    // Synchronous handlers resolve before requestPaste finishes scheduling the pump; only async
    // completions may need to wake it explicitly.
    if (isAsync) {
      this._schedulePump();
    }
  }

  private _schedulePump(): void {
    if (this._isDisposed || this._pumpScheduled || this._queue.length === 0) {
      return;
    }
    this._pumpScheduled = true;
    queueMicrotask(() => {
      this._pumpScheduled = false;
      this._pump();
    });
  }

  private _pump(): void {
    // The loop is reentrancy-safe: handlers and onData listeners may push entries, dispose the
    // registration or reset the terminal while an entry is being emitted.
    while (this._queue.length > 0) {
      const entry = this._queue[0];
      if (entry.kind === 'text') {
        this._queue.shift();
        this._coreService.emitDataEvent(entry.data, entry.wasUserInput);
        continue;
      }
      const paste = entry;
      switch (paste.state) {
        case PasteEntryState.PENDING:
          // Head of the queue is still awaiting approval: everything behind it has to wait.
          return;
        case PasteEntryState.CANCELLED:
          this._queue.shift();
          continue;
        case PasteEntryState.READY:
          this._queue.shift();
          paste.settled = true;
          this._sendPaste(paste);
          continue;
      }
    }
  }

  private _sendPaste(entry: IPasteEntry): void {
    // Apply terminal-side transformations now, using the modes active at the actual send time.
    let text = prepareTextForTerminal(entry.approvedText ?? '');
    const bracketed = this._coreService.decPrivateModes.bracketedPasteMode
      && this._optionsService.rawOptions.ignoreBracketedPasteMode !== true;
    text = bracketTextForPaste(text, bracketed);
    this._coreService.emitDataEvent(text, true);
    // Side effects (textarea clearing, selection clearing, scroll) happen only for input that is
    // actually sent, never for cancelled pastes.
    if (this.textarea) {
      this.textarea.value = '';
    }
  }
}
