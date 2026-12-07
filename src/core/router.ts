import { Application } from "./application"
import { Context } from "./context"
import { ControllerConstructor } from "./controller"
import { Definition, LazyLoader } from "./definition"
import { Module } from "./module"
import { Multimap } from "../multimap"
import { Scope } from "./scope"
import { ScopeObserver, ScopeObserverDelegate } from "./scope_observer"

export class Router implements ScopeObserverDelegate {
  readonly application: Application
  private scopeObserver: ScopeObserver
  private scopesByIdentifier: Multimap<string, Scope>
  private modulesByIdentifier: Map<string, Module>
  private lazyLoadersByIdentifier: Map<string, LazyLoader>
  private pendingLoadsByIdentifier: Map<string, object>
  private started: boolean

  constructor(application: Application) {
    this.application = application
    this.scopeObserver = new ScopeObserver(this.element, this.schema, this)
    this.scopesByIdentifier = new Multimap()
    this.modulesByIdentifier = new Map()
    this.lazyLoadersByIdentifier = new Map()
    this.pendingLoadsByIdentifier = new Map()
    this.started = false
  }

  get element() {
    return this.application.element
  }

  get schema() {
    return this.application.schema
  }

  get logger() {
    return this.application.logger
  }

  get controllerAttribute(): string {
    return this.schema.controllerAttribute
  }

  get modules() {
    return Array.from(this.modulesByIdentifier.values())
  }

  get contexts() {
    return this.modules.reduce((contexts, module) => contexts.concat(module.contexts), [] as Context[])
  }

  start() {
    this.started = true
    this.scopeObserver.start()
    this.connectModulesForConnectedScopes()
  }

  stop() {
    this.started = false
    this.scopeObserver.stop()
  }

  loadDefinition(definition: Definition) {
    this.unloadIdentifier(definition.identifier)
    const module = new Module(this.application, definition)
    this.connectModule(module)
    const afterLoad = (definition.controllerConstructor as any).afterLoad
    if (afterLoad) {
      afterLoad.call(definition.controllerConstructor, definition.identifier, this.application)
    }
  }

  loadLazyDefinition(definition: Definition) {
    const module = new Module(this.application, definition)
    this.modulesByIdentifier.set(module.identifier, module)

    if (this.started) {
      this.connectScopesForModule(module)
    }

    const afterLoad = (definition.controllerConstructor as any).afterLoad
    if (afterLoad) {
      afterLoad.call(definition.controllerConstructor, definition.identifier, this.application)
    }
  }

  unloadIdentifier(identifier: string) {
    const module = this.modulesByIdentifier.get(identifier)
    if (module) {
      this.disconnectModule(module)
    }
    this.lazyLoadersByIdentifier.delete(identifier)
    this.pendingLoadsByIdentifier.delete(identifier)
  }

  lazyRegister(identifier: string, loader: LazyLoader) {
    this.lazyLoadersByIdentifier.set(identifier, loader)
    this.pendingLoadsByIdentifier.delete(identifier)

    if (!this.modulesByIdentifier.has(identifier) && this.hasConnectedScopesForIdentifier(identifier)) {
      this.loadModuleForIdentifier(identifier)
    }
  }

  getContextForElementAndIdentifier(element: Element, identifier: string) {
    const module = this.modulesByIdentifier.get(identifier)
    if (module) {
      return module.getConnectedContextForElement(element)
    }
  }

  proposeToConnectScopeForElementAndIdentifier(element: Element, identifier: string) {
    const scope = this.scopeObserver.parseValueForElementAndIdentifier(element, identifier)

    if (scope) {
      this.scopeObserver.elementMatchedValue(scope.element, scope)
    } else {
      console.error(`Couldn't find or create scope for identifier: "${identifier}" and element:`, element)
    }
  }

  // Error handler delegate

  handleError(error: Error, message: string, detail: any) {
    this.application.handleError(error, message, detail)
  }

  // Scope observer delegate

  createScopeForElementAndIdentifier(element: Element, identifier: string) {
    return new Scope(this.schema, element, identifier, this.logger)
  }

  scopeConnected(scope: Scope) {
    this.scopesByIdentifier.add(scope.identifier, scope)
    const module = this.modulesByIdentifier.get(scope.identifier)
    if (module) {
      module.connectContextForScope(scope)
    } else {
      this.loadModuleForIdentifier(scope.identifier)
    }
  }

  scopeDisconnected(scope: Scope) {
    this.scopesByIdentifier.delete(scope.identifier, scope)
    const module = this.modulesByIdentifier.get(scope.identifier)
    if (module) {
      module.disconnectContextForScope(scope)
    }
  }

  // Modules

  private connectModule(module: Module) {
    this.modulesByIdentifier.set(module.identifier, module)
    this.connectScopesForModule(module)
  }

  private disconnectModule(module: Module) {
    this.modulesByIdentifier.delete(module.identifier)
    const scopes = this.scopesByIdentifier.getValuesForKey(module.identifier)
    scopes.forEach((scope) => module.disconnectContextForScope(scope))
  }

  private connectScopesForModule(module: Module) {
    const scopes = this.scopesByIdentifier.getValuesForKey(module.identifier)
    scopes.forEach((scope) => module.connectContextForScope(scope))
  }

  private connectModulesForConnectedScopes() {
    this.modulesByIdentifier.forEach((module) => this.connectScopesForModule(module))
  }

  private hasConnectedScopesForIdentifier(identifier: string) {
    return this.scopesByIdentifier.getValuesForKey(identifier).length > 0
  }

  // Lazy loading

  private loadModuleForIdentifier(identifier: string) {
    const loader = this.lazyLoadersByIdentifier.get(identifier)

    if (loader && !this.pendingLoadsByIdentifier.has(identifier)) {
      const pendingLoad = { identifier }
      this.pendingLoadsByIdentifier.set(identifier, pendingLoad)

      const receiveControllerConstructor = (controllerConstructor: ControllerConstructor | null | undefined) => {
        if (this.pendingLoadsByIdentifier.get(identifier) == pendingLoad) {
          this.pendingLoadsByIdentifier.delete(identifier)

          if (controllerConstructor) {
            this.lazyLoadersByIdentifier.delete(identifier)
            this.application.loadLazyDefinition({ identifier, controllerConstructor })
          }
        }
      }

      const failToLoadControllerConstructor = (error: Error) => {
        if (this.pendingLoadsByIdentifier.get(identifier) == pendingLoad) {
          this.pendingLoadsByIdentifier.delete(identifier)
          this.handleError(error, `Error lazily loading controller with identifier: "${identifier}"`, { identifier })
        }
      }

      Promise.resolve()
        .then(() => loader(identifier))
        .then(receiveControllerConstructor, failToLoadControllerConstructor)
    }
  }
}
