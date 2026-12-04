/**
 * Copyright (c) 2019 The xterm.js authors. All rights reserved.
 * @license MIT
 */

import { CoreService } from './CoreService';
import { MockBufferService, MockLogService, MockOptionsService } from '../TestUtils.test';
import { assert } from 'chai';

describe('CoreService', () => {
  let coreService: CoreService;

  beforeEach(() => {
    coreService = new CoreService(
      new MockBufferService(80, 30),
      new MockLogService(),
      new MockOptionsService());
  });

  describe('isCursorInitialized', () => {
    it('should be false by default', () => {
      assert.equal(coreService.isCursorInitialized, false);
    });
    it('should be true when showCursorImmediately is true', () => {
      const coreServiceWithOption = new CoreService(
        new MockBufferService(80, 30),
        new MockLogService(),
        new MockOptionsService({ showCursorImmediately: true }));
      assert.equal(coreServiceWithOption.isCursorInitialized, true);
    });
  });

  describe('reset', () => {
    it('should not affect isCursorInitialized', () => {
      coreService.isCursorInitialized = true;
      coreService.reset();
      assert.equal(coreService.isCursorInitialized, true);
      coreService.isCursorInitialized = false;
      coreService.reset();
      assert.equal(coreService.isCursorInitialized, false);
    });
  });

  describe('paste handling', () => {
    let outgoing: string[];
    const flush = (): Promise<void> => new Promise(resolve => setTimeout(resolve, 0));

    beforeEach(() => {
      outgoing = [];
      coreService.onData(data => outgoing.push(data));
    });

    it('should send pastes synchronously without a registered handler', () => {
      coreService.triggerPaste('a\r\nb');
      assert.deepEqual(outgoing, ['a\rb']);
    });

    it('should only allow a single handler registration', () => {
      const registration = coreService.registerPasteHandler(() => null);
      assert.equal(coreService.hasPasteHandler(), true);
      assert.throws(() => coreService.registerPasteHandler(() => null));
      registration.dispose();
      assert.equal(coreService.hasPasteHandler(), false);
      const replacement = coreService.registerPasteHandler(() => null);
      replacement.dispose();
    });

    it('should send in arrival order even when completions are out of order', async () => {
      const resolvers: ((value: string | null) => void)[] = [];
      coreService.registerPasteHandler(text => new Promise(resolve => resolvers.push(resolve)));

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('x', true);
      coreService.triggerPaste('B');
      await flush();
      assert.deepEqual(outgoing, []);

      resolvers[1]('B');
      await flush();
      assert.deepEqual(outgoing, [], 'B waits for A');

      resolvers[0](null);
      await flush();
      assert.deepEqual(outgoing, ['x', 'B']);
    });

    it('should treat rejection and throwing as cancellation', async () => {
      let mode: 'throw' | 'reject' = 'throw';
      coreService.registerPasteHandler(() => {
        if (mode === 'throw') {
          throw new Error('cancel');
        }
        return Promise.reject(new Error('cancel'));
      });

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('x', true);
      await flush();
      assert.deepEqual(outgoing, ['x']);

      mode = 'reject';
      coreService.triggerPaste('B');
      coreService.triggerDataEvent('y', true);
      await flush();
      assert.deepEqual(outgoing, ['x', 'y']);
    });

    it('should not block protocol replies behind a pending paste', async () => {
      let resolve: (value: string | null) => void = () => { };
      coreService.registerPasteHandler(() => new Promise(r => resolve = r));

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('\x1b[1;1R', false);
      assert.deepEqual(outgoing, ['\x1b[1;1R']);

      resolve(null);
      await flush();
      assert.deepEqual(outgoing, ['\x1b[1;1R']);
    });

    it('should apply paste transformations at send time', async () => {
      let resolve: (value: string | null) => void = () => { };
      coreService.registerPasteHandler(() => new Promise(r => resolve = r));

      coreService.triggerPaste('foo');
      coreService.decPrivateModes.bracketedPasteMode = true;
      resolve('foo');
      await flush();
      assert.deepEqual(outgoing, ['\x1b[200~foo\x1b[201~']);
    });

    it('should abort pending pastes when the handler is disposed', async () => {
      let resolve: (value: string | null) => void = () => { };
      let signal: AbortSignal | undefined;
      const registration = coreService.registerPasteHandler((text, s) => {
        signal = s;
        return new Promise(r => resolve = r);
      });

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('x', true);
      registration.dispose();
      assert.equal(signal!.aborted, true);
      await flush();
      assert.deepEqual(outgoing, ['x']);

      resolve('late');
      await flush();
      assert.deepEqual(outgoing, ['x']);
    });

    it('should cancel an approved paste that is still blocked', async () => {
      const resolvers: ((value: string | null) => void)[] = [];
      const signals: AbortSignal[] = [];
      const registration = coreService.registerPasteHandler((text, signal) => {
        signals.push(signal);
        return new Promise(resolve => resolvers.push(resolve));
      });

      coreService.triggerPaste('A');
      coreService.triggerPaste('B');
      coreService.triggerDataEvent('x', true);
      resolvers[1]('B');
      await flush();
      assert.deepEqual(outgoing, []);

      registration.dispose();
      assert.equal(signals[0].aborted, true);
      assert.equal(signals[1].aborted, true);
      await flush();
      assert.deepEqual(outgoing, ['x']);
    });

    it('should discard pending input and abort approvals on reset', async () => {
      let resolve: (value: string | null) => void = () => { };
      let signal: AbortSignal | undefined;
      coreService.registerPasteHandler((text, s) => {
        signal = s;
        return new Promise(r => resolve = r);
      });

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('x', true);
      coreService.reset();
      assert.equal(signal!.aborted, true);

      resolve('late');
      await flush();
      assert.deepEqual(outgoing, []);
    });

    it('should ignore late results after a new registration', async () => {
      const oldResolvers: ((value: string | null) => void)[] = [];
      const registration = coreService.registerPasteHandler(() => new Promise(resolve => oldResolvers.push(resolve)));
      coreService.triggerPaste('old');
      coreService.reset();
      registration.dispose();

      const newResolvers: ((value: string | null) => void)[] = [];
      coreService.registerPasteHandler(() => new Promise(resolve => newResolvers.push(resolve)));
      coreService.triggerPaste('new');
      oldResolvers[0]('old');
      await flush();
      newResolvers[0]('new');
      await flush();
      assert.deepEqual(outgoing, ['new']);
    });

    it('should preserve order when the handler pastes reentrantly', async () => {
      const seen: string[] = [];
      coreService.registerPasteHandler(text => {
        seen.push(text);
        if (text === 'A') {
          coreService.triggerPaste('B');
        }
        return text;
      });

      coreService.triggerPaste('A');
      coreService.triggerDataEvent('x', true);
      await flush();
      assert.deepEqual(seen, ['A', 'B']);
      assert.deepEqual(outgoing, ['A', 'B', 'x']);
    });
  });
});
