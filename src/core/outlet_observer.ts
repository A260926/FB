import { Multimap } from "../multimap"
import { AttributeObserver, AttributeObserverDelegate } from "../mutation-observers"
import { SelectorObserver, SelectorObserverDelegate } from "../mutation-observers"
import { Context } from "./context"
import { Controller } from "./controller"

import { readInheritableStaticArrayValues } from "./inheritable_statics"

type OutletObserverDetails = { outletName: string }
type OutletConnection = { outlet: Controller; element: Element; name: string }

export interface OutletObserverDelegate {
  outletConnected(outlet: Controller, element: Element, outletName: string): void
  outletDisconnected(outlet: Controller, element: Element, outletName: string): void
}

export class OutletObserver implements AttributeObserverDelegate, SelectorObserverDelegate {
  started: boolean
  readonly context: Context
  readonly delegate: OutletObserverDelegate

  // The outlets exposed to the controller, plus the DOM matches tracked while
  // paused. During a pause the visible maps stay frozen and matches accumulate
  // in the matched map; resume reconciles the two.
  readonly outletsByName: Multimap<string, Controller>
  readonly outletElementsByName: Multimap<string, Element>
  private matchedElementsByName: Multimap<string, Element>
  private selectorObserverMap: Map<string, SelectorObserver>
  private attributeObserverMap: Map<string, AttributeObserver>
  private paused = false
  private baseline: OutletConnection[]

  constructor(context: Context, delegate: OutletObserverDelegate) {
    this.started = false
    this.context = context
    this.delegate = delegate
    this.outletsByName = new Multimap()
    this.outletElementsByName = new Multimap()
    this.matchedElementsByName = new Multimap()
    this.selectorObserverMap = new Map()
    this.attributeObserverMap = new Map()
    this.paused = false
    this.baseline = []
  }

  start() {
    if (!this.started) {
      this.outletDefinitions.forEach((outletName) => {
        this.setupSelectorObserverForOutlet(outletName)
        this.setupAttributeObserverForOutlet(outletName)
      })
      this.started = true
      this.dependentContexts.forEach((context) => context.refresh())
    }
  }

  refresh() {
    this.selectorObserverMap.forEach((observer) => observer.refresh())
    this.attributeObserverMap.forEach((observer) => observer.refresh())
  }

  flush() {
    this.selectorObserverMap.forEach((observer) => observer.flush())
    this.attributeObserverMap.forEach((observer) => observer.flush())
  }

  stop() {
    if (this.started) {
      this.started = false
      this.disconnectAllOutlets()
      this.stopSelectorObservers()
      this.stopAttributeObservers()
    }
    this.baseline = []
    this.paused = false
  }

  // Pause

  get isPaused(): boolean {
    return this.paused
  }

  pause() {
    if (!this.paused) {
      this.paused = true
      this.baseline = this.connections
      this.matchedElementsByName = copyElementMultimap(this.outletElementsByName)
    }
  }

  resume() {
    if (!this.paused) return

    this.flush()

    const baseline = this.baseline
    const final = finalConnections(this.matchedElementsByName, (element, name) => this.getOutlet(element, name))
    this.paused = false
    this.baseline = []

    const baselineByName = groupElements(baseline)
    const finalByName = groupElements(final)

    const has = (elements: Map<string, Element[]>, name: string, element: Element) =>
      (elements.get(name) || []).includes(element)

    // Snapshot the visible state up front so a re-entrant pause during any
    // callback leaves the remaining operations based on this plan.
    const removed = baseline.filter(({ element, name }) => {
      return !has(finalByName, name, element)
    })

    const added = final.filter(({ element, name }) => {
      return !has(baselineByName, name, element)
    })

    for (const connection of removed) {
      if (this.paused || this.context.isCovered) break
      const { outlet, element, name } = connection
      this.outletElementsByName.delete(name, element)
      this.outletsByName.delete(name, outlet)
      this.baseline = this.connections
      this.delegateOutletDisconnected(connection)
    }

    for (const connection of added) {
      if (this.paused || this.context.isCovered) break
      const { outlet, element, name } = connection
      this.outletElementsByName.add(name, element)
      this.outletsByName.add(name, outlet)
      this.baseline = this.connections
      this.delegateOutletConnected(connection)
    }

    if (this.paused || this.context.isCovered) {
      this.paused = true
      this.baseline = this.connections
      this.matchedElementsByName = copyElementMultimap(this.outletElementsByName)
      return
    }

    this.adoptMatchedState()
  }

  private delegateOutletConnected({ outlet, element, name }: OutletConnection) {
    this.selectorObserverMap.get(name)?.pause(() => this.delegate.outletConnected(outlet, element, name))
  }

  private delegateOutletDisconnected({ outlet, element, name }: OutletConnection) {
    this.selectorObserverMap.get(name)?.pause(() => this.delegate.outletDisconnected(outlet, element, name))
  }

  abortPause() {
    this.baseline = []
    this.paused = false
    this.adoptMatchedState()
  }

  stopSelectorObservers() {
    if (this.selectorObserverMap.size > 0) {
      this.selectorObserverMap.forEach((observer) => observer.stop())
      this.selectorObserverMap.clear()
    }
  }

  stopAttributeObservers() {
    if (this.attributeObserverMap.size > 0) {
      this.attributeObserverMap.forEach((observer) => observer.stop())
      this.attributeObserverMap.clear()
    }
  }

  // Selector observer delegate

  selectorMatched(element: Element, _selector: string, { outletName }: OutletObserverDetails) {
    const outlet = this.getOutlet(element, outletName)

    if (outlet) {
      if (this.paused) {
        this.matchedElementsByName.add(outletName, element)
      } else {
        this.connectOutlet(outlet, element, outletName)
      }
    }
  }

  selectorUnmatched(element: Element, _selector: string, { outletName }: OutletObserverDetails) {
    if (this.paused) {
      this.matchedElementsByName.delete(outletName, element)
    } else {
      const outlet = this.getOutletFromMap(element, outletName)
      if (outlet) this.disconnectOutlet(outlet, element, outletName)
    }
  }

  selectorMatchElement(element: Element, { outletName }: OutletObserverDetails) {
    const selector = this.selector(outletName)
    const hasOutlet = this.hasOutlet(element, outletName)
    const hasOutletController = element.matches(`[${this.schema.controllerAttribute}~=${outletName}]`)

    if (selector) {
      return hasOutlet && hasOutletController && element.matches(selector)
    } else {
      return false
    }
  }

  // Attribute observer delegate

  elementMatchedAttribute(_element: Element, attributeName: string) {
    const outletName = this.getOutletNameFromOutletAttributeName(attributeName)

    if (outletName) {
      this.updateSelectorObserverForOutlet(outletName)
    }
  }

  elementAttributeValueChanged(_element: Element, attributeName: string) {
    const outletName = this.getOutletNameFromOutletAttributeName(attributeName)

    if (outletName) {
      this.updateSelectorObserverForOutlet(outletName)
    }
  }

  elementUnmatchedAttribute(_element: Element, attributeName: string) {
    const outletName = this.getOutletNameFromOutletAttributeName(attributeName)

    if (outletName) {
      this.updateSelectorObserverForOutlet(outletName)
    }
  }

  // Outlet management

  connectOutlet(outlet: Controller, element: Element, outletName: string) {
    if (!this.outletElementsByName.has(outletName, element)) {
      this.outletsByName.add(outletName, outlet)
      this.outletElementsByName.add(outletName, element)
      this.matchedElementsByName.add(outletName, element)

      if (!this.paused) {
        this.selectorObserverMap.get(outletName)?.pause(() => this.delegate.outletConnected(outlet, element, outletName))
      }
    }
  }

  disconnectOutlet(outlet: Controller, element: Element, outletName: string) {
    if (this.outletElementsByName.has(outletName, element)) {
      this.outletsByName.delete(outletName, outlet)
      this.outletElementsByName.delete(outletName, element)
      this.matchedElementsByName.delete(outletName, element)

      if (!this.paused) {
        this.selectorObserverMap
          .get(outletName)
          ?.pause(() => this.delegate.outletDisconnected(outlet, element, outletName))
      }
    }
  }

  disconnectAllOutlets() {
    for (const outletName of this.outletElementsByName.keys) {
      for (const element of this.outletElementsByName.getValuesForKey(outletName)) {
        for (const outlet of this.outletsByName.getValuesForKey(outletName)) {
          this.disconnectOutlet(outlet, element, outletName)
        }
      }
    }
  }

  // Observer management

  private updateSelectorObserverForOutlet(outletName: string) {
    const observer = this.selectorObserverMap.get(outletName)

    if (observer) {
      observer.selector = this.selector(outletName)
    }
  }

  private setupSelectorObserverForOutlet(outletName: string) {
    const selector = this.selector(outletName)
    const selectorObserver = new SelectorObserver(document.body, selector!, this, { outletName })

    this.selectorObserverMap.set(outletName, selectorObserver)

    selectorObserver.start()
  }

  private setupAttributeObserverForOutlet(outletName: string) {
    const attributeName = this.attributeNameForOutletName(outletName)
    const attributeObserver = new AttributeObserver(this.scope.element, attributeName, this)

    this.attributeObserverMap.set(outletName, attributeObserver)

    attributeObserver.start()
  }

  // Private

  private adoptMatchedState() {
    this.outletElementsByName.clear()
    this.outletsByName.clear()

    for (const name of this.matchedElementsByName.keys) {
      for (const element of this.matchedElementsByName.getValuesForKey(name)) {
        this.outletElementsByName.add(name, element)

        const outlet = this.getOutlet(element, name)
        if (outlet) this.outletsByName.add(name, outlet)
      }
    }
  }

  private get connections(): OutletConnection[] {
    return finalConnections(this.outletElementsByName, (element, name) => {
      return this.outletsByName.getValuesForKey(name).find((outlet) => outlet.element === element)
    })
  }

  private selector(outletName: string) {
    return this.scope.outlets.getSelectorForOutletName(outletName)
  }

  private attributeNameForOutletName(outletName: string) {
    return this.scope.schema.outletAttributeForScope(this.identifier, outletName)
  }

  private getOutletNameFromOutletAttributeName(attributeName: string) {
    return this.outletDefinitions.find((outletName) => this.attributeNameForOutletName(outletName) === attributeName)
  }

  private get outletDependencies() {
    const dependencies = new Multimap<string, string>()

    this.router.modules.forEach((module) => {
      const constructor = module.definition.controllerConstructor
      const outlets = readInheritableStaticArrayValues(constructor, "outlets")

      outlets.forEach((outlet) => dependencies.add(outlet, module.identifier))
    })

    return dependencies
  }

  private get outletDefinitions() {
    return this.outletDependencies.getKeysForValue(this.identifier)
  }

  private get dependentControllerIdentifiers() {
    return this.outletDependencies.getValuesForKey(this.identifier)
  }

  private get dependentContexts() {
    const identifiers = this.dependentControllerIdentifiers
    return this.router.modules
      .filter((module) => identifiers.includes(module.identifier))
      .reduce((contexts, module) => contexts.concat(module.contexts), [] as Context[])
  }

  private hasOutlet(element: Element, outletName: string) {
    return !!this.getOutlet(element, outletName) || this.outletElementsByName.has(outletName, element)
  }

  private getOutlet(element: Element, outletName: string) {
    return this.application.getControllerForElementAndIdentifier(element, outletName)
  }

  private getOutletFromMap(element: Element, outletName: string) {
    return this.outletsByName.getValuesForKey(outletName).find((outlet) => outlet.element === element)
  }

  private get scope() {
    return this.context.scope
  }

  private get schema() {
    return this.context.schema
  }

  private get identifier() {
    return this.context.identifier
  }

  private get application() {
    return this.context.application
  }

  private get router() {
    return this.application.router
  }
}

function finalConnections(
  elementsByName: Multimap<string, Element>,
  resolve: (element: Element, name: string) => Controller | null | undefined
): OutletConnection[] {
  return elementsByName.keys.reduce((connections, name) => {
    for (const element of elementsByName.getValuesForKey(name)) {
      const outlet = resolve(element, name)
      if (outlet) connections.push({ outlet, element, name })
    }
    return connections
  }, [] as OutletConnection[])
}

function groupElements(connections: OutletConnection[]): Map<string, Element[]> {
  const grouped = new Map<string, Element[]>()
  for (const { element, name } of connections) {
    const elements = grouped.get(name) || []
    elements.push(element)
    grouped.set(name, elements)
  }
  return grouped
}

function copyElementMultimap(map: Multimap<string, Element>): Multimap<string, Element> {
  const copy = new Multimap<string, Element>()
  for (const name of map.keys) {
    for (const element of map.getValuesForKey(name)) {
      copy.add(name, element)
    }
  }
  return copy
}
