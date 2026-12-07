import test from 'node:test'
import assert from 'node:assert/strict'
import {
  h,
  ref,
  KeepAlive,
  Fragment,
  Suspense,
  nextTick,
  provide,
  inject,
  getCurrentInstance,
  onMounted,
  onUnmounted,
  onActivated,
  onDeactivated,
} from '../packages/runtime-core/src/index.ts'
import {
  render,
  nodeOps,
  serializeInner,
} from '../packages/runtime-test/src/index.ts'

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

const flush = async (times = 6) => {
  for (let i = 0; i < times; i++) await nextTick()
}

function deferred() {
  let resolve
  const promise = new Promise(r => (resolve = r))
  return { promise, resolve }
}

function elementText(node) {
  if (!node) return ''
  if (node.type === 'text') return node.text || ''
  if (node.type === 'comment') return ''
  return (node.children || []).map(elementText).join('')
}

function walkElements(node, cb) {
  if (!node || node.type !== 'element') return
  cb(node)
  for (const child of node.children || []) walkElements(child, cb)
}

function findElement(root, tag, text) {
  let found = null
  walkElements(root, el => {
    if (found) return
    if (el.tag === tag && (text === undefined || elementText(el).includes(text))) {
      found = el
    }
  })
  return found
}

function findAllElements(root, tag) {
  const out = []
  walkElements(root, el => {
    if (el.tag === tag) out.push(el)
  })
  return out
}

function belongsToRoot(node, root) {
  let cur = node
  while (cur) {
    if (cur === root) return true
    cur = cur.parentNode
  }
  return false
}

function countEvents(events, prefix) {
  return events.filter(e => e.startsWith(prefix)).length
}

// A stable two-root panel pair used by the identity / state test. The component
// definitions are created once so re-renders reuse the same component types;
// the tab is a prop, exactly like a real toolbar + editor workspace panel.
function createWorkspaceComponents(events, instances) {
  const localState = {
    A: { toolbar: ref('tool-A-1'), editor: ref('doc-A-1') },
    B: { toolbar: ref('tool-B-1'), editor: ref('doc-B-1') },
  }

  const Toolbar = {
    name: 'WorkspaceToolbar',
    props: { tab: String },
    setup(props) {
      const instance = getCurrentInstance()
      instances[`${props.tab}:toolbar`] = instance
      const workspace = inject('workspace')
      const state = localState[props.tab].toolbar
      onMounted(() => events.push(`mount:${props.tab}:toolbar`))
      onUnmounted(() => events.push(`unmount:${props.tab}:toolbar`))
      onActivated(() => events.push(`active:${props.tab}:toolbar`))
      onDeactivated(() => events.push(`inactive:${props.tab}:toolbar`))
      return () =>
        h(
          'toolbar',
          { 'data-role': 'toolbar', 'data-tab': props.tab },
          `${state.value}:${workspace}`,
        )
    },
  }

  const Editor = {
    name: 'WorkspaceEditor',
    props: { tab: String },
    setup(props) {
      const instance = getCurrentInstance()
      instances[`${props.tab}:editor`] = instance
      const state = localState[props.tab].editor
      onMounted(() => events.push(`mount:${props.tab}:editor`))
      onUnmounted(() => events.push(`unmount:${props.tab}:editor`))
      onActivated(() => events.push(`active:${props.tab}:editor`))
      onDeactivated(() => events.push(`inactive:${props.tab}:editor`))
      return () =>
        h(
          'editor',
          {
            'data-role': 'editor',
            'data-tab': props.tab,
          },
          state.value,
        )
    },
  }

  return { Toolbar, Editor, localState }
}

// ---------------------------------------------------------------------------
// 1. Two root components: instance / node identity, local state, parent,
//    provide/inject and ref relationships all survive A <-> B switching.
// ---------------------------------------------------------------------------

test('cacheFragments keeps both root components instances, host nodes and local state', async () => {
  const events = []
  const instances = {}
  const editorRefs = { A: ref(null), B: ref(null) }
  const { Toolbar, Editor, localState } = createWorkspaceComponents(
    events,
    instances,
  )

  const selected = ref('A')
  const root = nodeOps.createElement('root')

  const App = {
    name: 'App',
    setup() {
      provide('workspace', 'WORKSPACE-X')
      return () =>
        h(
          KeepAlive,
          { cacheFragments: true, max: 5 },
          {
            default: () =>
              h(Fragment, { key: selected.value }, [
                h(Toolbar, { tab: selected.value }),
                h(Editor, {
                  tab: selected.value,
                  ref: editorRefs[selected.value],
                }),
              ]),
          },
        )
    },
  }

  render(h(App), root)
  await flush()

  // initial A panel rendered with both roots and injected provide
  assert.match(serializeInner(root), /<toolbar[^>]*>tool-A-1:WORKSPACE-X<\/toolbar>/)
  assert.match(serializeInner(root), /<editor[^>]*>doc-A-1<\/editor>/)

  const aToolbarEl = findElement(root, 'toolbar', 'tool-A-1')
  const aEditorEl = findElement(root, 'editor', 'doc-A-1')
  assert.ok(aToolbarEl, 'A toolbar host node exists')
  assert.ok(aEditorEl, 'A editor host node exists')

  const aToolbarInstance = instances['A:toolbar']
  const aEditorInstance = instances['A:editor']
  assert.ok(aToolbarInstance && aEditorInstance)

  // no wrapper component was inserted: the two roots keep KeepAlive as parent,
  // so provide/inject and the instance parent chain are unchanged
  assert.equal(aToolbarInstance.parent.type.__isKeepAlive, true)
  assert.equal(aEditorInstance.parent.type.__isKeepAlive, true)

  // template ref on the editor points at the same component public instance
  await flush(2)
  assert.equal(editorRefs.A.value, aEditorInstance.proxy)

  // local edit state mutates and re-renders inside the cached A instance
  localState.A.toolbar.value = 'tool-A-edited-17'
  localState.A.editor.value = 'doc-A-edited-99'
  await flush()
  assert.match(serializeInner(root), /tool-A-edited-17:WORKSPACE-X/)
  assert.match(serializeInner(root), /doc-A-edited-99/)

  // switch to B
  selected.value = 'B'
  await flush()
  assert.match(serializeInner(root), /tool-B-1:WORKSPACE-X/)
  assert.match(serializeInner(root), /doc-B-1/)
  assert.doesNotMatch(serializeInner(root), /tool-A-edited/)

  // A's whole range is parked outside the live root, and both root host nodes
  // live in the same storage container (the fragment range moved as a unit)
  assert.equal(belongsToRoot(aToolbarEl, root), false)
  assert.equal(belongsToRoot(aEditorEl, root), false)
  assert.equal(aToolbarEl.parentNode, aEditorEl.parentNode)
  assert.notEqual(aToolbarEl.parentNode, root)

  const bToolbarEl = findElement(root, 'toolbar', 'tool-B-1')
  const bEditorEl = findElement(root, 'editor', 'doc-B-1')
  const bToolbarInstance = instances['B:toolbar']
  const bEditorInstance = instances['B:editor']
  assert.ok(bToolbarEl && bEditorEl)
  assert.equal(editorRefs.B.value, bEditorInstance.proxy)

  // switch back to A: same instances AND same original host nodes, state kept
  selected.value = 'A'
  await flush()

  assert.match(serializeInner(root), /tool-A-edited-17:WORKSPACE-X/)
  assert.match(serializeInner(root), /doc-A-edited-99/)
  assert.equal(findElement(root, 'toolbar', 'tool-A-edited-17'), aToolbarEl)
  assert.equal(findElement(root, 'editor', 'doc-A-edited-99'), aEditorEl)
  assert.equal(instances['A:toolbar'], aToolbarInstance)
  assert.equal(instances['A:editor'], aEditorInstance)
  assert.equal(aToolbarInstance.vnode.el, aToolbarEl)
  assert.equal(aEditorInstance.vnode.el, aEditorEl)
  assert.equal(editorRefs.A.value, aEditorInstance.proxy)

  // B is now parked and its nodes are not in the displayed tree
  assert.equal(belongsToRoot(bToolbarEl, root), false)
  assert.equal(belongsToRoot(bEditorEl, root), false)
  assert.doesNotMatch(serializeInner(root), /tool-B-1/)

  // keep-alive lifecycle counts: first appearance + one restore => activated x2;
  // one switch away => deactivated x1; nothing unmounted yet
  for (const role of ['toolbar', 'editor']) {
    assert.equal(countEvents(events, `active:A:${role}`), 2, `active A:${role}`)
    assert.equal(countEvents(events, `inactive:A:${role}`), 1, `inactive A:${role}`)
    assert.equal(countEvents(events, `mount:A:${role}`), 1, `mount A:${role}`)
    assert.equal(countEvents(events, `unmount:A:${role}`), 0, `unmount A:${role}`)
    assert.equal(countEvents(events, `active:B:${role}`), 1, `active B:${role}`)
    assert.equal(countEvents(events, `inactive:B:${role}`), 1, `inactive B:${role}`)
  }

  // tear down the KeepAlive: active A gets a final deactivation then real
  // unmount; parked B is unmounted directly. Every member unmounts exactly once.
  render(null, root)
  await flush(5)

  for (const tab of ['A', 'B']) {
    for (const role of ['toolbar', 'editor']) {
      assert.equal(
        countEvents(events, `unmount:${tab}:${role}`),
        1,
        `unmount ${tab}:${role} exactly once`,
      )
    }
  }
  assert.equal(countEvents(events, 'inactive:A:toolbar'), 2)
  assert.equal(countEvents(events, 'inactive:A:editor'), 2)
  assert.equal(root.children.length, 0)

  console.log(
    'FRAGMENT_PANEL_IDENTITY instances=preserved nodes=preserved state=preserved inject/ref=ok cleanup=once',
  )
})

// ---------------------------------------------------------------------------
// 2. Keyed reorder inside the group, empty range, readd, and switch cycle.
//    Reorder / group-internal removal must not be reported as deactivation.
// ---------------------------------------------------------------------------

test('cached Fragment handles keyed reorder, empty content and re-added members across switches', async () => {
  const events = []
  const itemInstances = {}

  const Widget = {
    name: 'GroupWidget',
    props: { id: String },
    setup(props) {
      itemInstances[props.id] = getCurrentInstance()
      onMounted(() => events.push(`mount:${props.id}`))
      onUnmounted(() => events.push(`unmount:${props.id}`))
      onActivated(() => events.push(`active:${props.id}`))
      onDeactivated(() => events.push(`inactive:${props.id}`))
      return () => h('widget', { 'data-id': props.id }, props.id)
    },
  }

  const BPanel = {
    name: 'EmptyTestB',
    setup() {
      onActivated(() => events.push('active:B'))
      onDeactivated(() => events.push('inactive:B'))
      onUnmounted(() => events.push('unmount:B'))
      return () => h('b-only', 'B-PANEL')
    },
  }

  // member spec list: { id, kind: 'w' component | 'n' native node }
  const members = ref([
    { id: 'w1', kind: 'w' },
    { id: 'n1', kind: 'n' },
    { id: 'w2', kind: 'w' },
  ])
  const tab = ref('A')
  const root = nodeOps.createElement('root')

  const renderMember = spec =>
    spec.kind === 'w'
      ? h(Widget, { key: spec.id, id: spec.id })
      : h('native-node', { key: spec.id, 'data-id': spec.id }, spec.id)

  const App = {
    setup: () => () =>
      h(
        KeepAlive,
        { cacheFragments: true },
        {
          default: () =>
            tab.value === 'A'
              ? h(Fragment, { key: 'A' }, members.value.map(renderMember))
              : h(Fragment, { key: 'B' }, [h(BPanel)]),
        },
      ),
  }

  render(h(App), root)
  await flush()

  assert.equal(
    serializeInner(root).replace(/<!---->/g, ''),
    '<widget data-id="w1">w1</widget><native-node data-id="n1">n1</native-node><widget data-id="w2">w2</widget>',
  )

  const w1El = findElement(root, 'widget', 'w1')
  const w2El = findElement(root, 'widget', 'w2')
  const n1El = findElement(root, 'native-node', 'n1')
  const w1Inst = itemInstances.w1
  const w2Inst = itemInstances.w2
  assert.ok(w1El && w2El && n1El)

  // reorder the whole group with keyed patch
  members.value = [
    { id: 'w2', kind: 'w' },
    { id: 'n1', kind: 'n' },
    { id: 'w1', kind: 'w' },
  ]
  await flush()

  assert.equal(
    serializeInner(root),
    '<widget data-id="w2">w2</widget><native-node data-id="n1">n1</native-node><widget data-id="w1">w1</widget>',
  )
  // node and component identities survive the reorder
  assert.equal(findElement(root, 'widget', 'w1'), w1El)
  assert.equal(findElement(root, 'widget', 'w2'), w2El)
  assert.equal(findElement(root, 'native-node', 'n1'), n1El)
  assert.equal(itemInstances.w1, w1Inst)
  assert.equal(itemInstances.w2, w2Inst)
  // ordinary reorder must not trigger deactivated hooks
  assert.equal(events.filter(e => e.startsWith('inactive:')).length, 0)

  // collapse the active group to an empty Fragment (only the two range anchors)
  members.value = []
  await flush()
  assert.equal(serializeInner(root), '')
  assert.equal(root.children.length, 2) // start + end anchor text nodes
  // removed component members are unmounted normally, never deactivated
  assert.equal(countEvents(events, 'unmount:w1'), 1)
  assert.equal(countEvents(events, 'unmount:w2'), 1)
  assert.equal(countEvents(events, 'inactive:w1'), 0)
  assert.equal(countEvents(events, 'inactive:w2'), 0)

  // add brand-new members to the still-active empty group
  members.value = [{ id: 'new1', kind: 'w' }]
  await flush()
  assert.match(serializeInner(root), /<widget data-id="new1">new1<\/widget>/)
  const new1El = findElement(root, 'widget', 'new1')
  const new1Inst = itemInstances.new1
  assert.ok(new1El && new1Inst)
  // a member added after first activation follows the upstream convention:
  // it mounts normally and its activated hook fires on the next group restore
  assert.equal(countEvents(events, 'active:new1'), 0)

  // switch away and back: the repopulated group must cache and restore
  tab.value = 'B'
  await flush()
  assert.equal(serializeInner(root), '<b-only>B-PANEL</b-only>')
  assert.equal(belongsToRoot(new1El, root), false)
  assert.equal(countEvents(events, 'inactive:new1'), 1)

  tab.value = 'A'
  await flush()
  assert.match(serializeInner(root), /<widget data-id="new1">new1<\/widget>/)
  assert.equal(findElement(root, 'widget', 'new1'), new1El)
  assert.equal(itemInstances.new1, new1Inst)
  assert.equal(countEvents(events, 'active:new1'), 1)

  // empty the restored group again, then switch and restore the empty range
  members.value = []
  await flush()
  assert.equal(serializeInner(root), '')
  tab.value = 'B'
  await flush()
  tab.value = 'A'
  await flush()
  assert.equal(serializeInner(root), '')
  assert.equal(root.children.length, 2)

  // add a member to the restored empty group and tear down cleanly
  members.value = [{ id: 'final1', kind: 'w' }]
  await flush()
  assert.match(serializeInner(root), /final1/)
  render(null, root)
  await flush(5)
  assert.equal(countEvents(events, 'unmount:new1'), 1)
  assert.equal(countEvents(events, 'unmount:final1'), 1)
  assert.equal(root.children.length, 0)

  console.log(
    'FRAGMENT_GROUP_PATCH reorder_identity=ok empty=ok readd_switch_restore=ok no_fake_deactivate=ok',
  )
})

// ---------------------------------------------------------------------------
// 3. max: one Fragment counts as one LRU item, shared with component entries;
//    same raw key for a component and a Fragment is two distinct entries.
// ---------------------------------------------------------------------------

test('max shares one LRU between Fragment panels and component children', async () => {
  const events = []
  const Leaf = {
    name: 'LruLeaf',
    props: { id: String },
    setup(props) {
      onMounted(() => events.push(`mount:${props.id}`))
      onUnmounted(() => events.push(`unmount:${props.id}`))
      onActivated(() => events.push(`active:${props.id}`))
      onDeactivated(() => events.push(`inactive:${props.id}`))
      return () => h('leaf', { 'data-id': props.id }, props.id)
    },
  }

  const scene = ref('F1')
  const root = nodeOps.createElement('root')
  const App = {
    setup: () => () =>
      h(KeepAlive, { cacheFragments: true, max: 2 }, {
        default: () => {
          const s = scene.value
          if (s === 'C1' || s === 'D1') {
            return h(Leaf, { key: s, id: s })
          }
          return h(Fragment, { key: s }, [h(Leaf, { key: 'member', id: s })])
        },
      }),
  }

  render(h(App), root)
  await flush()

  // F1 (Fragment), then C1 (component): cache size 2
  scene.value = 'C1'
  await flush()
  assert.equal(countEvents(events, 'inactive:F1'), 1)

  // G1 (Fragment) exceeds max: oldest entry F1 is evicted and really unmounted
  scene.value = 'G1'
  await flush()
  assert.equal(countEvents(events, 'unmount:F1'), 1)
  assert.match(serializeInner(root), /data-id="G1"/)

  // C1 is a cache hit: reused, made freshest
  scene.value = 'C1'
  await flush()
  assert.equal(countEvents(events, 'mount:C1'), 1)
  assert.equal(countEvents(events, 'active:C1'), 2)
  assert.match(serializeInner(root), /data-id="C1">C1/)

  // D1 (component) exceeds max again: oldest is now G1 (Fragment), evict it
  scene.value = 'D1'
  await flush()
  assert.equal(countEvents(events, 'unmount:G1'), 1)
  assert.equal(countEvents(events, 'unmount:C1'), 0)
  assert.match(serializeInner(root), /data-id="D1">D1/)

  // destroy: parked C1 unmounts; active D1 deactivates then unmounts
  render(null, root)
  await flush(5)
  assert.equal(countEvents(events, 'unmount:C1'), 1)
  assert.equal(countEvents(events, 'unmount:D1'), 1)
  assert.equal(countEvents(events, 'unmount:G1'), 1)
  assert.equal(countEvents(events, 'unmount:F1'), 1)

  console.log('FRAGMENT_MAX_LRU fragment_and_component_shared=ok evict_counts=ok')
})

test('same key on a component and a Fragment stays separate cache objects', async () => {
  const events = []
  const instances = {}
  const Leaf = {
    name: 'KeySepLeaf',
    props: { id: String },
    setup(props) {
      instances[props.id] = getCurrentInstance()
      onMounted(() => events.push(`mount:${props.id}`))
      onUnmounted(() => events.push(`unmount:${props.id}`))
      onActivated(() => events.push(`active:${props.id}`))
      onDeactivated(() => events.push(`inactive:${props.id}`))
      return () => h('leaf', { 'data-id': props.id }, props.id)
    },
  }

  const mode = ref('frag')
  const root = nodeOps.createElement('root')
  let keepAliveInstance = null
  const App = {
    setup() {
      return () =>
        h(KeepAlive, { cacheFragments: true, max: 5 }, {
          default: () => {
            if (mode.value === 'comp') {
              return h(Leaf, { key: 'tab', id: 'comp-tab' })
            }
            return h(Fragment, { key: 'tab' }, [
              h(Leaf, { key: 'member', id: 'frag-tab' }),
            ])
          },
        })
    },
  }

  render(h(App), root)
  await flush()

  const fragInst = instances['frag-tab']
  keepAliveInstance = fragInst.parent
  assert.equal(keepAliveInstance.type.__isKeepAlive, true)

  const cache = keepAliveInstance.__v_cache
  assert.ok(cache instanceof Map)

  const fragEl = findElement(root, 'leaf', 'frag-tab')
  assert.ok(fragEl)

  // switch to the component panel sharing raw key 'tab'
  mode.value = 'comp'
  await flush()
  const compInst = instances['comp-tab']
  assert.ok(compInst)
  const compEl = findElement(root, 'leaf', 'comp-tab')
  assert.ok(compEl)

  // the dev cache holds both namespaced entries under the same raw key:
  // a plain component vnode keyed by 'tab' and a branded Fragment wrapper key
  const rawKeyEntry = cache.get('tab')
  assert.ok(rawKeyEntry && rawKeyEntry.type === Leaf)
  let wrapperEntry = null
  cache.forEach((vnode, key) => {
    if (key && key.__keepAliveFragmentKey === true && key.key === 'tab') {
      wrapperEntry = vnode
    }
  })
  assert.ok(wrapperEntry && wrapperEntry.type === Fragment)
  assert.notEqual(rawKeyEntry, wrapperEntry)

  // they must never be reused as the same object
  assert.notEqual(fragInst, compInst)
  assert.notEqual(fragEl, compEl)
  assert.equal(belongsToRoot(fragEl, root), false)
  assert.equal(belongsToRoot(compEl, root), true)

  // back to the Fragment: its own instance/node return
  mode.value = 'frag'
  await flush()
  assert.equal(findElement(root, 'leaf', 'frag-tab'), fragEl)
  assert.equal(instances['frag-tab'], fragInst)
  assert.equal(belongsToRoot(compEl, root), false)

  // back to the component: its own instance/node return
  mode.value = 'comp'
  await flush()
  assert.equal(findElement(root, 'leaf', 'comp-tab'), compEl)
  assert.equal(instances['comp-tab'], compInst)

  // each kind mounted exactly once despite the shared key
  assert.equal(countEvents(events, 'mount:frag-tab'), 1)
  assert.equal(countEvents(events, 'mount:comp-tab'), 1)
  assert.equal(countEvents(events, 'active:frag-tab'), 2)
  assert.equal(countEvents(events, 'active:comp-tab'), 2)

  render(null, root)
  await flush(5)
  assert.equal(countEvents(events, 'unmount:frag-tab'), 1)
  assert.equal(countEvents(events, 'unmount:comp-tab'), 1)

  console.log('FRAGMENT_KEY_NAMESPACE same_raw_key_component_vs_fragment=distinct')
})

// ---------------------------------------------------------------------------
// 4. Opt-out and include/exclude: default keeps original Fragment passthrough;
//    with filters set Fragments are not cached while component filtering works.
// ---------------------------------------------------------------------------

test('cacheFragments off keeps Fragment uncached; include/exclude disables Fragment caching only', async () => {
  // --- 4a: cacheFragments absent -> keyed Fragment behaves as before (no cache)
  {
    const mounts = { A: 0 }
    const instancesA = []
    const PlainLeaf = {
      name: 'PlainLeaf',
      props: { id: String },
      setup(props) {
        if (props.id === 'A') instancesA.push(getCurrentInstance())
        onMounted(() => {
          if (props.id === 'A') mounts.A++
        })
        return () => h('plain-leaf', props.id)
      },
    }
    const tab = ref('A')
    const root = nodeOps.createElement('root')
    const App = {
      setup: () => () =>
        h(KeepAlive, { max: 5 }, {
          default: () =>
            h(Fragment, { key: tab.value }, [h(PlainLeaf, { key: 'leaf', id: tab.value })]),
        }),
    }
    render(h(App), root)
    await flush()
    const firstInstance = instancesA[0]

    tab.value = 'B'
    await flush()
    tab.value = 'A'
    await flush()

    assert.equal(mounts.A, 2, 'Fragment panel remounts without cacheFragments')
    assert.equal(instancesA.length, 2)
    assert.notEqual(instancesA[1], firstInstance)
    render(null, root)
    await flush(3)
  }

  // --- 4b: cacheFragments=true but include set -> Fragment bypasses cache;
  //         single-component include filtering still applies.
  {
    const events = []
    const FragLeaf = {
      name: 'FragLeaf',
      setup() {
        onMounted(() => events.push('mount:F'))
        onUnmounted(() => events.push('unmount:F'))
        onActivated(() => events.push('active:F'))
        onDeactivated(() => events.push('inactive:F'))
        return () => h('frag-leaf', 'FRAG')
      },
    }
    const CompIn = {
      name: 'CompIn',
      setup() {
        onMounted(() => events.push('mount:In'))
        onUnmounted(() => events.push('unmount:In'))
        onActivated(() => events.push('active:In'))
        onDeactivated(() => events.push('inactive:In'))
        return () => h('comp-in', 'IN')
      },
    }
    const CompOut = {
      name: 'CompOut',
      setup() {
        onMounted(() => events.push('mount:Out'))
        onUnmounted(() => events.push('unmount:Out'))
        onActivated(() => events.push('active:Out'))
        onDeactivated(() => events.push('inactive:Out'))
        return () => h('comp-out', 'OUT')
      },
    }

    const scene = ref('frag')
    const root = nodeOps.createElement('root')
    const App = {
      setup: () => () =>
        h(
          KeepAlive,
          { cacheFragments: true, include: 'CompIn' },
          {
            default: () => {
              if (scene.value === 'frag') {
                return h(Fragment, { key: 'frag' }, [h(FragLeaf, { key: 'f' })])
              }
              if (scene.value === 'in') return h(CompIn, { key: 'in' })
              return h(CompOut, { key: 'out' })
            },
          },
        ),
    }

    render(h(App), root)
    await flush()

    // leave the Fragment: with include set it is not cached -> real unmount
    scene.value = 'in'
    await flush()
    assert.equal(countEvents(events, 'unmount:F'), 1)
    assert.equal(countEvents(events, 'inactive:F'), 0)
    assert.equal(countEvents(events, 'mount:In'), 1)

    // CompOut does not match include -> not cached
    scene.value = 'out'
    await flush()
    assert.equal(countEvents(events, 'unmount:In'), 0, 'CompIn is cached by include')
    assert.equal(countEvents(events, 'inactive:In'), 1)
    assert.equal(countEvents(events, 'mount:Out'), 1)

    scene.value = 'in'
    await flush()
    assert.equal(countEvents(events, 'unmount:Out'), 1, 'CompOut was really unmounted')
    assert.equal(countEvents(events, 'mount:In'), 1, 'CompIn reused, no remount')
    assert.equal(countEvents(events, 'active:In'), 2)

    // return to the Fragment: it remounts fresh (Fragment filtering unsupported v1)
    scene.value = 'frag'
    await flush()
    assert.equal(countEvents(events, 'mount:F'), 2)
    assert.equal(countEvents(events, 'unmount:F'), 1)

    render(null, root)
    await flush(5)
    assert.equal(countEvents(events, 'unmount:In'), 1)

    console.log('FRAGMENT_FILTER_FALLBACK default_uncached=ok include_exclude_fragment_bypass=ok component_filter=ok')
  }
})

// ---------------------------------------------------------------------------
// 5. Async setup member inside a panel Suspense.
//    5a: switch away before the promise resolves -> late content must reveal
//        inside the parked Fragment storage, not the live tab; restore works.
// ---------------------------------------------------------------------------

test('pending Suspense member resolves into the parked Fragment storage and activates on return', async () => {
  const events = []
  const dA = deferred()
  let asyncInstance = null

  const AsyncDoc = {
    name: 'AsyncDoc',
    setup() {
      asyncInstance = getCurrentInstance()
      onMounted(() => events.push('mount:AsyncA'))
      onUnmounted(() => events.push('unmount:AsyncA'))
      onActivated(() => events.push('active:AsyncA'))
      onDeactivated(() => events.push('inactive:AsyncA'))
      return dA.promise.then(() => () => h('async-doc', 'ASYNC_A_DONE'))
    },
  }
  const ToolbarA = {
    name: 'AsyncToolbarA',
    setup() {
      onActivated(() => events.push('active:ToolbarA'))
      onDeactivated(() => events.push('inactive:ToolbarA'))
      onUnmounted(() => events.push('unmount:ToolbarA'))
      return () => h('toolbar-a', 'TOOLBAR_A')
    },
  }
  const BPanel = {
    name: 'AsyncTestB',
    setup() {
      onActivated(() => events.push('active:B'))
      onDeactivated(() => events.push('inactive:B'))
      onUnmounted(() => events.push('unmount:B'))
      return () => h('panel-b', 'B_CONTENT')
    },
  }

  const selected = ref('A')
  const root = nodeOps.createElement('root')
  const App = {
    setup: () => () =>
      h(
        KeepAlive,
        { cacheFragments: true, max: 5 },
        {
          default: () =>
            selected.value === 'A'
              ? h(Fragment, { key: 'A' }, [
                  h(ToolbarA),
                  h(
                    Suspense,
                    null,
                    {
                      default: () => h(AsyncDoc),
                      fallback: () => h('fallback-a', 'LOADING_A'),
                    },
                  ),
                ])
              : h(Fragment, { key: 'B' }, [h(BPanel)]),
        },
      ),
  }

  render(h(App), root)
  await flush(8)
  assert.match(serializeInner(root), /<toolbar-a>TOOLBAR_A<\/toolbar-a>/)
  assert.match(serializeInner(root), /<fallback-a>LOADING_A<\/fallback-a>/)

  const toolbarEl = findElement(root, 'toolbar-a', 'TOOLBAR_A')
  const fallbackEl = findElement(root, 'fallback-a', 'LOADING_A')
  assert.ok(toolbarEl && fallbackEl)

  // switch away while the async member is still pending
  selected.value = 'B'
  await flush(8)
  assert.equal(serializeInner(root), '<panel-b>B_CONTENT</panel-b>')
  assert.equal(belongsToRoot(toolbarEl, root), false)
  assert.equal(belongsToRoot(fallbackEl, root), false)
  // deactivation reaches the pending async member too (its setup already ran
  // and registered hooks)
  assert.equal(countEvents(events, 'inactive:ToolbarA'), 1)
  assert.equal(countEvents(events, 'inactive:AsyncA'), 1)

  // release the promise while A is parked
  dA.resolve()
  await flush(12)

  // the live tab is untouched...
  assert.equal(serializeInner(root), '<panel-b>B_CONTENT</panel-b>')
  assert.doesNotMatch(serializeInner(root), /ASYNC_A_DONE/)
  // ...and the resolved content landed inside A's storage range
  const asyncEl = asyncInstance.vnode.el
  assert.ok(asyncEl && asyncEl.tag === 'async-doc')
  assert.equal(belongsToRoot(asyncEl, root), false)
  assert.equal(asyncEl.parentNode, toolbarEl.parentNode, 'late content joins the parked range container')
  assert.equal(asyncInstance.isUnmounted, false)
  assert.equal(asyncInstance.scope.active, true)

  // come back to A: the resolved panel is shown with the same toolbar node
  selected.value = 'A'
  await flush(12)
  assert.match(serializeInner(root), /<toolbar-a>TOOLBAR_A<\/toolbar-a>/)
  assert.match(serializeInner(root), /<async-doc>ASYNC_A_DONE<\/async-doc>/)
  assert.equal(findElement(root, 'toolbar-a', 'TOOLBAR_A'), toolbarEl)
  const restoredAsync = findElement(root, 'async-doc', 'ASYNC_A_DONE')
  assert.ok(restoredAsync, 'resolved async content is shown after restore')
  assert.equal(belongsToRoot(restoredAsync, root), true)
  assert.equal(countEvents(events, 'active:ToolbarA'), 2)
  assert.equal(countEvents(events, 'active:AsyncA'), 2)

  render(null, root)
  await flush(6)
  assert.equal(countEvents(events, 'unmount:ToolbarA'), 1)
  assert.equal(countEvents(events, 'unmount:AsyncA'), 1)
  assert.equal(countEvents(events, 'unmount:B'), 1)

  console.log('FRAGMENT_ASYNC_PARK_RESOLVE late_content=storage restore=activated cleanup=once')
})

// ---------------------------------------------------------------------------
// 6. Late async completion after the Fragment group was LRU-evicted or the
//    whole KeepAlive destroyed must never remount or keep updating.
// ---------------------------------------------------------------------------

test('late async completion after Fragment eviction or KeepAlive destruction is discarded', async () => {
  // ---- 6a: LRU eviction of a pending Fragment group (max 2: A, B, C) ----
  {
    const events = []
    const dA = deferred()
    let asyncInst = null
    const AsyncEvict = {
      name: 'AsyncEvict',
      setup() {
        asyncInst = getCurrentInstance()
        return dA.promise.then(() => () => h('async-doc', 'LATE_EVICTED'))
      },
    }
    const SyncA = {
      name: 'SyncA',
      setup() {
        onUnmounted(() => events.push('unmount:SyncA'))
        return () => h('sync-a', 'SYNC_A')
      },
    }
    const SyncLeaf = {
      name: 'SyncLeaf',
      props: { id: String },
      setup(props) {
        return () => h('sync-x', props.id)
      },
    }

    const tab = ref('A')
    const root = nodeOps.createElement('root')
    const App = {
      setup: () => () =>
        h(KeepAlive, { cacheFragments: true, max: 2 }, {
          default: () => {
            if (tab.value === 'A') {
              return h(Fragment, { key: 'A' }, [
                h(SyncA),
                h(
                  Suspense,
                  null,
                  {
                    default: () => h(AsyncEvict),
                    fallback: () => h('fb-a', 'FB_A'),
                  },
                ),
              ])
            }
            return h(Fragment, { key: tab.value }, [h(SyncLeaf, { key: 's', id: tab.value })])
          },
        }),
    }

    render(h(App), root)
    await flush(8)
    tab.value = 'B'
    await flush(8) // A parked, still pending
    tab.value = 'C'
    await flush(8) // max 2 -> oldest A evicted for real

    assert.match(serializeInner(root), /<sync-x>C<\/sync-x>/)
    assert.equal(countEvents(events, 'unmount:SyncA'), 1, 'mounted group members unmount at eviction')
    assert.equal(asyncInst.isUnmounted, true)
    assert.equal(asyncInst.scope.active, false)

    dA.resolve()
    await flush(12)

    assert.equal(serializeInner(root), '<sync-x>C</sync-x>')
    assert.doesNotMatch(serializeInner(root), /LATE_EVICTED/)
    assert.equal(asyncInst.isUnmounted, true)
    assert.equal(asyncInst.scope.active, false)
  }

  // ---- 6b: KeepAlive destroyed while the panel's async member is pending ----
  {
    const events = []
    const dD = deferred()
    let asyncInst = null
    const AsyncDestroy = {
      name: 'AsyncDestroy',
      setup() {
        asyncInst = getCurrentInstance()
        return dD.promise.then(() => () => h('async-doc', 'LATE_DESTROYED'))
      },
    }
    const SyncD = {
      name: 'SyncD',
      setup() {
        onUnmounted(() => events.push('unmount:SyncD'))
        return () => h('sync-d', 'SYNC_D')
      },
    }

    const root = nodeOps.createElement('root')
    const App = {
      setup: () => () =>
        h(KeepAlive, { cacheFragments: true }, {
          default: () =>
            h(Fragment, { key: 'A' }, [
              h(SyncD),
              h(
                Suspense,
                null,
                {
                  default: () => h(AsyncDestroy),
                  fallback: () => h('fb-d', 'FB_D'),
                },
              ),
            ]),
        }),
    }

    render(h(App), root)
    await flush(8)
    assert.match(serializeInner(root), /FB_D/)

    render(null, root)
    await flush(6)
    assert.equal(countEvents(events, 'unmount:SyncD'), 1)
    assert.equal(asyncInst.isUnmounted, true)
    assert.equal(asyncInst.scope.active, false)
    assert.equal(root.children.length, 0)

    dD.resolve()
    await flush(12)

    assert.equal(root.children.length, 0)
    assert.equal(serializeInner(root), '')
    assert.doesNotMatch(serializeInner(root), /LATE_DESTROYED/)
    assert.equal(asyncInst.isUnmounted, true)
    assert.equal(asyncInst.scope.active, false)
  }

  console.log('FRAGMENT_ASYNC_STALE_COMPLETION evicted_or_destroyed=no_remount=no_live_updates')
})
