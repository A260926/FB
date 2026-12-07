// Demo page wiring. This file only configures the original install/uninstall
// API (plus the exported SequenceTracker for the on-page key hint); it does
// not implement any routing itself — all root/scope attribution lives in src.
const {install, SequenceTracker} = appRequire('/src/index.ts')

const demo = document.getElementById('demo')
const out = document.getElementById('actions')
const hintEl = document.getElementById('hint')
const globalButton = document.getElementById('global-j-demo')
const moveButton = document.getElementById('move-editor-demo')

function log(message) {
  out.textContent += message + '\n'
  out.scrollTop = out.scrollHeight
}

function rootLabel(root) {
  if (root === document) return 'Document'
  const host = root.host
  if (host) return 'ShadowRoot#' + (host.id || host.className || 'host')
  return 'ShadowRoot'
}

// ---- Page key hint: call the exported SequenceTracker directly from a
// keydown listener. The tracker applies the same input/root attribution as the
// hotkey engine: switching input or root keeps only the new key, with no
// private context or manual reset from the caller.
const hintTracker = new SequenceTracker({onReset: () => renderHint()})
function renderHint() {
  const path = hintTracker.path
  if (path.length === 0) {
    hintEl.textContent = '按键提示：等待按键（在 editor / contenteditable / 页面空白处按键）…'
    return
  }
  const owner = hintTracker.owner
  const where = owner && owner.kind === 'input'
    ? '输入归属 ' + (owner.node.id ? '#' + owner.node.id : '未命名编辑宿主') + ' @ ' + rootLabel(owner.root)
    : '全局非输入区域'
  hintEl.textContent = '按键提示 sequence="' + hintTracker.sequence + '"  path=[' + path.join(', ') + ']  ' + where
}
document.addEventListener('keydown', event => {
  hintTracker.registerKeypress(event)
  renderHint()
})
renderHint()

// ---- Global unscoped action (non-input area, last-registered wins) --------
globalButton.addEventListener('click', () => log('[click] 全局 Control+J 按钮（Document，无 scope）'))
globalButton.addEventListener('hotkey-fire', event => log('[hotkey-fire] global-j path=' + event.detail.path.join(' ')))
install(globalButton, 'Control+j')

// ---- A component contract: one id="editor" textarea plus two scoped buttons.
// `root` is the physical tree the component lives in (Document or an open
// ShadowRoot); both the input and its buttons are appended to that same root.
function createComponent(label, root, options = {}) {
  const box = document.createElement('section')
  box.className = 'comp'
  box.innerHTML =
    '<h2>' + label + '</h2>' +
    '<textarea id="editor" rows="2" placeholder="' + label + '：id="editor"，在此输入"></textarea>' +
    '<div class="row">' +
      '<button type="button" data-hotkey-scope="editor">局部 Control+K</button>' +
      '<button type="button" data-hotkey-scope="editor">序列 g i</button>' +
    '</div>' +
    (options.nested ? '<div class="nested-host"></div>' : '<slot></slot>')
  root.append(box)

  const editor = box.querySelector('textarea#editor')
  const [kButton, giButton] = box.querySelectorAll('button')

  editor.addEventListener('focus', () => log('[focus] ' + label + ' 的 editor 获得焦点 @ ' + rootLabel(root)))
  editor.addEventListener('blur', () => log('[blur] ' + label + ' 的 editor 失去焦点'))

  const bindings = [
    {button: kButton, hotkey: 'Control+k', name: 'Control+K'},
    {button: giButton, hotkey: 'g i', name: 'g i'}
  ]
  for (const binding of bindings) {
    binding.button.addEventListener('click', () =>
      log('[click] ' + label + ' → ' + binding.name + ' 按钮 @ ' + rootLabel(root)))
    binding.button.addEventListener('hotkey-fire', event =>
      log('[hotkey-fire] ' + label + ' ' + binding.name + ' path=' + event.detail.path.join(' ') +
        ' 按钮树根=' + rootLabel(binding.button.getRootNode())))
    install(binding.button, binding.hotkey)
  }

  return {box, editor, kButton, giButton, root}
}

// Document-level component (textarea and buttons all belong to Document).
const docComponent = createComponent('Document 组件', demo)

// Shadow A with a second, deeper open shadow root (multi-layer nesting).
const hostA = document.createElement('div')
hostA.id = 'shadow-a-host'
hostA.className = 'shadow-host'
demo.append(hostA)
const rootA = hostA.attachShadow({mode: 'open'})
const componentA = createComponent('Shadow A（外层根）', rootA, {nested: true})
const deepHost = componentA.box.querySelector('.nested-host')
const rootA2 = deepHost.attachShadow({mode: 'open'})
createComponent('Shadow A 内层（嵌套开放根）', rootA2)

// Shadow B with a slot; the light-DOM textarea is a child of the host and is
// projected into the slot, but its getRootNode() stays the Document.
const hostB = document.createElement('div')
hostB.id = 'shadow-b-host'
hostB.className = 'shadow-host'
demo.append(hostB)
const rootB = hostB.attachShadow({mode: 'open'})
const componentB = createComponent('Shadow B（带 slot）', rootB)

const lightEditor = document.createElement('textarea')
lightEditor.id = 'light-editor-demo'
lightEditor.rows = 2
lightEditor.placeholder = 'light DOM：作为 hostB 的子节点投影进 slot，根仍是 Document'
hostB.append(lightEditor)
lightEditor.addEventListener('focus', () => log('[focus] slotted light editor 获得焦点（getRootNode=Document）'))

// The scoped buttons for the slotted light input live in the Document tree.
const slotSection = document.createElement('section')
slotSection.className = 'comp'
slotSection.innerHTML =
  '<h2>Slot 的 light DOM 输入（Document 根）</h2>' +
  '<div class="row">' +
    '<button type="button" id="light-k-demo" data-hotkey-scope="light-editor-demo">Slot Control+K</button>' +
    '<button type="button" id="light-gi-demo" data-hotkey-scope="light-editor-demo">Slot g i</button>' +
  '</div>' +
  '<p class="note">输入框本身在 Shadow B 的 host 下（light DOM），按钮在 Document；两者 getRootNode() 都是 Document。</p>'
demo.append(slotSection)
const lightK = slotSection.querySelector('#light-k-demo')
const lightGi = slotSection.querySelector('#light-gi-demo')
for (const [button, hotkey, name] of [[lightK, 'Control+k', 'Control+K'], [lightGi, 'g i', 'g i']]) {
  button.addEventListener('click', () => log('[click] Slot light → ' + name + ' 按钮（Document）'))
  button.addEventListener('hotkey-fire', event =>
    log('[hotkey-fire] Slot light ' + name + ' path=' + event.detail.path.join(' ')))
  install(button, hotkey)
}

// ---- contenteditable: descendant spans protected, explicit false island --
const richSection = document.createElement('section')
richSection.className = 'comp'
richSection.innerHTML =
  '<h2>contenteditable 编辑宿主与不可编辑岛</h2>' +
  '<div id="rich-demo" class="rich" contenteditable="true">' +
    '这是 <b>contenteditable="true"</b> 宿主（id=rich-demo），在其中的 span 上按 Control+K 或 g i 也受输入保护。' +
    '<span id="island-demo" class="island" contenteditable="false">contenteditable=false 岛：这里是普通非输入区域，Control+J 与全局 g h 仍可用</span>' +
  '</div>' +
  '<div class="row">' +
    '<button type="button" id="rich-k-demo" data-hotkey-scope="rich-demo">Rich Control+K</button>' +
    '<button type="button" id="rich-gi-demo" data-hotkey-scope="rich-demo">Rich g i</button>' +
  '</div>'
demo.append(richSection)
const richK = richSection.querySelector('#rich-k-demo')
const richGi = richSection.querySelector('#rich-gi-demo')
for (const [button, hotkey, name] of [[richK, 'Control+k', 'Control+K'], [richGi, 'g i', 'g i']]) {
  button.addEventListener('click', () => log('[click] contenteditable → ' + name + '（scope=rich-demo）'))
  button.addEventListener('hotkey-fire', event =>
    log('[hotkey-fire] contenteditable ' + name + ' path=' + event.detail.path.join(' ')))
  install(button, hotkey)
}

// A global g h sequence lets visitors verify the shared non-input sequence,
// including keys pressed on the contenteditable=false island.
const globalSeq = document.createElement('button')
globalSeq.type = 'button'
globalSeq.id = 'global-gh-demo'
globalSeq.textContent = '全局序列 g h（非输入区域共用）'
globalSeq.addEventListener('click', () => log('[click] 全局 g h 序列按钮'))
globalSeq.addEventListener('hotkey-fire', event => log('[hotkey-fire] global g h path=' + event.detail.path.join(' ')))
demo.prepend(globalSeq)
install(globalSeq, 'g h')

// ---- Cross-root movement observation --------------------------------------
moveButton.addEventListener('click', () => {
  componentB.box.append(componentA.editor)
  log('[move] Shadow A 外层 editor 节点被移动到 Shadow B 根（getRootNode 由 ShadowRoot#shadow-a-host 变为 ShadowRoot#shadow-b-host）。' +
    '若移动前已输入 g，旧前缀会被丢弃；在新根里重新输入 g i 应触发 Shadow B 的 g i 按钮。')
})

log('演示页已就绪：Document / Shadow A / Shadow A 内层 / Shadow B+slot / contenteditable 均已安装。')
