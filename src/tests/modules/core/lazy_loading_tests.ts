import { ApplicationTestCase } from "../../cases/application_test_case"
import { Controller, ControllerConstructor } from "../../../core/controller"
import { LogController } from "../../controllers/log_controller"

class Deferred<T> {
  readonly promise: Promise<T>
  resolve!: (value: T) => void
  reject!: (reason?: any) => void

  constructor() {
    this.promise = new Promise<T>((resolve, reject) => {
      this.resolve = resolve
      this.reject = reject
    })
  }
}

interface LoaderCall {
  identifier: string
  deferred: Deferred<ControllerConstructor>
}

function createLoader() {
  const calls: LoaderCall[] = []
  const loader = (identifier: string) => {
    const deferred = new Deferred<ControllerConstructor>()
    calls.push({ identifier, deferred })
    return deferred.promise
  }
  return { loader, calls }
}

class LazyController extends LogController {}
class EagerController extends LogController {}
class FriendController extends LogController {}

class OrderController extends Controller {
  static targets = ["item"]
  static outlets = ["friend"]
  static values = { message: String }
  static orderLog: string[] = []

  initialize() {
    OrderController.orderLog.push("initialize")
  }

  messageValueChanged() {
    OrderController.orderLog.push("messageValueChanged")
  }

  itemTargetConnected() {
    OrderController.orderLog.push("itemTargetConnected")
  }

  friendOutletConnected() {
    OrderController.orderLog.push("friendOutletConnected")
  }

  connect() {
    OrderController.orderLog.push("connect")
  }
}

export default class LazyLoadingTests extends ApplicationTestCase {
  async "test lazy registered controller does not load until a matching element appears"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)
    await this.nextFrame

    this.assert.equal(calls.length, 0)
    this.assert.equal(this.controllers.length, 0)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)

    this.assert.equal(calls.length, 1)
    this.assert.equal(calls[0].identifier, "lazy")
    this.assert.equal(this.controllers.length, 0)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.ok(this.controllers[0] instanceof LazyController)
    this.assert.equal(this.controllers[0].initializeCount, 1)
    this.assert.equal(this.controllers[0].connectCount, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test lazy registered controller loads on start when a matching element is already present"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    this.application.stop()
    await this.renderFixture(`<div data-controller="lazy"></div>`)
    this.assert.equal(calls.length, 0)

    await this.application.start()
    await this.nextFrame
    this.assert.equal(calls.length, 1)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame
    this.assert.equal(this.controllers.length, 1)
  }

  async "test elements sharing an identifier share a single load"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element1 = this.createLazyElement()
    const element2 = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element1)
    await this.appendChild(this.fixtureElement, element2)

    this.assert.equal(calls.length, 1)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 2)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element1, "lazy") instanceof LazyController)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element2, "lazy") instanceof LazyController)
  }

  async "test one element disconnecting during load does not cancel the load for other elements"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element1 = this.createLazyElement()
    const element2 = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element1)
    await this.appendChild(this.fixtureElement, element2)
    this.assert.equal(calls.length, 1)

    await this.remove(element1)
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.equal(this.application.getControllerForElementAndIdentifier(element1, "lazy"), null)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element2, "lazy") instanceof LazyController)
  }

  async "test element removed during load is not connected when the load resolves"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    await this.remove(element)
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 0)

    // the definition is cached, so remounting connects without loading again
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)
    this.assert.equal(this.controllers.length, 1)
    this.assert.equal(this.controllers[0].initializeCount, 1)
    this.assert.equal(this.controllers[0].connectCount, 1)
  }

  async "test element that changes identifier during load is not connected when the load resolves"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    await this.setAttribute(element, "data-controller", "other")
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 0)
    this.assert.equal(this.application.getControllerForElementAndIdentifier(element, "lazy"), null)

    // the cached definition connects elements that match later
    await this.setAttribute(element, "data-controller", "lazy")
    this.assert.equal(calls.length, 1)
    this.assert.equal(this.controllers.length, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test element disconnected and remounted during load connects when the load resolves"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    await this.remove(element)
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test load resolving while the application is stopped caches the definition without connecting"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    this.application.stop()
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 0)
    this.assert.equal(this.application.getControllerForElementAndIdentifier(element, "lazy"), null)

    await this.application.start()
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.equal(this.controllers[0].initializeCount, 1)
    this.assert.equal(this.controllers[0].connectCount, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test start and stop cycles after a successful load do not reinitialize controllers"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    const controller = this.controllers[0]
    this.assert.equal(controller.initializeCount, 1)
    this.assert.equal(controller.connectCount, 1)

    this.application.stop()
    await this.application.start()
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.equal(this.controllers[0], controller)
    this.assert.equal(controller.initializeCount, 1)
    this.assert.equal(controller.connectCount, 1)
    this.assert.equal(calls.length, 1)
  }

  async "test failed load is reported through handleError and retried when the element reconnects"() {
    const errors: { error: Error; message: string; detail: any }[] = []
    this.application.handleError = (error: Error, message: string, detail: object) => {
      errors.push({ error, message, detail })
    }

    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    const failure = new Error("load failed")
    calls[0].deferred.reject(failure)
    await this.nextFrame

    this.assert.equal(errors.length, 1)
    this.assert.equal(errors[0].error, failure)
    this.assert.equal(errors[0].message, `Error lazily loading controller with identifier: "lazy"`)
    this.assert.equal(errors[0].detail.identifier, "lazy")
    this.assert.equal(this.controllers.length, 0)

    await this.remove(element)
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 2)
    this.assert.equal(calls[1].identifier, "lazy")

    calls[1].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test registering a controller eagerly overrides a pending lazy registration"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    this.application.register("lazy", EagerController)
    this.assert.equal(this.controllers.length, 1)
    const controller = this.controllers[0]
    this.assert.ok(controller instanceof EagerController)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 1)
    this.assert.equal(this.controllers[0], controller)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof EagerController)
  }

  async "test lazy registering after elements are connected starts loading immediately"() {
    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(this.controllers.length, 0)

    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)
    await this.nextFrame
    this.assert.equal(calls.length, 1)

    calls[0].deferred.resolve(LazyController)
    await this.nextFrame
    this.assert.equal(this.controllers.length, 1)
    this.assert.ok(this.application.getControllerForElementAndIdentifier(element, "lazy") instanceof LazyController)
  }

  async "test synchronously registered controller observes values, targets, and outlets before connecting"() {
    OrderController.orderLog = []
    this.application.register("friend", FriendController)

    await this.renderFixture(`
      <div data-controller="order" data-order-message-value="hello" data-order-friend-outlet="#friend">
        <span data-order-target="item"></span>
      </div>
      <div id="friend" data-controller="friend"></div>
    `)

    this.application.register("order", OrderController)
    await this.nextFrame

    this.assert.deepEqual(OrderController.orderLog, [
      "initialize",
      "messageValueChanged",
      "itemTargetConnected",
      "friendOutletConnected",
      "connect",
    ])
  }

  async "test lazy loaded controller observes values, targets, and outlets before connecting"() {
    OrderController.orderLog = []
    this.application.register("friend", FriendController)

    const { loader, calls } = createLoader()
    this.application.lazyRegister("order", loader)

    await this.renderFixture(`
      <div data-controller="order" data-order-message-value="hello" data-order-friend-outlet="#friend">
        <span data-order-target="item"></span>
      </div>
      <div id="friend" data-controller="friend"></div>
    `)
    this.assert.equal(calls.length, 1)

    calls[0].deferred.resolve(OrderController)
    await this.nextFrame

    this.assert.deepEqual(OrderController.orderLog, [
      "initialize",
      "messageValueChanged",
      "itemTargetConnected",
      "friendOutletConnected",
      "connect",
    ])
  }

  async "test unloading an identifier cancels its pending lazy load"() {
    const { loader, calls } = createLoader()
    this.application.lazyRegister("lazy", loader)

    const element = this.createLazyElement()
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)

    this.application.unload("lazy")
    calls[0].deferred.resolve(LazyController)
    await this.nextFrame

    this.assert.equal(this.controllers.length, 0)

    // the loader is forgotten, so reconnecting does not load again
    await this.remove(element)
    await this.appendChild(this.fixtureElement, element)
    this.assert.equal(calls.length, 1)
    this.assert.equal(this.controllers.length, 0)
  }

  createLazyElement(): Element {
    const element = document.createElement("div")
    element.setAttribute("data-controller", "lazy")
    return element
  }

  get controllers() {
    return this.application.controllers as LogController[]
  }
}
