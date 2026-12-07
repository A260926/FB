import type { Interactable } from '@interactjs/core/Interactable'
import type { Interaction } from '@interactjs/core/Interaction'
import type { Scope, SignalArgs, Plugin } from '@interactjs/core/scope'
import type { ActionName, Element } from '@interactjs/core/types'
import { nodeContains } from '@interactjs/utils/domUtils'
import is from '@interactjs/utils/is'
import * as pointerUtils from '@interactjs/utils/pointerUtils'

import autoStart from './base'

declare module '@interactjs/core/options' {
  interface PerActionDefaults {
    /**
     * ```js
     * interact(target)
     *   .draggable({ takeover: 'gesture' })
     *   .gesturable({ takeover: 'drag' })
     * ```
     *
     * Allow another action to take over an ongoing interaction when pointers
     * are added or removed. For example with `takeover: 'gesture'` on a
     * draggable, pressing a second finger while dragging switches the
     * interaction to a gesture without a jump, and with `takeover: 'drag'` on
     * a gesturable, lifting one of two fingers lets the remaining finger
     * continue dragging.
     *
     * The same interaction is kept and a `'transition'` event with the
     * previous action, the new action and the active pointers is fired
     * instead of an end/start event pair. `takeover: true` enables the
     * automatic strategy - drag/resize switch to gesture when a second
     * pointer is added and gestures switch to drag when only one pointer
     * remains. `takeover: false` (the default) keeps the previous behaviour.
     */
    takeover?: TakeoverOption
  }
}

export type TakeoverOption = boolean | ActionName | ActionName[]

// the number of pointers an action needs to be performed
function requiredPointers(actionName: ActionName) {
  return actionName === 'gesture' ? 2 : 1
}

function takeoverTargets(
  option: TakeoverOption | undefined,
  currentAction: ActionName,
  change: 'added' | 'removed',
): ActionName[] {
  if (!option) {
    return []
  }

  if (option === true) {
    // the automatic strategy switches between single pointer actions and
    // gestures as pointers are added and removed
    if (change === 'added') {
      return currentAction === 'gesture' ? [] : (['gesture'] as ActionName[])
    }

    return currentAction === 'gesture' ? (['drag'] as ActionName[]) : []
  }

  const targets = (is.array(option) ? option : [option]).filter(
    (name) => !!name && name !== currentAction,
  ) as ActionName[]

  return targets
}

// a new pointer that goes down on the element of an interacting interaction
// joins that interaction if the current action may be taken over - otherwise
// the new pointer would start a separate interaction and the takeover could
// never happen
function findTakeoverInteraction(arg: SignalArgs['interactions:find'], scope: Scope) {
  const { searchDetails } = arg

  if (arg.interaction && arg.interaction.interacting()) return
  // only touch interactions can hold multiple pointers
  if (searchDetails.pointerType !== 'touch') return
  if (!/down|start/i.test(searchDetails.eventType)) return

  for (const interaction of scope.interactions.list) {
    if (
      !interaction.interacting() ||
      interaction.simulation ||
      interaction.pointerType !== searchDetails.pointerType
    ) {
      continue
    }

    const { interactable, element } = interaction
    const currentAction = (interaction as Interaction<ActionName>).prepared.name

    if (
      !interactable ||
      !element ||
      !currentAction ||
      !nodeContains(element, searchDetails.eventTarget as Node)
    ) {
      continue
    }

    const targets = takeoverTargets(interactable.options[currentAction].takeover, currentAction, 'added')

    if (targets.length) {
      arg.interaction = interaction
      return
    }
  }
}

function canTakeover(
  interaction: Interaction,
  interactable: Interactable,
  element: Element,
  actionName: ActionName,
  scope: Scope,
) {
  const actionOptions = interactable.options[actionName]

  if (!actionOptions || !actionOptions.enabled || interaction.pointers.length < requiredPointers(actionName)) {
    return false
  }

  // the transitioning interaction shouldn't count against the interactions
  // limit itself
  const interacting = interaction._interacting
  interaction._interacting = false

  const withinLimit = autoStart.withinInteractionLimit(interactable, element, { name: actionName }, scope)

  interaction._interacting = interacting

  return withinLimit
}

// switch to a compatible action when a pointer is added mid-interaction,
// e.g. drag -> gesture when a second finger is pressed
function takeoverOnDown({ interaction }: SignalArgs['interactions:down'], scope: Scope) {
  if (!interaction.interacting() || interaction.simulation) return

  const { interactable, element } = interaction
  const currentAction = (interaction as Interaction<ActionName>).prepared.name

  if (!interactable || !currentAction) return

  const targets = takeoverTargets(interactable.options[currentAction].takeover, currentAction, 'added')

  for (const actionName of targets) {
    if (!canTakeover(interaction, interactable, element, actionName, scope)) continue

    interaction.transition({ name: actionName }, interactable, element)
    break
  }
}

// switch to a compatible action with the remaining pointers instead of
// ending the interaction, e.g. gesture -> drag when one of two fingers is
// lifted
function takeoverOnUp(
  { interaction, pointer, event, eventTarget }: SignalArgs['interactions:up'],
  scope: Scope,
): boolean | null {
  const { interactable, element } = interaction
  const currentAction = (interaction as Interaction<ActionName>).prepared.name

  if (
    !interaction.interacting() ||
    interaction.simulation ||
    !interactable ||
    !currentAction ||
    // the pointer being lifted is still in interaction.pointers and the
    // current action can continue with the remaining pointers
    interaction.pointers.length - 1 >= requiredPointers(currentAction)
  ) {
    return null
  }

  const targets = takeoverTargets(interactable.options[currentAction].takeover, currentAction, 'removed')

  for (const actionName of targets) {
    if (interaction.pointers.length - 1 < requiredPointers(actionName)) continue
    if (!canTakeover(interaction, interactable, element, actionName, scope)) continue

    // remove the lifted pointer now so that the new action's coordinate base
    // is computed from the remaining pointers only - pointerUp's own
    // removePointer call will then be a no-op
    interaction.removePointer(pointer, event)
    interaction.pointerIsDown = interaction.pointers.length > 0

    pointerUtils.setCoords(
      interaction.coords.cur,
      interaction.pointers.map((pointerInfo) => pointerInfo.pointer),
      interaction._now(),
    )

    interaction._updateLatestPointer(pointer, event, eventTarget)
    interaction.transition({ name: actionName }, interactable, element)

    // skip interaction.end() in pointerUp - the interaction either continues
    // with the new action or was stopped cleanly by a transition listener
    return false
  }

  return null
}

function install(scope: Scope) {
  const { defaults } = scope

  // keep the previous behaviour unless a takeover strategy is configured
  defaults.perAction.takeover = false

  // allow interactable.on('transition', listener)
  scope.actions.phaselessTypes.transition = true
}

const takeover: Plugin = {
  id: 'auto-start/takeover',
  install,
  listeners: {
    'interactions:find': findTakeoverInteraction,
    'interactions:down': takeoverOnDown,
    'interactions:up': takeoverOnUp,
  },
  requiredPointers,
  takeoverTargets,
}

export default takeover
