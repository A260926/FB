import type { StoreValues } from '../computed/index.js'
import type { ListenableStore, StoreValue } from '../index.js'

export type EffectLatestCleanup = () => void | Promise<void>

export interface EffectLatestContext {
  /**
   * Register a resource cleanup for the current run. Must be called before
   * the run callback settles; calling it afterwards throws. Cleanups are
   * awaited one at a time in reverse registration order.
   */
  onCleanup(cleanup: EffectLatestCleanup): void
  /**
   * Synchronously run `fn` only when this run is still the latest one and
   * the controller is not stopped. Returns `true` when `fn` ran.
   */
  publish(fn: () => void): boolean
  /**
   * Aborted immediately on every dependency notification and on `stop()`.
   */
  signal: AbortSignal
}

export interface EffectLatestErrorDetail {
  phase: 'cleanup' | 'run'
  run: number
}

export interface EffectLatestController {
  /**
   * Unsubscribe synchronously, abort and invalidate the current run, and
   * prevent any further runs or publications. Always returns the same
   * promise, which resolves after the in-flight callback and every
   * registered cleanup have settled.
   */
  stop(): Promise<void>
}

interface EffectLatest {
  /**
   * Like `effect`, but serializes async runs: a dependency notification
   * aborts the current run, waits for it and its cleanups to settle, and
   * only then starts the next run with the latest values.
   */
  <OriginStore extends ListenableStore>(
    stores: OriginStore,
    cb: (
      values: [StoreValue<OriginStore>],
      context: EffectLatestContext
    ) =>
      | Promise<void | EffectLatestCleanup>
      | void
      | EffectLatestCleanup,
    options?: {
      onError?: (error: unknown, detail: EffectLatestErrorDetail) => void
    }
  ): EffectLatestController
  <OriginStores extends readonly ListenableStore[]>(
    stores: readonly [...OriginStores],
    cb: (
      values: StoreValues<OriginStores>,
      context: EffectLatestContext
    ) =>
      | Promise<void | EffectLatestCleanup>
      | void
      | EffectLatestCleanup,
    options?: {
      onError?: (error: unknown, detail: EffectLatestErrorDetail) => void
    }
  ): EffectLatestController
}

export const effectLatest: EffectLatest
