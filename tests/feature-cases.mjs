// Real-host page assertions for Application pause/resume.
//
// Runs inside task_support/feature.html against the compiled sources
// (.task-build). Every DOM change below is performed through the document and
// observed by the production MutationObserver-based observers; assertions wait
// for frames/microtasks so the browser actually records and dispatches the
// mutations.
const FIXTURE = `
<div id="host" data-controller="probe alpha beta" data-alpha-count-value="1" data-beta-count-value="1">
  <div id="paused">
    <span id="solo" data-probe-target="item" data-alpha-target="item" data-beta-target="item">solo</span>
    <button id="act" data-action="click->probe#note click->alpha#note">note</button>
  </div>
  <div id="other">
    <span id="outside" data-probe-target="item">outside</span>
    <button id="outact" data-action="click->probe#note">outside action</button>
  </div>
</div>
<div id="lonely" data-controller="probe"><span data-probe-target="item">lonely</span></div>
<div id="sink"></div>
`

const OUTLET_FIXTURE = `
<div id="outlet-host" data-controller="watcher" data-watcher-part-outlet=".part">
  <div id="outlet-scene"><span id="w1" data-watcher-target="item">w1</span></div>
</div>
<div id="part-one" class="part" data-controller="part"></div>
<div id="part-sink"></div>
`

const nextFrame = () => new Promise((resolve) => requestAnimationFrame(() => setTimeout(resolve, 0)))
const settle = async (frames = 3) => {
  for (let i = 0; i < frames; i++) await nextFrame()
}

// The fixture is inserted before the application starts, then the application
// is given a few frames to connect all controllers before assertions begin.
export async function run(check) {
  const Stimulus = await import('../.task-build/src/index.js')
  const { Application, Controller } = Stimulus

  const fixture = document.querySelector('#fixture')
  if (!fixture) throw Error('missing #fixture')
  fixture.innerHTML = FIXTURE

  await settle()

  const log = []
  let connects = { alpha: 0, beta: 0, probe: 0 }
  let disconnects = { alpha: 0, beta: 0, probe: 0 }

  class Alpha extends Controller {
    static targets = ['item']
    static values = { count: Number }

    connect() { connects.alpha++; log.push('alpha:connect') }
    disconnect() { disconnects.alpha++; log.push('alpha:disconnect') }
    note() { log.push('alpha:note') }
    itemTargetConnected(element) { log.push('alpha:target+:' + element.id) }
    itemTargetDisconnected(element) { log.push('alpha:target-:' + element.id) }
    countValueChanged(value, previous) { log.push('alpha:count:' + value + ':' + String(previous)) }
  }

  class Beta extends Controller {
    static targets = ['item']
    static values = { count: Number }

    connect() { connects.beta++; log.push('beta:connect') }
    disconnect() { disconnects.beta++; log.push('beta:disconnect') }
    itemTargetConnected(element) { log.push('beta:target+:' + element.id) }
    itemTargetDisconnected(element) { log.push('beta:target-:' + element.id) }
    countValueChanged(value, previous) { log.push('beta:count:' + value + ':' + String(previous)) }
  }

  class Probe extends Controller {
    static targets = ['item']
    static values = { count: Number }

    connect() { connects.probe++; log.push('probe:connect:' + (this.element.id || this.element.className)) }
    disconnect() { disconnects.probe++; log.push('probe:disconnect:' + (this.element.id || this.element.className)) }
    note(event) {
      log.push('probe:note:' + event.type)
    }
    itemTargetConnected(element) { log.push('probe:target+:' + element.id) }
    itemTargetDisconnected(element) { log.push('probe:target-:' + element.id) }
    countValueChanged(value, previous) { log.push('probe:count:' + value + ':' + String(previous)) }
  }

  const app = Application.start(document.documentElement)
  app.register('alpha', Alpha)
  app.register('beta', Beta)
  app.register('probe', Probe)

  await settle()

  const host = document.querySelector('#host')
  const paused = document.querySelector('#paused')
  const other = document.querySelector('#other')
  const alpha = app.getControllerForElementAndIdentifier(host, 'alpha')
  const beta = app.getControllerForElementAndIdentifier(host, 'beta')
  const probe = app.getControllerForElementAndIdentifier(host, 'probe')

  check(alpha && beta && probe, 'controllers connected to the host')
  if (alpha === null || beta === null || probe === null) throw Error('controllers missing at host: ' + JSON.stringify(connects))
  const hostedConnects = log.filter((entry) => entry === 'probe:connect:host')
  check(connects.alpha === 1 && connects.beta === 1, 'each controller connected once: ' + JSON.stringify(connects))
  check(hostedConnects.length === 1, 'probe connected once at the host')
  check(alpha.itemTargets.length === 1 && alpha.itemTargets[0].id === 'solo', 'alpha target observed')
  check(alpha.countValue === 1, 'initial value observed')

  // --- Nested coverage ----------------------------------------------------
  log.length = 0
  const outer = app.pause(host)
  const inner = app.pause(paused)

  host.setAttribute('data-alpha-count-value', '2')
  host.setAttribute('data-alpha-count-value', '7')
  host.setAttribute('data-alpha-count-value', '3')
  document.querySelector('#act').click()
  document.querySelector('#outact').click()
  await settle()

  check(log.length === 0, 'no callbacks or actions while a pause handle covers the host')

  inner.resume()
  await settle()

  check(log.length === 0, 'inner release keeps the region paused while the outer handle is active')
  check(connects.alpha === 1 && disconnects.alpha === 0, 'no reconnect while still covered')

  outer.resume()
  await settle()

  check(log.includes('alpha:count:3:1'), 'resume delivers one value callback from start to final value')
  const valueCallbacks = log.filter((entry) => entry.startsWith('alpha:count:'))
  check(valueCallbacks.length === 1, 'repeated value writes coalesce into a single delivery')
  check(!log.includes('alpha:note'), 'actions dispatched during the pause are not delivered')
  check(app.getControllerForElementAndIdentifier(host, 'alpha') === alpha, 'same controller instance after resume')
  check(alpha.countValue === 3, 'final value visible after resume')

  // --- Resume ordering: value, then target diff, then actions ------------
  log.length = 0
  const handle = app.pause(host)

  const solo = document.querySelector('#solo')
  solo.remove()
  document.querySelector('#sink').appendChild(solo)
  host.setAttribute('data-alpha-count-value', '11')
  await settle()

  check(log.length === 0, 'removing a target and changing a value is silent while paused')
  handle.resume()
  await settle()

  const ordered = ['alpha:count:11:3', 'alpha:target-:solo', 'beta:target-:solo']
  const positions = ordered.map((entry) => log.indexOf(entry))
  check(positions.every((position) => position >= 0), 'resume reports value and target removals')
  check(positions[0] < positions[1] && positions[1] < positions[2], 'value delivery precedes target diffs')
  check(log.filter((entry) => entry.startsWith('alpha:target-')).length === 1, 'exactly one disconnect per removed target')

  log.length = 0
  const readd = app.pause(host)
  const newbie = document.createElement('span')
  newbie.id = 'newbie'
  newbie.setAttribute('data-probe-target', 'item')
  newbie.setAttribute('data-alpha-target', 'item')
  paused.insertBefore(newbie, document.querySelector('#act'))
  await settle()
  check(log.length === 0, 'adding a target is silent while paused')
  readd.resume()
  await settle()
  check(log.includes('probe:target+:newbie'), 'retained target observer reports the added target')
  check(log.includes('alpha:target+:newbie'), 'second controller on the same host reports the added target')

  // --- Same target removed then re-added inside the subtree ---------------
  log.length = 0
  const churn = app.pause(host)
  const moveable = document.querySelector('#newbie')
  moveable.remove()
  paused.insertBefore(moveable, document.querySelector('#act'))
  moveable.removeAttribute('data-probe-target')
  moveable.setAttribute('data-probe-target', 'item')
  await settle()
  check(log.length === 0, 'target churn inside the paused subtree is silent')
  churn.resume()
  await settle()
  check(log.filter((entry) => entry.includes(':target-:newbie')).length === 0, 'same target removed and re-added is not disconnected')
  check(log.filter((entry) => entry.includes(':target+:newbie')).length === 0, 'same target removed and re-added is not reconnected either')

  // --- Element leaves the paused subtree: handled by its new coverage -----
  log.length = 0
  const leaving = app.pause(host)
  const emigrate = document.querySelector('#newbie')
  // #sink is outside the host's controller scope: the element really changes
  // coverage, unlike a move between two descendants of the host.
  document.querySelector('#sink').appendChild(emigrate)
  await settle()
  leaving.resume()
  await settle()
  check(log.includes('alpha:target-:newbie') && log.includes('probe:target-:newbie'), 'target moved out of the paused subtree is disconnected')

  // --- True document detachment still disconnects ------------------------
  log.length = 0
  const detached = document.querySelector('#lonely')
  const lonely = app.getControllerForElementAndIdentifier(detached, 'probe')
  check(lonely, 'detached fixture controller connected')
  const detach = app.pause(host)
  detached.remove()
  await settle()
  check(log.includes('probe:disconnect:lonely') && disconnects.probe >= 1, 'a controller removed from the document disconnects while paused')
  check(lonely && app.getControllerForElementAndIdentifier(detached, 'probe') === null, 'detached controller is no longer registered')
  detach.resume()
  await settle()
  check(!log.includes('probe:connect:lonely'), 'resume does not revive a detached controller')

  // --- Pause requested from inside a resume callback ---------------------
  log.length = 0
  const replay = app.pause(host)
  log.length = 0
  let reentered = null
  const originalChanged = probe.countValueChanged.bind(probe)
  probe.countValueChanged = function (value, previous) {
    originalChanged(value, previous)
    log.push('probe:reentrant')
    reentered = app.pause(other)
  }
  host.setAttribute('data-probe-count-value', '5')
  replay.resume()
  await settle()
  check(reentered, 'a callback may pause another region during resume')
  check(log.includes('probe:reentrant'), 'the controller callback ran during resume')
  check(log.includes('probe:count:5:0'), 'value delivery completed before the re-entrant handle took effect')
  reentered.resume()
  await settle()

  // --- Stop Application with an outstanding handle -----------------------
  log.length = 0
  const pending = app.pause(host)
  check(pending.paused === true, 'handle reports paused before release')
  check(app.pauseManager.hasActiveHandles === true, 'manager tracks the outstanding handle')

  host.setAttribute('data-alpha-count-value', '99')
  document.querySelector('#act').click()
  await settle()
  check(log.length === 0, 'nothing is delivered while the handle is outstanding')

  app.stop()
  await settle()
  check(app.pauseManager.hasActiveHandles === false, 'stopping the application clears outstanding handles')
  check(app.pauseManager.isStopped === true, 'stopping the application stops the pause manager')
  check(pending.resume() === false, 'releasing a handle after stop is a no-op')
  log.length = 0
  document.querySelector('#act').click()
  await settle()
  check(log.filter((entry) => entry.endsWith(':note')).length === 0, 'actions are not delivered after stop')
  check(log.length === 0, 'stopping while paused does not release a burst of deferred callbacks')
  check(connects.alpha === 1 && connects.beta === 1, 'stopping while paused causes no duplicate connect')

  // --- An Application can be stopped and a new one started ---------------
  const successor = Application.start(document.documentElement)
  successor.register('probe', Probe)
  await settle()

  const successorProbe = successor.getControllerForElementAndIdentifier(host, 'probe')
  check(successorProbe != null, 'a fresh application connects its own controller instance')
  check(successorProbe !== probe, 'a fresh application does not reuse stopped controller instances')
  successor.stop()

  // --- Outlets follow the same pause contract -----------------------------
  const outletContainer = document.querySelector('#outlet-fixture')
  outletContainer.innerHTML = OUTLET_FIXTURE

  const outletLog = []
  class Part extends Controller {
    connect() { outletLog.push('part:connect:' + this.element.id) }
    disconnect() { outletLog.push('part:disconnect:' + this.element.id) }
  }
  class Watcher extends Controller {
    static targets = ['item']
    static outlets = ['part']
    connect() { outletLog.push('watcher:connect') }
    disconnect() { outletLog.push('watcher:disconnect') }
    itemTargetConnected(element) { outletLog.push('watcher:target+:' + element.id) }
    itemTargetDisconnected(element) { outletLog.push('watcher:target-:' + element.id) }
    partOutletConnected(outlet, element) { outletLog.push('watcher:outlet+:' + element.id) }
    partOutletDisconnected(outlet, element) { outletLog.push('watcher:outlet-:' + element.id) }
  }

  const outletApp = Application.start(document.documentElement)
  outletApp.register('part', Part)
  outletApp.register('watcher', Watcher)
  await settle()

  const outletHost = document.querySelector('#outlet-host')
  const watcher = outletApp.getControllerForElementAndIdentifier(outletHost, 'watcher')
  check(watcher && watcher.partOutlets.length === 1, 'outlet observer connected before pause')

  outletLog.length = 0
  const outletHandle = outletApp.pause(outletHost)
  document.querySelector('#part-one').remove()
  const freshPart = document.createElement('div')
  freshPart.id = 'part-two'
  freshPart.className = 'part'
  freshPart.setAttribute('data-controller', 'part')
  document.body.appendChild(freshPart)
  const extraTarget = document.createElement('span')
  extraTarget.id = 'w2'
  extraTarget.setAttribute('data-watcher-target', 'item')
  document.querySelector('#outlet-scene').appendChild(extraTarget)
  await settle()
  const watcherDuringPause = outletLog.filter((entry) => entry.startsWith('watcher:'))
  check(watcherDuringPause.length === 0, 'outlet changes are silent while paused: ' + outletLog.join(','))
  outletHandle.resume()
  await settle()

  check(outletLog.includes('watcher:outlet-:part-one'), 'removed outlet is reported after the value/target/outlet resume sequence')
  check(outletLog.includes('watcher:outlet+:part-two'), 'outlet newly matching after pause is reported')
  check(outletLog.includes('watcher:target+:w2'), 'target added while paused is reported by the retained observer')
  const outletPositions = [
    outletLog.indexOf('watcher:target+:w2'),
    outletLog.indexOf('watcher:outlet-:part-one'),
    outletLog.indexOf('watcher:outlet+:part-two'),
  ].filter((position) => position >= 0)
  check(outletPositions.length === 3, 'outlet and target notifications were all delivered')

  outletApp.stop()
}
