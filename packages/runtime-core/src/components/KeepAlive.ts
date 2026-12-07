import {
  type ComponentInternalInstance,
  type ComponentOptions,
  type ConcreteComponent,
  type SetupContext,
  currentInstance,
  getComponentName,
  getCurrentInstance,
} from '../component'
import {
  Comment,
  Fragment,
  type VNode,
  type VNodeProps,
  cloneVNode,
  invokeVNodeHook,
  isSameVNodeType,
  isVNode,
} from '../vnode'
import { warn } from '../warning'
import {
  injectHook,
  onBeforeUnmount,
  onMounted,
  onUpdated,
} from '../apiLifecycle'
import {
  ShapeFlags,
  invokeArrayFns,
  isArray,
  isRegExp,
  isString,
  remove,
} from '@vue/shared'
import { watch } from '../apiWatch'
import {
  type ElementNamespace,
  MoveType,
  type RendererElement,
  type RendererInternals,
  type RendererNode,
  invalidateMount,
  queuePostRenderEffect,
} from '../renderer'
import { setTransitionHooks } from './BaseTransition'
import type { ComponentRenderContext } from '../componentPublicInstance'
import { devtoolsComponentAdded } from '../devtools'
import { isAsyncWrapper } from '../apiAsyncComponent'
import { isSuspense, type SuspenseBoundary } from './Suspense'
import { LifecycleHooks } from '../enums'
import { type SchedulerJob, SchedulerJobFlags } from '../scheduler'

type MatchPattern = string | RegExp | (string | RegExp)[]

export interface KeepAliveProps {
  include?: MatchPattern
  exclude?: MatchPattern
  max?: number | string
  /**
   * When enabled, a single keyed Fragment in the default slot is cached as one
   * complete panel (its whole anchor-delimited node range and every member
   * instance). Disabled by default, in which case Fragments keep their normal
   * (non-cached) behavior and only single component children are cached.
   */
  cacheFragments?: boolean
}

/**
 * Cache key used for a keyed Fragment panel. It is a branded wrapper around
 * the raw Fragment key so that a Fragment entry and a component entry sharing
 * the same raw key never resolve to the same cache object. Wrappers are interned
 * per KeepAlive instance so the LRU `keys` set keeps a stable identity.
 */
interface FragmentCacheKey {
  readonly __keepAliveFragmentKey: true
  readonly key: PropertyKey
}

type CacheKey = PropertyKey | ConcreteComponent | FragmentCacheKey
type Cache = Map<CacheKey, VNode>
type Keys = Set<CacheKey>

export interface KeepAliveContext extends ComponentRenderContext {
  renderer: RendererInternals
  activate: (
    vnode: VNode,
    container: RendererElement,
    anchor: RendererNode | null,
    namespace: ElementNamespace,
    optimized: boolean,
  ) => void
  // returns false for a child that is not cached: the caller unmounts it
  deactivate: (vnode: VNode) => boolean
  // called by the renderer after a keep-alive-managed Fragment is mounted for
  // the first time, so its member components fire their activated hooks
  fragmentMounted?: (vnode: VNode) => void
}

export const isKeepAlive = (vnode: VNode): boolean =>
  (vnode.type as any).__isKeepAlive

const KeepAliveImpl: ComponentOptions = {
  name: `KeepAlive`,

  // Marker for special handling inside the renderer. We are not using a ===
  // check directly on KeepAlive in the renderer, because importing it directly
  // would prevent it from being tree-shaken.
  __isKeepAlive: true,

  props: {
    include: [String, RegExp, Array],
    exclude: [String, RegExp, Array],
    max: [String, Number],
    cacheFragments: Boolean,
  },

  setup(props: KeepAliveProps, { slots }: SetupContext) {
    const instance = getCurrentInstance()!
    // KeepAlive communicates with the instantiated renderer via the
    // ctx where the renderer passes in its internals,
    // and the KeepAlive instance exposes activate/deactivate implementations.
    // The whole point of this is to avoid importing KeepAlive directly in the
    // renderer to facilitate tree-shaking.
    const sharedContext = instance.ctx as KeepAliveContext

    // if the internal renderer is not registered, it indicates that this is server-side rendering,
    // for KeepAlive, we just need to render its children
    if (__SSR__ && !sharedContext.renderer) {
      return () => {
        const children = slots.default && slots.default()
        return children && children.length === 1 ? children[0] : children
      }
    }

    const cache: Cache = new Map()
    const keys: Keys = new Set()
    let current: VNode | null = null

    // Interned namespaced keys for cached Fragment panels. A Fragment panel
    // and a component panel with the same raw `key` live under different
    // CacheKey objects but share the single `cache`/`keys` LRU accounting.
    const fragmentKeys = new Map<PropertyKey, FragmentCacheKey>()
    const getFragmentCacheKey = (rawKey: PropertyKey): FragmentCacheKey => {
      let cacheKey = fragmentKeys.get(rawKey)
      if (!cacheKey) {
        cacheKey = { __keepAliveFragmentKey: true, key: rawKey }
        fragmentKeys.set(rawKey, cacheKey)
      }
      return cacheKey
    }

    // Suspense boundaries nested in a cached Fragment whose branch container is
    // the KeepAlive render container (rather than a node inside the moved
    // range). While the group is parked their resolve target is retargeted to
    // the storage container; the original container is restored on activation.
    const retargetedSuspenses = new WeakMap<SuspenseBoundary, RendererElement>()

    if (__DEV__ || __FEATURE_PROD_DEVTOOLS__) {
      ;(instance as any).__v_cache = cache
    }

    const parentSuspense = instance.suspense

    const {
      renderer: {
        p: patch,
        m: move,
        um: _unmount,
        o: { createElement },
      },
    } = sharedContext
    const storageContainer = createElement('div')

    sharedContext.activate = (
      vnode,
      container,
      anchor,
      namespace,
      optimized,
    ) => {
      if (vnode.type === Fragment) {
        activateFragment(vnode, container, anchor, namespace, optimized)
        return
      }
      const instance = vnode.component!
      move(vnode, container, anchor, MoveType.ENTER, parentSuspense)
      // in case props have changed
      patch(
        instance.vnode,
        vnode,
        container,
        anchor,
        instance,
        parentSuspense,
        namespace,
        vnode.slotScopeIds,
        optimized,
      )
      queuePostRenderEffect(() => {
        instance.isDeactivated = false
        if (instance.a) {
          invokeArrayFns(instance.a)
        }
        const vnodeHook = vnode.props && vnode.props.onVnodeMounted
        if (vnodeHook) {
          invokeVNodeHook(vnodeHook, instance.parent, vnode)
        }
      }, parentSuspense)

      if (__DEV__ || __FEATURE_PROD_DEVTOOLS__) {
        // Update components tree
        devtoolsComponentAdded(instance)
      }
    }

    sharedContext.deactivate = (vnode: VNode) => {
      if (vnode.type === Fragment) {
        return deactivateFragment(vnode)
      }
      // the child enters the cache from the mounted/updated hooks, deferred to
      // the boundary resolve under Suspense. One unmounted before that (a
      // discarded pending branch, a KeepAlive torn down in one) is not cached
      // and never will be: parked in the storage container it would leak.
      const cached = cache.get(
        vnode.key == null ? (vnode.type as ConcreteComponent) : vnode.key,
      )
      if (!cached || cached.component !== vnode.component) {
        return false
      }
      const instance = vnode.component!
      invalidateMount(instance.m)
      invalidateMount(instance.a)

      move(vnode, storageContainer, null, MoveType.LEAVE, parentSuspense)
      queuePostRenderEffect(() => {
        if (instance.da) {
          invokeArrayFns(instance.da)
        }
        const vnodeHook = vnode.props && vnode.props.onVnodeUnmounted
        if (vnodeHook) {
          invokeVNodeHook(vnodeHook, instance.parent, vnode)
        }
        instance.isDeactivated = true
      }, parentSuspense)

      if (__DEV__ || __FEATURE_PROD_DEVTOOLS__) {
        // Update components tree
        devtoolsComponentAdded(instance)
      }

      // for e2e test
      if (__DEV__ && __BROWSER__) {
        ;(instance as any).__keepAliveStorageContainer = storageContainer
      }
      return true
    }

    // First appearance of a cached Fragment panel: its member components are
    // mounted through the normal Fragment patch (the Fragment itself has no
    // instance), so the renderer asks us to fire the aggregated activated
    // hooks of the group's root member instances.
    sharedContext.fragmentMounted = (vnode: VNode) => {
      if (vnode.type !== Fragment) {
        return
      }
      const { roots } = collectFragmentGroup(vnode, instance)
      queuePostRenderEffect(() => {
        for (const root of roots) {
          root.isDeactivated = false
          if (root.a) {
            invokeArrayFns(root.a)
          }
        }
      }, parentSuspense)
    }

    function activateFragment(
      vnode: VNode,
      container: RendererElement,
      anchor: RendererNode | null,
      namespace: ElementNamespace,
      optimized: boolean,
    ) {
      const rawKey = vnode.key
      if (rawKey == null) {
        return
      }
      const cacheKey = getFragmentCacheKey(rawKey)
      const cached = cache.get(cacheKey)
      if (!cached || cached.type !== Fragment) {
        return
      }

      const group = collectFragmentGroup(cached, instance)

      // relocate the persisted anchor-delimited range (start anchor, every
      // member range, end anchor) back into the live container
      move(cached, container, anchor, MoveType.ENTER, parentSuspense)

      // reconcile the freshly rendered slot vnodes with the mounted tree using
      // the existing keyed Fragment/children patch (props, reordered members…)
      patch(
        cached,
        vnode,
        container,
        anchor,
        instance,
        parentSuspense,
        namespace,
        vnode.slotScopeIds,
        optimized,
      )

      // restore Suspense boundaries that were parked against the storage
      // container so later resolutions insert at the group's live position
      for (const boundary of group.suspenses) {
        const originalContainer = retargetedSuspenses.get(boundary)
        if (originalContainer) {
          boundary.container = originalContainer
          retargetedSuspenses.delete(boundary)
        }
      }

      queuePostRenderEffect(() => {
        for (const root of group.roots) {
          root.isDeactivated = false
          if (root.a) {
            invokeArrayFns(root.a)
          }
        }
        const vnodeHook = vnode.props && vnode.props.onVnodeMounted
        if (vnodeHook) {
          invokeVNodeHook(vnodeHook, instance.parent, vnode)
        }
      }, parentSuspense)

      if (__DEV__ || __FEATURE_PROD_DEVTOOLS__) {
        for (const root of group.roots) {
          devtoolsComponentAdded(root)
        }
      }
    }

    function deactivateFragment(vnode: VNode): boolean {
      const rawKey = vnode.key
      if (rawKey == null) {
        return false
      }
      const cacheKey = getFragmentCacheKey(rawKey)
      const cached = cache.get(cacheKey)
      if (!cached || cached.type !== Fragment) {
        return false
      }
      // the unmounted vnode is the KeepAlive subTree; the cache holds the same
      // mounted range (refreshed by cacheSubtree on every KeepAlive update)
      if (cached !== vnode && cached.el !== vnode.el) {
        return false
      }

      const group = collectFragmentGroup(cached, instance)

      // cancel mounted/activated jobs that are still pending for the roots
      for (const root of group.roots) {
        invalidateMount(root.m)
        invalidateMount(root.a)
      }

      // move the whole node range into the storage container. The Fragment
      // move walks its own children only, so adjacent panels are never carried.
      move(vnode, storageContainer, null, MoveType.LEAVE, parentSuspense)

      // A Suspense boundary mounted directly (or through non-component nodes)
      // in the group captured the KeepAlive render container as its branch
      // container, which stays live. Retarget such boundaries to the storage
      // container so a late async resolution reveals inside this panel's
      // parked range instead of the tab currently on screen. Boundaries whose
      // container is a node inside the moved range already travel with it.
      for (const boundary of group.suspenses) {
        if (!hostNodeIsInside(boundary.container, storageContainer)) {
          retargetedSuspenses.set(boundary, boundary.container)
          boundary.container = storageContainer
        }
      }

      queuePostRenderEffect(() => {
        for (const root of group.roots) {
          if (root.da) {
            invokeArrayFns(root.da)
          }
          root.isDeactivated = true
        }
        const vnodeHook = vnode.props && vnode.props.onVnodeUnmounted
        if (vnodeHook) {
          invokeVNodeHook(vnodeHook, instance.parent, vnode)
        }
      }, parentSuspense)

      if (__DEV__ || __FEATURE_PROD_DEVTOOLS__) {
        for (const root of group.roots) {
          devtoolsComponentAdded(root)
        }
      }
      return true
    }

    function unmount(vnode: VNode) {
      // reset the shapeFlag so it can be properly unmounted
      resetShapeFlag(vnode)
      _unmount(vnode, instance, parentSuspense, true)
    }

    function pruneCache(filter: (name: string) => boolean) {
      cache.forEach((vnode, key) => {
        // for async components, name check should be based in its loaded
        // inner component if available
        const name = getComponentName(
          isAsyncWrapper(vnode)
            ? (vnode.type as ComponentOptions).__asyncResolved || {}
            : (vnode.type as ConcreteComponent),
        )
        if (name && !filter(name)) {
          pruneCacheEntry(key)
        }
      })
    }

    function pruneCacheEntry(key: CacheKey) {
      const cached = cache.get(key) as VNode
      if (cached && (!current || !isSameVNodeType(cached, current))) {
        unmount(cached)
      } else if (current) {
        // current active instance should no longer be kept-alive.
        // we can't unmount it now but it might be later, so reset its flag now.
        resetShapeFlag(current)
        if (cached) resetShapeFlag(cached)
      }
      cache.delete(key)
      keys.delete(key)
    }

    // prune cache on include/exclude prop change
    watch(
      () => [props.include, props.exclude],
      ([include, exclude]) => {
        include && pruneCache(name => matches(include, name))
        exclude && pruneCache(name => !matches(exclude, name))
      },
      // prune post-render after `current` has been updated
      { flush: 'post', deep: true },
    )

    // cache sub tree after render
    let pendingCacheKey: CacheKey | null = null
    const cacheSubtree = () => {
      // fix #1621, the pendingCacheKey could be 0
      if (pendingCacheKey != null) {
        // if KeepAlive child is a Suspense, it needs to be cached after Suspense resolves
        // avoid caching vnode that not been mounted
        if (isSuspense(instance.subTree.type)) {
          const cacheInnerChild = () => {
            const vnode = getInnerChild(instance.subTree)
            if (vnode.component) {
              cache.set(pendingCacheKey!, vnode)
            }
          }
          // only a pending boundary defers the cache: a toggle before the
          // deferred job runs would otherwise leave the child uncached
          if (instance.subTree.suspense!.pendingBranch) {
            queuePostRenderEffect(cacheInnerChild, instance.subTree.suspense)
          } else {
            cacheInnerChild()
          }
        } else {
          cache.set(pendingCacheKey, getInnerChild(instance.subTree))
        }
      }
    }
    onMounted(cacheSubtree)
    onUpdated(cacheSubtree)

    onBeforeUnmount(() => {
      cache.forEach(cached => {
        const { subTree, suspense } = instance
        const vnode = getInnerChild(subTree)
        if (cached.type === vnode.type && cached.key === vnode.key) {
          // current instance will be unmounted as part of keep-alive's unmount
          resetShapeFlag(vnode)
          if (vnode.type === Fragment) {
            // the active Fragment group is unmounted for real below; invoke its
            // members' deactivated hooks once here, matching the component path
            const group = collectFragmentGroup(vnode, instance)
            queuePostRenderEffect(() => {
              for (const root of group.roots) {
                if (root.da) {
                  invokeArrayFns(root.da)
                }
                root.isDeactivated = true
              }
            }, suspense)
          } else {
            // but invoke its deactivated hook here
            const da = vnode.component!.da
            da && queuePostRenderEffect(da, suspense)
          }
          return
        }
        unmount(cached)
      })
    })

    // Prepare a keyed Fragment panel for caching. The Fragment vnode itself is
    // the cache unit (its anchor-delimited range and member instances); no
    // wrapper component or extra element is introduced.
    function renderCachedFragment(rawVNode: VNode): VNode {
      const rawKey = rawVNode.key as PropertyKey
      const cacheKey = getFragmentCacheKey(rawKey)
      const cachedVNode = cache.get(cacheKey)

      let vnode = rawVNode
      // mirror the component path: a slot may hand back an already mounted
      // vnode, in which case clone it so mutating flags does not touch it
      if (vnode.el) {
        vnode = cloneVNode(vnode)
      }

      // fix #1621, the pendingCacheKey could be 0
      pendingCacheKey = cacheKey

      if (cachedVNode) {
        // the renderer routes a KEPT_ALIVE Fragment to activateFragment, which
        // moves the cached range and patches this fresh vnode onto it
        vnode.shapeFlag |= ShapeFlags.COMPONENT_KEPT_ALIVE
        // make this key the freshest in the shared LRU order
        keys.delete(cacheKey)
        keys.add(cacheKey)
      } else {
        keys.add(cacheKey)
        // prune oldest entry (component or Fragment alike)
        const { max } = props
        if (max && keys.size > parseInt(max as string, 10)) {
          pruneCacheEntry(keys.values().next().value!)
        }
      }
      // avoid the Fragment range being unmounted on switch: the renderer's
      // unmount hook routes it to deactivateFragment
      vnode.shapeFlag |= ShapeFlags.COMPONENT_SHOULD_KEEP_ALIVE

      current = vnode
      return vnode
    }

    return () => {
      pendingCacheKey = null

      if (!slots.default) {
        return (current = null)
      }

      const children = slots.default()
      const rawVNode = children[0]
      if (children.length > 1) {
        if (__DEV__) {
          warn(`KeepAlive should contain exactly one component child.`)
        }
        current = null
        return children
      } else if (
        // cacheFragments is opt-in. include/exclude are not supported for
        // Fragment groups in this version: when either filter is set, the
        // Fragment falls through to the original uncached passthrough.
        props.cacheFragments === true &&
        !props.include &&
        !props.exclude &&
        isVNode(rawVNode) &&
        rawVNode.type === Fragment &&
        rawVNode.key != null
      ) {
        return renderCachedFragment(rawVNode)
      } else if (
        !isVNode(rawVNode) ||
        (!(rawVNode.shapeFlag & ShapeFlags.STATEFUL_COMPONENT) &&
          !(rawVNode.shapeFlag & ShapeFlags.SUSPENSE))
      ) {
        current = null
        return rawVNode
      }

      let vnode = getInnerChild(rawVNode)
      // #6028 Suspense ssContent maybe a comment VNode, should avoid caching it
      if (vnode.type === Comment) {
        current = null
        return vnode
      }

      const comp = vnode.type as ConcreteComponent

      // for async components, name check should be based in its loaded
      // inner component if available
      const name = getComponentName(
        isAsyncWrapper(vnode)
          ? (vnode.type as ComponentOptions).__asyncResolved || {}
          : comp,
      )

      const { include, exclude, max } = props

      if (
        (include && (!name || !matches(include, name))) ||
        (exclude && name && matches(exclude, name))
      ) {
        // #11717
        vnode.shapeFlag &= ~ShapeFlags.COMPONENT_SHOULD_KEEP_ALIVE
        current = vnode
        return rawVNode
      }

      const key = vnode.key == null ? comp : vnode.key
      const cachedVNode = cache.get(key)

      // clone vnode if it's reused because we are going to mutate it
      if (vnode.el) {
        vnode = cloneVNode(vnode)
        if (rawVNode.shapeFlag & ShapeFlags.SUSPENSE) {
          rawVNode.ssContent = vnode
        }
      }
      // #1511 it's possible for the returned vnode to be cloned due to attr
      // fallthrough or scopeId, so the vnode here may not be the final vnode
      // that is mounted. Instead of caching it directly, we store the pending
      // key and cache `instance.subTree` (the normalized vnode) in
      // mounted/updated hooks.
      pendingCacheKey = key

      if (cachedVNode) {
        // copy over mounted state
        vnode.el = cachedVNode.el
        vnode.component = cachedVNode.component
        if (vnode.transition) {
          // recursively update transition hooks on subTree
          setTransitionHooks(vnode, vnode.transition!)
        }
        // avoid vnode being mounted as fresh
        vnode.shapeFlag |= ShapeFlags.COMPONENT_KEPT_ALIVE
        // make this key the freshest
        keys.delete(key)
        keys.add(key)
      } else {
        keys.add(key)
        // prune oldest entry
        if (max && keys.size > parseInt(max as string, 10)) {
          pruneCacheEntry(keys.values().next().value!)
        }
      }
      // avoid vnode being unmounted
      vnode.shapeFlag |= ShapeFlags.COMPONENT_SHOULD_KEEP_ALIVE

      current = vnode
      return isSuspense(rawVNode.type) ? rawVNode : vnode
    }
  },
}

const decorate = (t: typeof KeepAliveImpl) => {
  t.__isBuiltIn = true
  return t
}

// export the public type for h/tsx inference
// also to avoid inline import() in generated d.ts files
export const KeepAlive = (__COMPAT__
  ? /*@__PURE__*/ decorate(KeepAliveImpl)
  : KeepAliveImpl) as any as {
  __isKeepAlive: true
  new (): {
    $props: VNodeProps & KeepAliveProps
    $slots: {
      default(): VNode[]
    }
  }
}

function matches(pattern: MatchPattern, name: string): boolean {
  if (isArray(pattern)) {
    return pattern.some((p: string | RegExp) => matches(p, name))
  } else if (isString(pattern)) {
    return pattern.split(',').includes(name)
  } else if (isRegExp(pattern)) {
    pattern.lastIndex = 0
    return pattern.test(name)
  }
  /* v8 ignore next */
  return false
}

export function onActivated(
  hook: Function,
  target?: ComponentInternalInstance | null,
): void {
  registerKeepAliveHook(hook, LifecycleHooks.ACTIVATED, target)
}

export function onDeactivated(
  hook: Function,
  target?: ComponentInternalInstance | null,
): void {
  registerKeepAliveHook(hook, LifecycleHooks.DEACTIVATED, target)
}

function registerKeepAliveHook(
  hook: Function & { __wdc?: Function },
  type: LifecycleHooks,
  target: ComponentInternalInstance | null = currentInstance,
) {
  // cache the deactivate branch check wrapper for injected hooks so the same
  // hook can be properly deduped by the scheduler. "__wdc" stands for "with
  // deactivation check".
  const wrappedHook =
    hook.__wdc ||
    (hook.__wdc = () => {
      // only fire the hook if the target instance is NOT in a deactivated branch.
      let current: ComponentInternalInstance | null = target
      while (current) {
        if (current.isDeactivated) {
          return
        }
        current = current.parent
      }
      return hook()
    })
  injectHook(type, wrappedHook, target)
  // In addition to registering it on the target instance, we walk up the parent
  // chain and register it on all ancestor instances that are keep-alive roots.
  // This avoids the need to walk the entire component tree when invoking these
  // hooks, and more importantly, avoids the need to track child components in
  // arrays.
  if (target) {
    let current = target.parent
    while (current && current.parent) {
      if (isKeepAlive(current.parent.vnode)) {
        injectToKeepAliveRoot(wrappedHook, type, target, current)
      }
      current = current.parent
    }
  }
}

function injectToKeepAliveRoot(
  hook: Function & { __weh?: Function },
  type: LifecycleHooks,
  target: ComponentInternalInstance,
  keepAliveRoot: ComponentInternalInstance,
) {
  // injectHook wraps the original for error handling, so make sure to remove
  // the wrapped version.
  const injected = injectHook(type, hook, keepAliveRoot, true /* prepend */)
  // the removal must outlive a discarded pending branch, which drops the
  // unmount hooks
  const removal = injectHook(
    LifecycleHooks.UNMOUNTED,
    () => remove(keepAliveRoot[type]!, injected),
    target,
  ) as SchedulerJob
  removal.flags = SchedulerJobFlags.REQUEUE_ON_SUSPENSE_DISCARD
}

function resetShapeFlag(vnode: VNode) {
  // bitwise operations to remove keep alive flags
  vnode.shapeFlag &= ~ShapeFlags.COMPONENT_SHOULD_KEEP_ALIVE
  vnode.shapeFlag &= ~ShapeFlags.COMPONENT_KEPT_ALIVE
}

function getInnerChild(vnode: VNode) {
  return vnode.shapeFlag & ShapeFlags.SUSPENSE ? vnode.ssContent! : vnode
}

interface FragmentGroupResources {
  // Component instances directly owned by the KeepAlive instance inside the
  // Fragment group. Their `a`/`da` arrays already aggregate activated /
  // deactivated hooks registered by their whole component subtrees through
  // the existing KeepAlive hook propagation, so only these roots are invoked.
  roots: ComponentInternalInstance[]
  // Every Suspense boundary reachable in the group (including those nested
  // inside member components), used to retarget late async resolutions.
  suspenses: SuspenseBoundary[]
}

/**
 * Walk the mounted vnode tree of a cached keyed Fragment panel. The Fragment
 * itself is only a range grouping (no instance / wrapper component), so the
 * KeepAlive instance remains the parent of every top-level member: this is what
 * preserves the original parent / provide-inject / ref relationships.
 */
function collectFragmentGroup(
  fragmentVNode: VNode,
  keepAliveInstance: ComponentInternalInstance,
): FragmentGroupResources {
  const roots: ComponentInternalInstance[] = []
  const suspenses: SuspenseBoundary[] = []
  const seenVNodes = new Set<VNode>()
  const seenInstances = new Set<ComponentInternalInstance>()
  const seenBoundaries = new Set<SuspenseBoundary>()

  const visit = (vnode: VNode | null | undefined) => {
    if (!vnode || seenVNodes.has(vnode)) {
      return
    }
    seenVNodes.add(vnode)

    if (__FEATURE_SUSPENSE__ && vnode.shapeFlag & ShapeFlags.SUSPENSE) {
      const boundary = vnode.suspense
      if (boundary && !seenBoundaries.has(boundary)) {
        seenBoundaries.add(boundary)
        suspenses.push(boundary)
      }
      // the revealed / pending branches live on the boundary and on the
      // normalized Suspense slots
      visit(vnode.ssContent)
      visit(vnode.ssFallback)
      if (boundary) {
        visit(boundary.pendingBranch)
        visit(boundary.activeBranch)
      }
    }

    if (vnode.shapeFlag & ShapeFlags.COMPONENT) {
      const instance = vnode.component
      if (
        instance &&
        instance.parent === keepAliveInstance &&
        !seenInstances.has(instance)
      ) {
        seenInstances.add(instance)
        roots.push(instance)
      }
      // descend into the component's rendered tree to reach Suspense boundaries
      // that anchor at the KeepAlive container through a Fragment root
      if (instance && instance.subTree) {
        visit(instance.subTree)
      }
      return
    }

    if (vnode.type === Fragment) {
      const children = vnode.children
      if (isArray(children)) {
        for (let i = 0; i < children.length; i++) {
          const child = children[i]
          if (isVNode(child)) {
            visit(child)
          }
        }
      }
      return
    }

    if (vnode.shapeFlag & ShapeFlags.ELEMENT) {
      const children = vnode.children
      if (isArray(children)) {
        for (let i = 0; i < children.length; i++) {
          const child = children[i]
          if (isVNode(child)) {
            visit(child)
          }
        }
      }
    }
    // Text children are strings; Teleport / other node types are intentionally
    // not traversed: Fragment caching v1 does not extend Teleport.
  }

  visit(fragmentVNode)
  return { roots, suspenses }
}

/**
 * Whether a host node is contained in the given element, walking the host
 * parent chain. Works for both DOM nodes and the runtime-test node host.
 */
function hostNodeIsInside(
  node: RendererNode | null | undefined,
  ancestor: RendererElement,
): boolean {
  let current: RendererNode | null | undefined = node
  while (current) {
    if (current === ancestor) {
      return true
    }
    current = (current as { parentNode?: RendererNode | null }).parentNode
  }
  return false
}
