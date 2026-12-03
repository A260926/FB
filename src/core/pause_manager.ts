import { Application } from "./application"
import type { Context } from "./context"

interface PauseEntry {
  handle: PauseHandle
  root: Element
}

/**
 * A handle returned by `Application#pause`. Calling `resume()` (or `release()`)
 * releases this handle's coverage of its root element. Handles may be nested
 * or overlap; an element only leaves the paused state once no remaining handle
 * covers it.
 */
export class PauseHandle {
  readonly root: Element
  private pauseManager: PauseManager
  private active = true

  constructor(pauseManager: PauseManager, root: Element) {
    this.pauseManager = pauseManager
    this.root = root
  }

  get paused(): boolean {
    return this.active && !this.pauseManager.isStopped
  }

  resume(): boolean {
    if (this.active && !this.pauseManager.isStopped) {
      this.active = false
      this.pauseManager.releaseHandle(this)
      return true
    } else {
      this.active = false
      return false
    }
  }
  release(): boolean {
    return this.resume()
  }
}

/**
 * Coordinates paused regions for an Application.
 *
 * Observers keep running while a region is paused, so DOM mutations continue
 * to be tracked and no connection state is lost. Deliveries to controllers
 * (value, target and outlet notifications) are suppressed. When the last
 * covering handle for a controller is released, pending mutation records are
 * flushed while that controller is still suppressed, and the final difference
 * is delivered in a fixed order: values, targets, outlets. Actions remain
 * gated until that delivery has finished.
 */
export class PauseManager {
  readonly application: Application
  private entries: Set<PauseEntry>
  private stopped: boolean
  private processing: boolean
  private resyncRequested: boolean

  constructor(application: Application) {
    this.application = application
    this.entries = new Set()
    this.stopped = false
    this.processing = false
    this.resyncRequested = false
  }

  start() {
    this.stopped = false
    this.processing = false
    this.resyncRequested = false
  }

  stop() {
    if (this.stopped) return

    this.stopped = true
    this.entries.clear()
    this.processing = false
    this.resyncRequested = false

    for (const context of this.contexts) {
      context.abortPause()
    }
  }

  get isStopped(): boolean {
    return this.stopped
  }

  get hasActiveHandles(): boolean {
    return this.entries.size > 0
  }

  pause(root: Element): PauseHandle {
    const handle = new PauseHandle(this, root)

    if (!this.stopped) {
      if (this.processing) {
        // A pause requested from a controller callback: the surrounding
        // operation will resync once it unwinds.
        this.entries.add({ handle, root })
        this.resyncRequested = true
      } else {
        // Flush the records that predate the pause while the region is still
        // uncovered, so the baseline reflects the last delivered state.
        this.runTransaction(() => this.flushObservers())
        this.entries.add({ handle, root })
        this.syncCoveredContexts()
      }
    }

    return handle
  }

  releaseHandle(handle: PauseHandle) {
    const entry = this.findEntry(handle)
    if (!entry) return

    this.entries.delete(entry)

    if (this.stopped) return

    if (this.processing) {
      this.resyncRequested = true
      return
    }

    this.runTransaction(() => {
      // Coalesce everything that changed while paused before coverage is
      // lifted. Flushing happens while the affected controllers are still
      // suppressed, so pending mutation records update the tracked state
      // without delivering intermediate notifications.
      this.flushObservers()
    })

    this.syncCoveredContexts()
  }

  // Coverage

  isRootPaused(element: Element): boolean {
    if (this.stopped) return false

    for (const entry of this.entries) {
      if (entry.root === element || Node.prototype.contains.call(entry.root, element)) {
        return true
      }
    }

    return false
  }

  isActionPaused(context: Context, element: Element, eventTarget: EventTarget | null): boolean {
    if (this.stopped) return true
    if (context.isPaused || context.isResumeInProgress) return true
    if (this.isRootPaused(element)) return true
    if (eventTarget instanceof Element && this.isRootPaused(eventTarget)) return true

    return false
  }

  // A context whose element sits inside a paused region belongs to that
  // region, but the controller may not have been suspended yet (for example,
  // when it was connected after the pause began).
  contextCovered(context: Context): boolean {
    return !this.stopped && this.isRootPaused(context.element)
  }

  contextDisconnected(context: Context | undefined) {
    context?.abortPause()
  }

  // Private

  private findEntry(handle: PauseHandle): PauseEntry | undefined {
    for (const entry of this.entries) {
      if (entry.handle === handle) return entry
    }
  }

  private runTransaction(callback: () => void) {
    const wasProcessing = this.processing
    this.processing = true

    try {
      callback()
    } finally {
      this.processing = wasProcessing
    }
  }

  private syncCoveredContexts() {
    if (this.processing) {
      this.resyncRequested = true
      return
    }

    this.processing = true
    this.resyncRequested = false

    try {
      do {
        this.resyncRequested = false

        // Iterate a snapshot: a resume may run controller callbacks that
        // connect or disconnect controllers, mutating the live context list.
        for (const context of this.contexts.slice()) {
          if (this.stopped) return

          if (this.isRootPaused(context.element)) {
            // Still covered: keep observing, but leave the pause baseline
            // untouched so the eventual resume still reports the full
            // difference from when this region was first paused.
            if (!context.isPaused) context.suspend()
          } else if (context.isPaused) {
            context.resume()
          }
        }
      } while (this.resyncRequested && !this.stopped)
    } finally {
      this.processing = false
    }
  }

  private flushObservers() {
    this.application.router.flush()

    for (const context of this.contexts) {
      context.flush()
    }
  }

  private get contexts(): Context[] {
    return this.application.router.contexts
  }
}
