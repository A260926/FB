import { Application } from "./application"
import { BindingObserver } from "./binding_observer"
import { Controller } from "./controller"
import { Dispatcher } from "./dispatcher"
import { ErrorHandler } from "./error_handler"
import { Module } from "./module"
import { Schema } from "./schema"
import { Scope } from "./scope"
import { ValueObserver } from "./value_observer"
import { TargetObserver, TargetObserverDelegate } from "./target_observer"
import { OutletObserver, OutletObserverDelegate } from "./outlet_observer"
import { namespaceCamelize } from "./string_helpers"

export class Context implements ErrorHandler, TargetObserverDelegate, OutletObserverDelegate {
  readonly module: Module
  readonly scope: Scope
  readonly controller: Controller
  private bindingObserver: BindingObserver
  private valueObserver: ValueObserver
  private targetObserver: TargetObserver
  private outletObserver: OutletObserver
  private paused = false
  private resuming = false
  private connectPending = false

  constructor(module: Module, scope: Scope) {
    this.module = module
    this.scope = scope
    this.controller = new module.controllerConstructor(this)
    this.bindingObserver = new BindingObserver(this, this.dispatcher)
    this.valueObserver = new ValueObserver(this, this.controller)
    this.targetObserver = new TargetObserver(this, this)
    this.outletObserver = new OutletObserver(this, this)

    try {
      this.controller.initialize()
      this.logDebugActivity("initialize")
    } catch (error: any) {
      this.handleError(error, "initializing controller")
    }
  }

  connect() {
    this.startObservers()

    try {
      this.controller.connect()
      this.logDebugActivity("connect")
    } catch (error: any) {
      this.handleError(error, "connecting controller")
    }
  }

  connectPaused() {
    this.paused = true
    this.connectPending = true

    // The controller joins a paused region without observing or connecting.
    // Its initial connect (including any initial value/target/outlet
    // notifications) is deferred until the region resumes, and it still
    // disconnects normally if it leaves the document first.
    this.logDebugActivity("connect paused")
  }

  private startObservers() {
    this.bindingObserver.start()
    this.valueObserver.start()
    this.targetObserver.start()
    this.outletObserver.start()
    this.observersStarted = true
  }

  refresh() {
    this.outletObserver.refresh()
  }

  flush() {
    this.valueObserver.flush()
    this.targetObserver.flush()
    this.outletObserver.flush()
    this.bindingObserver.flush()
  }

  // Pause

  get isPaused(): boolean {
    return this.paused
  }

  get isResumeInProgress(): boolean {
    return this.resuming
  }

  // True while a pause handle covers this controller again, e.g. when a
  // resume callback requested another pause.
  get isCovered(): boolean {
    return this.pauseManager.isRootPaused(this.element)
  }

  suspend() {
    if (!this.paused) {
      this.paused = true
      this.valueObserver.pause()
      this.targetObserver.pause()
      this.outletObserver.pause()
    }
  }

  resume() {
    if (!this.paused) return

    this.paused = false
    this.resuming = true

    // Values first, then targets, then outlets. Action delivery stays gated
    // while `resuming` is true; if any callback pauses the region again, the
    // observers stop at the delivered point and the manager's next pass
    // leaves them suspended with an advanced baseline.
    try {
      if (this.connectPending) {
        this.connectPending = false
        this.startObservers()
        this.controller.connect()
        this.logDebugActivity("connect")
      } else {
        this.valueObserver.resume()
        this.targetObserver.resume()
        this.outletObserver.resume()
      }
    } catch (error: any) {
      this.handleError(error, "connecting controller")
    } finally {
      this.resuming = false

      if (this.pauseManager.isRootPaused(this.element)) {
        // A callback re-covered this controller: keep it suspended.
        this.paused = true
        this.valueObserver.pause()
        this.targetObserver.pause()
        this.outletObserver.pause()
      }
    }
  }

  private get pauseManager() {
    return this.application.pauseManager
  }

  abortPause() {
    this.paused = false
    this.resuming = false
    this.connectPending = false
    this.valueObserver.abortPause()
    this.targetObserver.abortPause()
    this.outletObserver.abortPause()
  }

  disconnect() {
    const connectPending = this.connectPending
    this.connectPending = false

    // A controller whose connect() was suppressed never connected; only
    // disconnect whatever actually connected.
    if (!connectPending) {
      try {
        this.controller.disconnect()
        this.logDebugActivity("disconnect")
      } catch (error: any) {
        this.handleError(error, "disconnecting controller")
      }
    }

    if (this.observersStarted) {
      this.outletObserver.stop()
      this.targetObserver.stop()
      this.valueObserver.stop()
      this.bindingObserver.stop()
      this.observersStarted = false
    }

    this.paused = false
    this.resuming = false
  }

  private observersStarted = false

  get application(): Application {
    return this.module.application
  }

  get identifier(): string {
    return this.module.identifier
  }

  get schema(): Schema {
    return this.application.schema
  }

  get dispatcher(): Dispatcher {
    return this.application.dispatcher
  }

  get element(): Element {
    return this.scope.element
  }

  get parentElement(): Element | null {
    return this.element.parentElement
  }

  // Error handling

  handleError(error: Error, message: string, detail: object = {}) {
    const { identifier, controller, element } = this
    detail = Object.assign({ identifier, controller, element }, detail)
    this.application.handleError(error, `Error ${message}`, detail)
  }

  // Debug logging

  logDebugActivity = (functionName: string, detail: object = {}): void => {
    const { identifier, controller, element } = this
    detail = Object.assign({ identifier, controller, element }, detail)
    this.application.logDebugActivity(this.identifier, functionName, detail)
  }

  // Target observer delegate

  targetConnected(element: Element, name: string) {
    this.invokeControllerMethod(`${name}TargetConnected`, element)
  }

  targetDisconnected(element: Element, name: string) {
    this.invokeControllerMethod(`${name}TargetDisconnected`, element)
  }

  // Outlet observer delegate

  outletConnected(outlet: Controller, element: Element, name: string) {
    this.invokeControllerMethod(`${namespaceCamelize(name)}OutletConnected`, outlet, element)
  }

  outletDisconnected(outlet: Controller, element: Element, name: string) {
    this.invokeControllerMethod(`${namespaceCamelize(name)}OutletDisconnected`, outlet, element)
  }

  // Private

  invokeControllerMethod(methodName: string, ...args: any[]) {
    const controller: any = this.controller
    if (typeof controller[methodName] == "function") {
      controller[methodName](...args)
    }
  }
}
