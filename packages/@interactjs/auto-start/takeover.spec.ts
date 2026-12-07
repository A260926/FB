import drag from '@interactjs/actions/drag/plugin'
import gesture from '@interactjs/actions/gesture/plugin'
import type { TransitionEvent } from '@interactjs/core/InteractEvent'
import * as helpers from '@interactjs/core/tests/_helpers'
import inertia from '@interactjs/inertia/plugin'
import modifiersBase from '@interactjs/modifiers/base'
import restrict from '@interactjs/modifiers/restrict/pointer'
import snap from '@interactjs/modifiers/snap/pointer'
import * as pointerUtils from '@interactjs/utils/pointerUtils'

import autoStart from './base'
import takeover from './takeover'

const ACTION_EVENTS =
  'dragstart dragmove dragend gesturestart gesturemove gestureend transition'

function makeTouch(pointerId: number, target: any) {
  const coords: pointerUtils.MockCoords = {
    page: { x: 0, y: 0 },
    client: { x: 0, y: 0 },
    timeStamp: 0,
    pointerId,
    target,
    pointerType: 'touch',
    type: 'pointerdown',
    buttons: 1,
  }

  // keep client and page identical for simplicity
  coords.client = coords.page

  return { coords, event: pointerUtils.coordsToEvent(coords) }
}

describe('auto-start/takeover', () => {
  function testEnv({ plugins = [], rect } : { plugins?: any[]; rect?: any } = {}) {
    const env = helpers.testEnv({
      plugins: [drag, gesture, autoStart, takeover, ...plugins],
      rect: rect || { left: 0, top: 0, right: 100, bottom: 100 },
    })
    const { scope, interaction, target } = env

    interaction.pointerType = 'touch'

    const now = { current: 0 }
    scope.now = () => now.current

    const fired: any[] = []
    env.interactable.on(ACTION_EVENTS, (event: any) => fired.push(event))

    const setPosition = (pointer: any, x: number, y: number) => {
      pointer.coords.page.x = x
      pointer.coords.page.y = y
    }

    return {
      ...env,
      fired,
      types: () => fired.map((event) => event.type),
      newTouch: (pointerId: number) => makeTouch(pointerId, target),
      down(pointer: any, x: number, y: number, t: number) {
        now.current = t
        setPosition(pointer, x, y)
        pointer.coords.type = 'pointerdown'
        interaction.pointerDown(pointer.event, pointer.event, target)
      },
      move(pointer: any, x: number, y: number, t: number) {
        now.current = t
        setPosition(pointer, x, y)
        pointer.coords.type = 'pointermove'
        interaction.pointerMove(pointer.event, pointer.event, target)
      },
      up(pointer: any, t: number, type = 'pointerup') {
        now.current = t
        pointer.coords.type = type
        interaction.pointerUp(pointer.event, pointer.event, target, target)
      },
    }
  }

  test('default strategy keeps the old behaviour', () => {
    const { interaction, interactable, fired, types, newTouch, down, move, up } = testEnv()

    interactable.draggable(true).gesturable(true)

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)

    // drag started
    expect(types()).toEqual(['dragstart', 'dragmove'])

    down(p2, 100, 0, 20)

    // no transition without the takeover option and the drag continues
    expect(types()).toEqual(['dragstart', 'dragmove'])
    expect(interaction.prepared.name).toBe('drag')

    move(p1, 30, 0, 30)

    // the second finger is simply averaged in - the old jump is preserved
    expect(fired[2].type).toBe('dragmove')
    expect(fired[2].dx).toBe(55)
    expect(fired[2].dy).toBe(0)

    // lifting one finger ends the whole interaction like before
    up(p1, 40)
    expect(types()).toEqual(['dragstart', 'dragmove', 'dragmove', 'dragend'])
    expect(interaction.interacting()).toBe(false)

    up(p2, 50)
    expect(types()).toHaveLength(4)
    expect(fired.some((event) => event.type === 'transition')).toBe(false)
  })

  test('drag <-> gesture takeover with alternating finger lifts', () => {
    const { interaction, interactable, fired, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: true }).gesturable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    move(p1, 20, 0, 20)

    // a second finger switches to a gesture in the same interaction
    down(p2, 100, 0, 30)

    expect(interaction.interacting()).toBe(true)
    expect(interaction.prepared.name).toBe('gesture')

    const transition1 = fired[3] as TransitionEvent
    expect(transition1.type).toBe('transition')
    expect(transition1.prevAction).toBe('drag')
    expect(transition1.action).toBe('gesture')
    expect(transition1.pointers).toEqual([p1.event, p2.event])
    // the coordinate base is reset - the transition itself has zero delta
    expect([transition1.dx, transition1.dy]).toEqual([0, 0])
    expect([transition1.pageX, transition1.pageY]).toEqual([60, 0])

    // gesture state is reset to the takeover point
    expect(interaction.gesture).toMatchObject({
      angle: 0,
      distance: 80,
      scale: 1,
      startAngle: 0,
      startDistance: 80,
    })

    // rotation and scaling continue from the takeover point
    move(p2, 100, 40, 40)

    const gesturemove = fired[4]
    expect(gesturemove.type).toBe('gesturemove')
    // the first gesture move is measured from the transition point
    expect([gesturemove.dx, gesturemove.dy]).toEqual([0, 20])
    expect(gesturemove.scale).toBeCloseTo(Math.hypot(80, 40) / 80)
    expect(gesturemove.angle).toBeCloseTo(26.565)

    // lifting one finger lets the remaining finger keep dragging
    up(p1, 50)

    expect(interaction.interacting()).toBe(true)
    expect(interaction.prepared.name).toBe('drag')

    const transition2 = fired[5] as TransitionEvent
    expect(transition2.type).toBe('transition')
    expect(transition2.prevAction).toBe('gesture')
    expect(transition2.action).toBe('drag')
    expect(transition2.pointers).toEqual([p2.event])
    // the base is the remaining finger's position, not the touch average
    expect([transition2.pageX, transition2.pageY]).toEqual([100, 40])

    // the drag continues from the remaining finger without a jump
    move(p2, 130, 50, 60)

    expect(fired[6].type).toBe('dragmove')
    expect([fired[6].dx, fired[6].dy]).toEqual([30, 10])

    // pressing the first finger again switches back to a gesture
    down(p1, 0, 100, 70)

    const transition3 = fired[7] as TransitionEvent
    expect(transition3.type).toBe('transition')
    expect(transition3.prevAction).toBe('drag')
    expect(transition3.action).toBe('gesture')
    expect(transition3.pointers).toEqual([p2.event, p1.event])
    expect([transition3.pageX, transition3.pageY]).toEqual([65, 75])

    // and lifting the other finger switches back to a drag again
    up(p2, 80)

    const transition4 = fired[8] as TransitionEvent
    expect(transition4.type).toBe('transition')
    expect(transition4.prevAction).toBe('gesture')
    expect(transition4.action).toBe('drag')
    expect(transition4.pointers).toEqual([p1.event])
    expect([transition4.pageX, transition4.pageY]).toEqual([0, 100])

    move(p1, 10, 110, 90)
    expect(fired[9].type).toBe('dragmove')
    expect([fired[9].dx, fired[9].dy]).toEqual([10, 10])

    // the last finger up ends the interaction for real
    up(p1, 100)

    expect(types()).toEqual([
      'dragstart',
      'dragmove',
      'dragmove',
      'transition',
      'gesturemove',
      'transition',
      'dragmove',
      'transition',
      'transition',
      'dragmove',
      'dragend',
    ])

    // the interaction kept its identity through all transitions
    expect(new Set(fired.map((event) => event.interaction)).size).toBe(1)
    // no faked end/start event pairs were fired
    expect(fired.filter((event) => event.type === 'dragstart')).toHaveLength(1)
    expect(fired.filter((event) => event.type === 'dragend')).toHaveLength(1)
    expect(fired.some((event) => /gesture(start|end)/.test(event.type))).toBe(false)

    expect(interaction.interacting()).toBe(false)
    expect(interaction.pointers).toHaveLength(0)
  })

  test('explicit takeover action names', () => {
    const { interaction, interactable, fired, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: 'gesture' }).gesturable({ takeover: 'drag' })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    expect(fired[2].prevAction).toBe('drag')
    expect(fired[2].action).toBe('gesture')

    up(p1, 30)

    expect(fired[3].prevAction).toBe('gesture')
    expect(fired[3].action).toBe('drag')

    up(p2, 40)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'transition', 'dragend'])
    expect(interaction.interacting()).toBe(false)
  })

  test('takeover respects maxInteractions(1)', () => {
    const { interact, interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: true }).gesturable({ takeover: true })
    interact.maxInteractions(1)

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    // the transitioning interaction doesn't count against the limit itself
    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
    expect(interaction.prepared.name).toBe('gesture')

    up(p1, 30)
    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'transition'])

    up(p2, 40)
    expect(interaction.interacting()).toBe(false)
  })

  test('no takeover if the target action is not enabled', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    // gesturable is not enabled, so a second finger can't take over
    interactable.draggable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    expect(types()).toEqual(['dragstart', 'dragmove'])
    expect(interaction.prepared.name).toBe('drag')

    up(p1, 30)
    expect(types()).toEqual(['dragstart', 'dragmove', 'dragend'])

    up(p2, 40)
  })

  test('a gesture without takeover option still ends on finger lift', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: true }).gesturable(true)

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    down(p2, 100, 0, 10)
    move(p1, 10, 10, 20)

    expect(types()).toEqual(['gesturestart', 'gesturemove'])

    // gesturable has no takeover option, so the interaction ends
    up(p1, 30)

    expect(types()).toEqual(['gesturestart', 'gesturemove', 'gestureend'])
    expect(interaction.interacting()).toBe(false)

    up(p2, 40)
    expect(types()).toHaveLength(3)
  })

  test('cancel ends the interaction cleanly without a takeover', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: true }).gesturable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])

    // cancelling a touch doesn't take over - the gesture ends
    up(p2, 30, 'pointercancel')

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'gestureend'])
    expect(interaction.interacting()).toBe(false)
    expect(interaction.pointers).toHaveLength(1)

    // the remaining touch doesn't restart or continue anything
    move(p1, 20, 0, 40)
    up(p1, 50)

    expect(types()).toHaveLength(4)
    expect(interaction.pointers).toHaveLength(0)
  })

  test('snap modifier state is reset on transition', () => {
    const { interaction, interactable, fired, types, newTouch, down, move, up } = testEnv({
      plugins: [modifiersBase],
    })

    interactable
      .draggable({
        takeover: true,
        modifiers: [snap({ targets: [{ x: 10, y: 0 }] })],
      })
      .gesturable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 12, 0, 10)

    // the drag move is snapped
    expect([fired[1].pageX, fired[1].pageY]).toEqual([10, 0])

    down(p2, 100, 0, 20)

    // the transition point itself is not snapped
    expect(fired[2].type).toBe('transition')
    expect([fired[2].pageX, fired[2].pageY]).toEqual([56, 0])
    // the gesture has no modifiers
    expect(interaction.modification.states).toHaveLength(0)

    move(p2, 100, 20, 30)

    // the gesture move is not snapped with the drag's modifier state
    expect(fired[3].type).toBe('gesturemove')
    expect([fired[3].pageX, fired[3].pageY]).toEqual([56, 10])

    up(p1, 40)

    // the drag's modifiers are prepared again for the transition back
    expect(interaction.modification.states).toHaveLength(1)

    move(p2, 110, 30, 50)

    // and snapping applies to drag moves after the transition
    expect(fired[5].type).toBe('dragmove')
    expect([fired[5].pageX, fired[5].pageY]).toEqual([10, 0])

    up(p2, 60)
    expect(types()).toEqual([
      'dragstart',
      'dragmove',
      'transition',
      'gesturemove',
      'transition',
      'dragmove',
      'dragend',
    ])
  })

  test('restrict modifier applies after transition', () => {
    const { interactable, fired, newTouch, down, move, up } = testEnv({
      plugins: [modifiersBase],
    })

    interactable
      .draggable({
        takeover: true,
        modifiers: [restrict({ restriction: { left: 0, top: 0, right: 50, bottom: 50 } })],
      })
      .gesturable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 10, 10, 0)
    move(p1, 60, 60, 10)

    // restricted during the drag
    expect([fired[1].pageX, fired[1].pageY]).toEqual([50, 50])

    down(p2, 100, 100, 20)
    move(p2, 120, 120, 30)

    // not restricted during the gesture
    expect(fired[3].type).toBe('gesturemove')
    expect([fired[3].pageX, fired[3].pageY]).toEqual([90, 90])

    up(p1, 40)
    move(p2, 130, 130, 50)

    // restricted again after the transition back to drag
    expect(fired[5].type).toBe('dragmove')
    expect([fired[5].pageX, fired[5].pageY]).toEqual([50, 50])

    up(p2, 60)
  })

  test('inertia does not reuse the previous action velocity', () => {
    const { interaction, interactable, fired, types, newTouch, down, move, up } = testEnv({
      plugins: [inertia],
    })

    interactable
      .draggable({ takeover: true, inertia: { enabled: true } })
      .gesturable({ takeover: true })
      .on('draginertiastart gestureinertiastart', (event: any) => fired.push(event))

    const [p1, p2] = [newTouch(1), newTouch(2)]

    // control: a fast throw without a takeover starts inertia
    down(p1, 0, 0, 0)
    move(p1, 100, 0, 10)
    up(p1, 20)

    expect(interaction.inertia.active).toBe(true)
    expect(types()).toContain('draginertiastart')

    interaction.stop()
    fired.length = 0

    // the same throw, but the second finger takes over before the release
    down(p1, 0, 0, 1000)
    move(p1, 100, 0, 1010)

    expect(interaction.coords.velocity.client.x).toBeGreaterThan(100)

    down(p2, 200, 0, 1020)

    // the velocity was reset at the transition
    expect(interaction.coords.velocity.client).toMatchObject({ x: 0, y: 0 })

    up(p2, 1030)
    up(p1, 1040)

    // no inertia throw and no smooth end are started from the stale velocity
    expect(interaction.inertia.active).toBe(false)
    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'transition', 'dragend'])
  })

  test('inertia disabled - takeover sequence ends cleanly', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv({
      plugins: [inertia],
    })

    interactable
      .draggable({ takeover: true, inertia: { enabled: false } })
      .gesturable({ takeover: true, inertia: { enabled: false } })
      .on('draginertiastart gestureinertiastart', (event: any) => {
        throw new Error(`unexpected ${event.type}`)
      })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 100, 0, 10)
    down(p2, 200, 0, 20)
    up(p2, 30)
    up(p1, 40)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'transition', 'dragend'])
    expect(interaction.inertia.active).toBe(false)
    expect(interaction.interacting()).toBe(false)
  })

  test('stopping the interaction in a transition listener ends cleanly', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable
      .draggable({ takeover: true })
      .gesturable({ takeover: true })
      .on('transition', (event: TransitionEvent) => {
        event.interaction.stop()
      })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    // the transition event was fired and the interaction was stopped
    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
    expect(interaction.interacting()).toBe(false)

    // nothing else happens after the stop
    move(p1, 20, 0, 30)
    up(p1, 40)
    up(p2, 50)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
    expect(interaction.pointers).toHaveLength(0)
  })

  test('stopping the interaction in a transition listener on finger lift', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable
      .draggable({ takeover: true })
      .gesturable({ takeover: true })
      .on('transition', (event: TransitionEvent) => {
        // only stop on the gesture -> drag transition
        if (event.prevAction === 'gesture') {
          event.interaction.stop()
        }
      })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
    expect(interaction.interacting()).toBe(true)

    // the gesture -> drag transition is stopped by the listener
    up(p1, 30)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition', 'transition'])
    expect(interaction.interacting()).toBe(false)

    up(p2, 40)
    expect(types()).toHaveLength(4)
  })

  test('unsetting the interactable ends the interaction cleanly', () => {
    const { interaction, interactable, types, newTouch, down, move, up } = testEnv()

    interactable.draggable({ takeover: true }).gesturable({ takeover: true })

    const [p1, p2] = [newTouch(1), newTouch(2)]

    down(p1, 0, 0, 0)
    move(p1, 10, 0, 10)
    down(p2, 100, 0, 20)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
    expect(interaction.interacting()).toBe(true)

    interactable.unset()

    expect(interaction.interacting()).toBe(false)

    // pointer events after the target is gone don't throw or fire
    up(p1, 30)
    up(p2, 40)

    expect(types()).toEqual(['dragstart', 'dragmove', 'transition'])
  })

  test('takeover through dispatched document pointer events', () => {
    // minimal PointerEvent polyfill for jsdom
    class PointerEventPolyfill extends window.MouseEvent {
      pointerId: number
      pointerType: string

      constructor(type: string, init: any = {}) {
        super(type, init)
        this.pointerId = init.pointerId ?? 1
        this.pointerType = init.pointerType ?? 'mouse'
        Object.defineProperty(this, 'pageX', { value: init.pageX ?? init.clientX ?? 0 })
        Object.defineProperty(this, 'pageY', { value: init.pageY ?? init.clientY ?? 0 })
      }
    }

    const prevPointerEvent = (window as any).PointerEvent
    ;(window as any).PointerEvent = PointerEventPolyfill

    try {
      const { scope, interaction, interactable, target, fired, types } = testEnv()

      interactable.draggable({ takeover: true }).gesturable({ takeover: true })

      const fire = (type: string, pointerId: number, x = 0, y = 0) => {
        target.dispatchEvent(
          new PointerEventPolyfill(type, {
            bubbles: true,
            pointerId,
            pointerType: 'touch',
            clientX: x,
            clientY: y,
            buttons: 1,
          }),
        )
      }

      fire('pointerdown', 1, 0, 0)
      fire('pointermove', 1, 20, 0)

      expect(types()).toEqual(['dragstart', 'dragmove'])
      // the first pointer reused the idle interaction
      expect(scope.interactions.list).toHaveLength(1)

      // the second finger joins the same interaction and takes over
      fire('pointerdown', 2, 100, 0)

      expect(scope.interactions.list).toHaveLength(1)
      expect(interaction.pointers).toHaveLength(2)
      expect(fired[2].type).toBe('transition')
      expect(fired[2].prevAction).toBe('drag')
      expect(fired[2].action).toBe('gesture')

      fire('pointermove', 2, 100, 40)
      expect(fired[3].type).toBe('gesturemove')

      // lifting the first finger continues with a drag
      fire('pointerup', 1)

      expect(fired[4].type).toBe('transition')
      expect(fired[4].prevAction).toBe('gesture')
      expect(fired[4].action).toBe('drag')
      expect(interaction.interacting()).toBe(true)

      fire('pointermove', 2, 120, 50)
      expect(fired[5].type).toBe('dragmove')
      expect([fired[5].dx, fired[5].dy]).toEqual([20, 10])

      fire('pointerup', 2)

      expect(types()).toEqual([
        'dragstart',
        'dragmove',
        'transition',
        'gesturemove',
        'transition',
        'dragmove',
        'dragend',
      ])
      expect(interaction.pointers).toHaveLength(0)
    } finally {
      ;(window as any).PointerEvent = prevPointerEvent
    }
  })
})
