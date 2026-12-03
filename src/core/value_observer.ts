import { Context } from "./context"
import { StringMapObserver, StringMapObserverDelegate } from "../mutation-observers"
import { ValueDescriptor } from "./value_properties"
import { capitalize } from "./string_helpers"

export class ValueObserver implements StringMapObserverDelegate {
  readonly context: Context
  readonly receiver: any
  private stringMapObserver: StringMapObserver
  private valueDescriptorMap: { [attributeName: string]: ValueDescriptor }
  private paused = false
  private resuming = false
  private pauseRequested = false
  private baseline: Map<string, string | null>

  constructor(context: Context, receiver: any) {
    this.context = context
    this.receiver = receiver
    this.stringMapObserver = new StringMapObserver(this.element, this)
    this.valueDescriptorMap = (this.controller as any).valueDescriptorMap
    this.baseline = new Map()
  }

  start() {
    this.stringMapObserver.start()
    this.invokeChangedCallbacksForDefaultValues()
  }

  stop() {
    this.baseline.clear()
    this.paused = false
    this.resuming = false
    this.pauseRequested = false
    this.stringMapObserver.stop()
  }

  flush() {
    this.stringMapObserver.flush()
  }

  // Pause

  get isPaused(): boolean {
    return this.paused
  }

  pause() {
    if (this.resuming) {
      // A callback requested another pause mid-resume. Keep the baseline of
      // what has not been delivered yet; the region is covered again.
      this.pauseRequested = true
      this.paused = true
      return
    }

    if (!this.paused) {
      this.paused = true
      this.baseline.clear()

      // Record the attribute state at the start of the pause, so resume can
      // compare against the value callbacks were last notified with.
      for (const [attributeName, descriptor] of Object.entries(this.valueDescriptorMap)) {
        this.baseline.set(descriptor.name, this.readAttribute(attributeName))
      }
    }
  }

  resume() {
    if (!this.paused || this.resuming) return

    // Process any recorded-but-undelivered mutations while still suppressed.
    this.stringMapObserver.flush()

    if (!this.stringMapObserver.started) {
      this.paused = false
      this.baseline.clear()
      return
    }

    this.resuming = true
    this.pauseRequested = false

    try {
      // Only one actual difference per value is delivered, no matter how many
      // times the attribute changed while paused. The baseline advances as
      // each value is delivered, so a callback that pauses again leaves the
      // remaining differences queued against the original baseline.
      for (const attributeName of Object.keys(this.valueDescriptorMap)) {
        if (this.pauseRequested || this.context.isCovered) return

        const descriptor = this.valueDescriptorMap[attributeName]
        const name = descriptor.name
        const start = this.baseline.has(name) ? this.baseline.get(name)! : this.readAttribute(attributeName)
        const end = this.readAttribute(attributeName)

        if (end === start) {
          this.baseline.delete(name)
          continue
        }

        this.baseline.set(name, end)
        const rawOldValue = start != null ? start : descriptor.writer(descriptor.defaultValue)
        this.invokeChangedCallback(name, end, rawOldValue)

        if (this.pauseRequested) {
          // Undelivered values keep their pause-time baseline entries.
          return
        }
      }
    } finally {
      this.resuming = false

      if (!this.pauseRequested && !this.context.isCovered) {
        this.paused = false
        this.baseline.clear()
      } else {
        this.paused = true
      }
    }
  }

  abortPause() {
    this.baseline.clear()
    this.paused = false
    this.resuming = false
    this.pauseRequested = false
  }

  get element() {
    return this.context.element
  }

  get controller() {
    return this.context.controller
  }

  // String map observer delegate

  getStringMapKeyForAttribute(attributeName: string) {
    if (attributeName in this.valueDescriptorMap) {
      return this.valueDescriptorMap[attributeName].name
    }
  }

  stringMapKeyAdded(key: string, attributeName: string) {
    const descriptor = this.valueDescriptorMap[attributeName]

    if (!this.hasValue(key)) {
      const value = descriptor.writer(this.receiver[key])
      const oldValue = descriptor.writer(descriptor.defaultValue)

      if (this.paused) {
        return
      } else {
        this.invokeChangedCallback(key, value, oldValue)
      }
    }
  }

  stringMapValueChanged(value: string, name: string, oldValue: string) {
    const descriptor = this.valueDescriptorNameMap[name]

    if (value === null) return

    if (oldValue === null) {
      oldValue = descriptor.writer(descriptor.defaultValue)
    }

    this.recordOrInvokeChangedCallback(name, value, oldValue)
  }

  stringMapKeyRemoved(key: string, attributeName: string, oldValue: string) {
    const descriptor = this.valueDescriptorNameMap[key]
    const value = this.hasValue(key)
      ? descriptor.writer(this.receiver[key])
      : descriptor.writer(descriptor.defaultValue)

    this.recordOrInvokeChangedCallback(key, value, oldValue)
  }

  private recordOrInvokeChangedCallback(name: string, value: string, oldValue: string | null) {
    // While paused, the pause-time baseline and the final attribute state are
    // compared on resume; intermediate deliveries are suppressed.
    if (!this.paused) {
      this.invokeChangedCallback(name, value, oldValue || undefined)
    }
  }

  private invokeChangedCallbacksForDefaultValues() {
    for (const { key, name, defaultValue, writer } of this.valueDescriptors) {
      if (defaultValue != undefined && !this.controller.data.has(key)) {
        this.invokeChangedCallback(name, writer(defaultValue), undefined)
      }
    }
  }

  private invokeChangedCallback(name: string, rawValue: string | null, rawOldValue: string | undefined) {
    const changedMethodName = `${name}Changed`
    const changedMethod = this.receiver[changedMethodName]

    if (typeof changedMethod == "function") {
      const descriptor = this.valueDescriptorNameMap[name]

      try {
        const value = rawValue == null ? descriptor.writer(descriptor.defaultValue) : rawValue
        let oldValue = rawOldValue

        if (oldValue) {
          oldValue = descriptor.reader(oldValue)
        }

        changedMethod.call(this.receiver, descriptor.reader(value), oldValue === undefined ? undefined : oldValue)
      } catch (error) {
        if (error instanceof TypeError) {
          error.message = `Stimulus Value "${this.context.identifier}.${descriptor.name}" - ${error.message}`
        }

        throw error
      }
    }
  }

  private readAttribute(attributeName: string): string | null {
    return this.element.getAttribute(attributeName)
  }

  private get valueDescriptors() {
    const { valueDescriptorMap } = this
    return Object.keys(valueDescriptorMap).map((key) => valueDescriptorMap[key])
  }

  private get valueDescriptorNameMap() {
    const descriptors: { [type: string]: ValueDescriptor } = {}

    Object.keys(this.valueDescriptorMap).forEach((key) => {
      const descriptor = this.valueDescriptorMap[key]
      descriptors[descriptor.name] = descriptor
    })

    return descriptors
  }

  private hasValue(attributeName: string) {
    const descriptor = this.valueDescriptorNameMap[attributeName]
    const hasMethodName = `has${capitalize(descriptor.name)}`

    return this.receiver[hasMethodName]
  }
}
