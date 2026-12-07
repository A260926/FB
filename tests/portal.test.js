import MicroModal from '../src/index.js'

const tick = () => new Promise(resolve => queueMicrotask(() => queueMicrotask(resolve)))
const tab = (element, shiftKey = false) => element.dispatchEvent(new KeyboardEvent('keydown', { key: 'Tab', shiftKey, bubbles: true, cancelable: true }))
const esc = element => element.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }))

let sandbox = null

const mount = (inner) => {
  if (sandbox) sandbox.remove()
  sandbox = document.createElement('div')
  sandbox.innerHTML = inner
  document.body.append(sandbox)
  return sandbox
}

const cleanup = () => {
  if (!sandbox) return
  sandbox.querySelectorAll('.modal').forEach(modal => {
    if (modal.getAttribute('aria-hidden') === 'false') MicroModal.close(modal.id)
    MicroModal.removeModal(modal.id)
  })
  sandbox.remove()
  sandbox = null
}

const orderFrom = (start) => {
  const seen = []
  let current = start
  for (let i = 0; i < 20; i++) {
    seen.push(document.activeElement.id || document.activeElement.getAttribute('data-name') || document.activeElement.tagName)
    tab(document.activeElement)
    if (document.activeElement === start || document.activeElement === current) break // wrapped or trapped
    current = document.activeElement
  }
  return seen
}

export async function register (test) {
  test('nested portal tab order follows the logical tree', async assert => {
    mount(`
      <div id="host">
        <button id="host-btn">host tool</button>
        <div id="p1" data-micromodal-portal="owner1">
          <button id="a1">a1</button>
          <button id="owner2">owner2</button>
        </div>
        <div id="p2" data-micromodal-portal="owner2">
          <button id="b1">b1</button>
          <button id="p-close" data-micromodal-close>portal close</button>
        </div>
      </div>
      <main id="bg"><button id="bg-btn">background</button></main>
      <aside id="orig" inert>originally inert</aside>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <input id="first">
        <button id="owner1">owner1</button>
        <button id="mid">mid</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()

    assert(document.activeElement.id === 'first', 'initial focus is the first logical node')
    const order = orderFrom(document.activeElement)
    assert(JSON.stringify(order) === JSON.stringify(['first', 'owner1', 'a1', 'owner2', 'b1', 'p-close', 'mid']),
      'DFS order: owner descendants then owned portals, no physical duplication (got ' + order.join('>') + ')')

    // wrap backwards from the first node to the last node
    tab(document.activeElement, true)
    assert(document.activeElement.id === 'mid', 'shift-tab wraps to the last node of the layer')
    tab(document.activeElement, true)
    assert(document.activeElement.id === 'p-close', 'shift-tab walks the logical tree backwards')

    cleanup()
  })

  test('shared host is isolated but its ancestor corridor stays usable', async assert => {
    mount(`
      <div id="host">
        <button id="host-btn">host tool</button>
        <div id="p1" data-micromodal-portal="owner1"><button id="a1">a1</button></div>
      </div>
      <main id="bg"><button id="bg-btn">background</button></main>
      <aside id="orig" inert>originally inert</aside>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()

    assert(document.getElementById('host-btn').closest('[inert]') !== null, 'static host button is isolated')
    assert(document.getElementById('bg').hasAttribute('inert'), 'page background is isolated')
    assert(!document.getElementById('host').hasAttribute('inert'), 'host physical ancestor keeps the corridor open')
    assert(!document.getElementById('p1').closest('[inert]'), 'portal physical ancestors are not inert')
    assert(!document.getElementById('a1').closest('[inert]'), 'portal focusable node is reachable')
    assert(document.getElementById('orig').hasAttribute('inert'), 'pre-existing inert element stays restricted')

    // outside focus is pulled back into the current layer
    document.getElementById('bg-btn').focus()
    assert(document.activeElement.id === 'owner1', 'focus leaving the scope returns to the first layer node')
    // moving inside a valid portal is not treated as an outside focus
    document.getElementById('a1').focus()
    assert(document.activeElement.id === 'a1', 'focus movement inside a valid portal is allowed')

    cleanup()
  })

  test('only the top layer scope is active and closing restores logical focus', async assert => {
    mount(`
      <div id="host"><div id="p1" data-micromodal-portal="owner1">
        <button id="a1">a1</button>
        <div id="p-foreign" data-micromodal-portal="foreign-owner"><button id="f1">foreign</button></div>
      </div></div>
      <aside id="foreign-region" inert><span id="foreign-owner"></span></aside>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
      </section>
      <section class="modal" id="m2" tabindex="-1" aria-hidden="true">
        <button id="x1">x1</button>
        <button id="x2">x2</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.initModal('m2', { portalFocus: true })
    let closes = 0
    MicroModal.config('m1', { onClose: () => { closes++ } })
    MicroModal.show('m1')
    await tick()

    // a portal whose owner lives in an inert region can never mix into any layer
    document.getElementById('f1').focus()
    assert(document.activeElement.id === 'owner1', 'portal with a restricted owner cannot receive focus')

    document.getElementById('a1').focus()
    MicroModal.show('m2')
    await tick()
    assert(document.activeElement.id === 'x1', 'new top layer takes the first focus')
    assert(document.getElementById('a1').closest('[inert]') !== null, 'lower layer focusables are isolated under the top layer')
    assert(document.getElementById('host').hasAttribute('inert'), 'the lower layer host subtree is fully inert while another layer is on top')
    const topOrder = orderFrom(document.activeElement)
    assert(JSON.stringify(topOrder) === JSON.stringify(['x1', 'x2']), 'top layer tab cycle excludes lower and foreign portals (got ' + topOrder.join('>') + ')')
    document.getElementById('f1').focus()
    assert(document.activeElement.id === 'x1', 'foreign portal stays excluded while the top layer is open')

    // Escape closes only the top modal, exactly once
    esc(document.activeElement)
    assert(document.getElementById('m2').getAttribute('aria-hidden') === 'true', 'escape closes the top layer')
    assert(document.getElementById('m1').getAttribute('aria-hidden') === 'false', 'lower layer remains open')
    await tick()
    assert(document.activeElement.id === 'a1', 'focus returns to the control still inside the restored layer scope')
    assert(!document.getElementById('host').hasAttribute('inert'), 'lower layer isolation is restored after switching back')

    // a close trigger living in a portal closes exactly the current top modal
    document.getElementById('a1').focus()
    MicroModal.show('m2')
    await tick()
    MicroModal.close('m2')
    await tick()
    assert(closes === 0, 'lower modal has not been closed by the nested layer yet')
    const closeHost = document.createElement('div')
    closeHost.id = 'p-close-host'
    closeHost.setAttribute('data-micromodal-portal', 'owner1')
    closeHost.innerHTML = '<button id="p-close" data-micromodal-close>x</button>'
    document.body.append(closeHost)
    // the observer wires the dynamically added portal into the scope within one checkpoint
    await tick()
    document.getElementById('p-close').click()
    assert(document.getElementById('m1').getAttribute('aria-hidden') === 'true', 'portal close button closes the top modal')
    assert(closes === 1, 'close handling runs a single time')

    closeHost.remove()
    cleanup()
  })

  test('dynamic portal add, re-ownership, cycles and missing owners', async assert => {
    mount(`
      <div id="host">
        <div id="p1" data-micromodal-portal="owner1"><button id="a1">a1</button></div>
      </div>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
        <button id="owner2">owner2</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()

    // add a portal owned by owner2: observer + one microtask make it part of the scope
    const added = document.createElement('div')
    added.id = 'p2'
    added.setAttribute('data-micromodal-portal', 'owner2')
    added.innerHTML = '<button id="b1">b1</button>'
    document.getElementById('host').append(added)
    await tick()
    document.getElementById('b1').focus()
    assert(document.activeElement.id === 'b1', 'newly added portal joins the scope after the observer checkpoint')

    // re-point the portal at a missing owner: its nodes leave the scope and focus falls back
    added.setAttribute('data-micromodal-portal', 'no-such-owner')
    await tick()
    assert(document.activeElement.id === 'owner1', 'focus trapped in a now invalid portal falls back to the first node')
    document.getElementById('b1').focus()
    assert(document.activeElement.id === 'owner1', 'portal with an unresolvable owner is excluded')

    // re-point it back: the subtree becomes reachable again
    added.setAttribute('data-micromodal-portal', 'owner2')
    await tick()
    document.getElementById('b1').focus()
    assert(document.activeElement.id === 'b1', 're-owned portal re-enters the scope')

    // a self referencing cycle can never enter the scope
    const cyclic = document.createElement('div')
    cyclic.setAttribute('data-micromodal-portal', 'cyc-owner')
    cyclic.innerHTML = '<button id="cyc-owner">cycle</button>'
    document.getElementById('host').append(cyclic)
    await tick()
    document.getElementById('cyc-owner').focus()
    assert(document.activeElement.id === 'owner1', 'cyclic portal subtree is rejected')

    // removing a portal while it holds focus also falls back
    document.getElementById('b1').focus()
    added.remove()
    await tick()
    assert(document.activeElement.id === 'owner1', 'removed portal releases focus back to the layer')

    cleanup()
  })

  test('original inert values are restored on close and removeModal', async assert => {
    mount(`
      <div id="host">
        <button id="host-btn">host tool</button>
        <div id="p1" data-micromodal-portal="owner1"><button id="a1">a1</button></div>
      </div>
      <main id="bg"><button id="bg-btn">background</button></main>
      <aside id="orig" inert>originally inert</aside>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()
    assert(document.getElementById('bg').hasAttribute('inert'), 'library isolates the background while open')
    assert(document.getElementById('orig').hasAttribute('inert'), 'original inert region remains inert while open')

    MicroModal.close('m1')
    await tick()
    assert(!document.getElementById('bg').hasAttribute('inert'), 'library-added inert is removed after close')
    assert(!document.getElementById('host').hasAttribute('inert'), 'host returns to its original state')
    assert(document.getElementById('orig').hasAttribute('inert'), 'originally inert element keeps being restricted')

    // same guarantee through removeModal
    MicroModal.show('m1')
    await tick()
    assert(document.getElementById('bg').hasAttribute('inert'), 'background isolated again on reopen')
    MicroModal.removeModal('m1')
    await tick()
    assert(!document.getElementById('bg').hasAttribute('inert'), 'removeModal restores managed inert attributes')
    assert(document.getElementById('orig').hasAttribute('inert'), 'removeModal preserves original inert')

    sandbox?.remove()
    sandbox = null
  })

  test('empty scope falls back to the tabindex=-1 dialog root', async assert => {
    mount(`
      <div id="host"><div id="p1" data-micromodal-portal="owner1"><button id="a1" hidden>hidden</button></div></div>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1" disabled>owner1</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()
    assert(document.activeElement.id === 'm1', 'dialog root receives focus without candidates')
    tab(document.activeElement)
    assert(document.activeElement.id === 'm1', 'tabbing with no candidates stays on the dialog root')

    cleanup()
  })

  test('originally inert or hidden portal roots are never force-unlocked', async assert => {
    mount(`
      <div id="host">
        <div id="p-locked" inert data-micromodal-portal="owner1"><button id="locked-btn">locked</button></div>
        <div id="p-hidden" hidden data-micromodal-portal="owner1"><button id="hidden-btn">hidden</button></div>
        <div id="p-ok" data-micromodal-portal="owner1"><button id="ok-btn">ok</button></div>
      </div>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
      </section>
    `)
    MicroModal.initModal('m1', { portalFocus: true })
    MicroModal.show('m1')
    await tick()

    assert(document.getElementById('p-locked').hasAttribute('inert'), 'library does not strip original inert off a portal root')
    document.getElementById('locked-btn').focus()
    assert(document.activeElement.id === 'owner1', 'nodes inside an originally inert portal cannot receive focus')
    document.getElementById('hidden-btn').focus()
    assert(document.activeElement.id === 'owner1', 'nodes inside a hidden portal cannot receive focus')
    document.getElementById('ok-btn').focus()
    assert(document.activeElement.id === 'ok-btn', 'an unrestricted sibling portal still joins the scope')

    cleanup()
  })

  test('portalFocus disabled keeps the original physical-descendant behavior', async assert => {
    mount(`
      <div id="host"><div id="p1" data-micromodal-portal="owner1"><button id="a1">a1</button></div></div>
      <main id="bg"><button id="bg-btn">background</button></main>
      <section class="modal" id="m1" tabindex="-1" aria-hidden="true">
        <button id="owner1">owner1</button>
        <button id="mid">mid</button>
      </section>
    `)
    MicroModal.initModal('m1') // portalFocus defaults to false
    MicroModal.show('m1')
    await tick()
    assert(document.activeElement.id === 'owner1', 'ordinary initial focus is unchanged')

    // the external portal never joins the physical focus cycle
    tab(document.getElementById('mid'))
    assert(document.activeElement.id === 'owner1', 'tab on the last physical node wraps to the first physical node')
    tab(document.getElementById('owner1'), true)
    assert(document.activeElement.id === 'mid', 'shift-tab stays inside the physical modal')
    assert(!document.getElementById('bg').hasAttribute('inert'), 'no native inert isolation without the flag')
    assert(!document.getElementById('host').hasAttribute('inert'), 'host is untouched without the flag')
    document.getElementById('a1').focus()
    assert(document.activeElement.id === 'a1', 'external portal focus is not managed without the flag')

    cleanup()
  })
}
