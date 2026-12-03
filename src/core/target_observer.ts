import { Multimap } from "../multimap"
import { Token, TokenListObserver, TokenListObserverDelegate } from "../mutation-observers"
import { Context } from "./context"

export interface TargetObserverDelegate {
  targetConnected(element: Element, name: string): void
  targetDisconnected(element: Element, name: string): void
}

type TargetConnection = { element: Element; name: string }

export class TargetObserver implements TokenListObserverDelegate {
  readonly context: Context
  readonly delegate: TargetObserverDelegate

  // Targets exposed to the controller. While paused this set stays frozen at
  // the pause-time state; `matchedByName` tracks what the DOM actually holds.
  // `baseline` is the set the controller has been notified about, advanced as
  // each difference is delivered so resume can be interrupted and repeated.
  targetsByName: Multimap<string, Element>
  private matchedByName: Multimap<string, Element>
  private tokenListObserver?: TokenListObserver
  private paused = false
  private baseline: TargetConnection[]

  constructor(context: Context, delegate: TargetObserverDelegate) {
    this.context = context
    this.delegate = delegate
    this.targetsByName = new Multimap()
    this.matchedByName = new Multimap()
    this.baseline = []
  }

  start() {
    if (!this.tokenListObserver) {
      this.tokenListObserver = new TokenListObserver(this.element, this.attributeName, this)
      this.tokenListObserver.start()
    }
  }

  stop() {
    if (this.tokenListObserver) {
      this.disconnectAllTargets()
      this.tokenListObserver.stop()
      delete this.tokenListObserver
    }
    this.targetsByName = new Multimap()
    this.matchedByName = new Multimap()
    this.baseline = []
    this.paused = false
  }

  flush() {
    this.tokenListObserver?.flush()
  }

  // Pause

  get isPaused(): boolean {
    return this.paused
  }

  pause() {
    if (!this.paused) {
      this.paused = true
      this.baseline = this.connections
      this.matchedByName = copyMultimap(this.targetsByName)
    }
  }

  resume() {
    if (!this.paused) return

    // Flush recorded mutations while delivery is still suppressed.
    this.tokenListObserver?.flush()

    this.paused = false
    this.deliverTargetDiff()
  }

  abortPause() {
    this.baseline = []
    this.paused = false
    this.adoptMatchedState()
  }

  // Token list observer delegate

  tokenMatched({ element, content: name }: Token) {
    if (this.scope.containsElement(element)) {
      if (this.paused) {
        this.matchedByName.add(name, element)
      } else {
        this.connectTarget(element, name)
      }
    }
  }

  tokenUnmatched({ element, content: name }: Token) {
    if (this.paused) {
      this.matchedByName.delete(name, element)
    } else {
      this.disconnectTarget(element, name)
    }
  }

  // Target management

  connectTarget(element: Element, name: string) {
    this.matchedByName.add(name, element)

    if (!this.targetsByName.has(name, element)) {
      this.targetsByName.add(name, element)
      this.delegateTargetConnected(element, name)
      this.recordBaseline({ element, name })
    }
  }

  disconnectTarget(element: Element, name: string) {
    this.matchedByName.delete(name, element)

    if (this.targetsByName.has(name, element)) {
      this.targetsByName.delete(name, element)
      this.delegateTargetDisconnected(element, name)
      this.forgetBaseline(element, name)
    }
  }

  disconnectAllTargets() {
    for (const name of this.targetsByName.keys) {
      for (const element of this.targetsByName.getValuesForKey(name)) {
        this.disconnectTarget(element, name)
      }
    }
  }

  // Private

  private deliverTargetDiff() {
    // Deliver removals first, then additions, against the last-notified
    // baseline. A callback that pauses the controller again stops delivery at
    // that point; the next resume restarts from the advanced baseline.
    const final = this.matchedConnections
    const baselineByName = groupConnections(this.baseline)
    const finalByName = groupConnections(final)

    const has = (connections: Map<string, Element[]>, name: string, element: Element) =>
      (connections.get(name) || []).includes(element)

    const removed = this.baseline.filter(({ element, name }) => !has(finalByName, name, element))
    const added = final.filter(({ element, name }) => !has(baselineByName, name, element))

    for (const connection of removed) {
      if (this.paused || this.context.isCovered) break
      this.visibleRemove(connection.element, connection.name)
    }

    for (const connection of added) {
      if (this.paused || this.context.isCovered) break
      this.visibleAdd(connection.element, connection.name)
    }

    if (this.paused || this.context.isCovered) {
      this.paused = true
    } else {
      this.adoptMatchedState()
    }
  }

  private visibleRemove(element: Element, name: string) {
    this.forgetBaseline(element, name)
    this.tokenListObserver?.pause(() => this.delegate.targetDisconnected(element, name))
    this.targetsByName.delete(name, element)
  }

  private visibleAdd(element: Element, name: string) {
    this.recordBaseline({ element, name })
    this.tokenListObserver?.pause(() => this.delegate.targetConnected(element, name))
    this.targetsByName.add(name, element)
  }  private adoptMatchedState() {
    this.targetsByName = copyMultimap(this.matchedByName)
    this.baseline = this.connections
  }

  private recordBaseline(connection: TargetConnection) {
    if (!this.baseline.some(({ element, name }) => element === connection.element && name === connection.name)) {
      this.baseline.push(connection)
    }
  }

  private forgetBaseline(element: Element, name: string) {
    this.baseline = this.baseline.filter(
      (connection) => !(connection.element === element && connection.name === name)
    )
  }

  private delegateTargetConnected(element: Element, name: string) {
    this.tokenListObserver?.pause(() => this.delegate.targetConnected(element, name))
  }

  private delegateTargetDisconnected(element: Element, name: string) {
    this.tokenListObserver?.pause(() => this.delegate.targetDisconnected(element, name))
  }

  private get connections(): TargetConnection[] {
    return connectionsFrom(this.targetsByName)
  }

  private get matchedConnections(): TargetConnection[] {
    return connectionsFrom(this.matchedByName)
  }

  private get attributeName() {
    return this.context.schema.targetAttributeForScope(this.context.identifier)
  }

  private get element() {
    return this.context.element
  }

  private get scope() {
    return this.context.scope
  }
}

function connectionsFrom(map: Multimap<string, Element>): TargetConnection[] {
  return map.keys.reduce((connections, name) => {
    for (const element of map.getValuesForKey(name)) {
      connections.push({ element, name })
    }
    return connections
  }, [] as TargetConnection[])
}

function groupConnections(connections: TargetConnection[]): Map<string, Element[]> {
  const grouped = new Map<string, Element[]>()
  for (const { element, name } of connections) {
    const elements = grouped.get(name) || []
    elements.push(element)
    grouped.set(name, elements)
  }
  return grouped
}

function copyMultimap(map: Multimap<string, Element>): Multimap<string, Element> {
  const copy = new Multimap<string, Element>()
  for (const name of map.keys) {
    for (const element of map.getValuesForKey(name)) {
      copy.add(name, element)
    }
  }
  return copy
}
