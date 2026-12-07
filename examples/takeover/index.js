/* eslint-disable import/no-absolute-path */
import interact from '@interactjs/interactjs'

const box = document.getElementById('box')
const logElement = document.getElementById('log')
const actionNameElement = document.getElementById('action-name')
const pointerCountElement = document.getElementById('pointer-count')

const position = {
  x: 0,
  y: 0,
  angle: 0,
  scale: 1,
}

function applyTransform() {
  box.style.transform = `translate(${position.x}px, ${position.y}px) rotate(${position.angle}deg) scale(${position.scale})`
}

function log(text) {
  logElement.textContent = `${text}\n${logElement.textContent}`
}

function describe(event) {
  return `${event.type} @ (${Math.round(event.pageX)}, ${Math.round(event.pageY)})`
}

function updateStatus() {
  const interaction = interact.debug().interactions.list.find((i) => i.interacting())

  actionNameElement.textContent = interaction ? interaction.currentAction() : 'none'
  pointerCountElement.textContent = interaction ? String(interaction.pointers.length) : '0'
}

const target = interact('#box')

function actionOptions() {
  const takeover = document.getElementById('takeover-toggle').checked
  const inertia = document.getElementById('inertia-toggle').checked
  const snap = document.getElementById('snap-toggle').checked

  return {
    // the configurable takeover strategy: let a second finger take a drag
    // over into a gesture and a lifted finger hand a gesture back to a drag
    takeover,
    inertia,
    modifiers: snap
      ? [
          interact.modifiers.snap({
            targets: [interact.snappers.grid({ x: 25, y: 25 })],
          }),
        ]
      : [],
  }
}

function applyOptions() {
  const options = actionOptions()

  target.draggable(options).gesturable(options)
}

target
  .draggable({
    listeners: {
      move(event) {
        position.x += event.dx
        position.y += event.dy
        applyTransform()
      },
    },
  })
  .gesturable({
    listeners: {
      move(event) {
        position.x += event.dx
        position.y += event.dy
        position.angle += event.da
        position.scale *= 1 + event.ds
        applyTransform()
      },
    },
  })
  .on('dragstart dragmove dragend gesturestart gesturemove gestureend', (event) => {
    log(describe(event))
    updateStatus()
  })
  // the dedicated transition event tells you the previous action, the new
  // action and the pointers that are active for the new action
  .on('transition', (event) => {
    log(
      `transition: ${event.prevAction} -> ${event.action} ` +
        `(${event.pointers.length} pointer${event.pointers.length === 1 ? '' : 's'})`,
    )

    box.classList.remove('takeover-flash')
    // restart the flash animation
    box.getBoundingClientRect()
    box.classList.add('takeover-flash')

    updateStatus()
  })

for (const id of ['takeover-toggle', 'inertia-toggle', 'snap-toggle']) {
  document.getElementById(id).addEventListener('change', applyOptions)
}

applyOptions()
applyTransform()
