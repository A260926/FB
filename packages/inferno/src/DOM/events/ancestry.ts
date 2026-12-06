import { VNodeFlags } from 'inferno-vnode-flags';

/*
 * Logical event ancestry for portals.
 *
 * A portal renders its content into a foreign container, so a physical parentNode walk leaves the
 * source component tree and enters the container owner's application. This module keeps the
 * information needed to walk the SOURCE tree instead:
 *
 * - mountedTreeNodes: every Element currently rendered by a render() root, wherever it sits in
 *   the document. The first physical ancestor that is not mounted is a boundary: a render root
 *   container, a portal target container, or foreign DOM.
 * - nodeRoot: the render root identity stamped on every mounted element, so a dispatch knows
 *   which source tree it belongs to even when a handler renders synchronously.
 * - portalOwners: portal content root elements -> the PortalOwner describing where the portal
 *   sits in its source tree (its placeholder). Several roots may share one target container,
 *   and each entry only points back at its own owner.
 * - rootContainers / containerOwners: render root containers, and target containers with the
 *   portals currently rendering into them.
 *
 * Everything is rebuilt from the current vNode tree while mounting, patching and unmounting, so
 * ownership always follows the latest render and unmounted nodes keep no stale claims.
 */

export interface RootIdentity {
  // Marker object, one per mounted render() container
  readonly tag: symbol;
}

export interface PortalOwner {
  // The empty text node mounted at the portal's position in the source tree
  placeholder: Node | null;
  // The container the portal content is currently rendered into
  container: Node | null;
  // The render root the portal belongs to, kept across target container changes
  root: RootIdentity;
  // Owner of the enclosing portal when portals are nested, otherwise null
  parentPortal: PortalOwner | null;
}

const mountedTreeNodes: WeakSet<Node> = new WeakSet<Node>();
const nodeRoot: WeakMap<Node, RootIdentity> = new WeakMap<Node, RootIdentity>();
const portalOwners: WeakMap<Node, PortalOwner> = new WeakMap<Node, PortalOwner>();
const placeholderOwners: WeakMap<Node, PortalOwner> = new WeakMap<Node,
  PortalOwner>();
const portalVNodeOwners: WeakMap<object, PortalOwner> = new WeakMap<object,
  PortalOwner>();
const rootContainers: Map<Node, RootIdentity> = new Map<Node, RootIdentity>();
const containerOwners: Map<Node, Set<PortalOwner>> = new Map<Node,
  Set<PortalOwner>>();

// Portals whose subtree is currently mounting, innermost last. Nested portals stack.
const portalStack: PortalOwner[] = [];

// ----- render root registration ---------------------------------------------------------------

export function registerRoot(container: Node): RootIdentity {
  let root = rootContainers.get(container);

  if (root === undefined) {
    root = { tag: Symbol('render-root') };
    rootContainers.set(container, root);
  }
  return root;
}

export function unregisterRoot(container: Node): void {
  rootContainers.delete(container);
}

function findRootForDom(dom: Node | null): RootIdentity | null {
  let node: Node | null = dom;

  while (node !== null) {
    const root = nodeRoot.get(node);

    if (root !== undefined) {
      return root;
    }
    if (rootContainers.has(node)) {
      return rootContainers.get(node) as RootIdentity;
    }
    node = node.parentNode;
  }
  return null;
}

// ----- mounted element bookkeeping ------------------------------------------------------------

export function markMountedElement(dom: Node, parentDOM: Node | null): void {
  mountedTreeNodes.add(dom);

  let root: RootIdentity | undefined;

  if (portalStack.length > 0) {
    // Everything mounted inside an active portal belongs to that portal's render root, even
    // when its target container is itself a mounted element of another application. Without
    // this precedence the container owner's root would leak into the portal subtree.
    root = portalStack[portalStack.length - 1].root;
  } else {
    root = parentDOM === null ? undefined : nodeRoot.get(parentDOM);

    if (root === undefined && parentDOM !== null) {
      if (rootContainers.has(parentDOM)) {
        root = rootContainers.get(parentDOM);
      } else {
        root = findRootForDom(parentDOM) ?? undefined;
      }
    }
  }
  if (root !== null && root !== undefined) {
    nodeRoot.set(dom, root);
  }
}

export function unmarkElement(dom: Node): void {
  mountedTreeNodes.delete(dom);
  nodeRoot.delete(dom);
  portalOwners.delete(dom);
}

// The render root a dispatch started in
export function getDispatchRoot(dom: Node): RootIdentity | null {
  const direct = nodeRoot.get(dom);

  if (direct !== undefined) {
    return direct;
  }
  // Text and other non-element targets take the root of their nearest mounted element
  return findRootForDom(dom);
}

// ----- portal registration --------------------------------------------------------------------

export function beginPortalMount(owner: PortalOwner): void {
  portalStack.push(owner);
}

export function endPortalMount(): void {
  portalStack.pop();
}

function addContainerOwner(container: Node, owner: PortalOwner): void {
  let owners = containerOwners.get(container);

  if (owners === undefined) {
    owners = new Set<PortalOwner>();
    containerOwners.set(container, owners);
  }
  owners.add(owner);
}

function removeContainerOwner(container: Node, owner: PortalOwner): void {
  const owners = containerOwners.get(container);

  if (owners !== undefined) {
    owners.delete(owner);
    if (owners.size === 0) {
      containerOwners.delete(container);
    }
  }
}

export function createPortalOwner(
  vNode: object,
  placeholder: Node,
  container: Node,
  sourceParentDOM: Node | null,
): PortalOwner {
  const active = portalStack[portalStack.length - 1];
  const root =
    active !== undefined
      ? active.root
      : (findRootForDom(sourceParentDOM) as RootIdentity);
  const owner: PortalOwner = {
    placeholder,
    container,
    root,
    parentPortal: active !== undefined ? active : null,
  };

  portalVNodeOwners.set(vNode, owner);
  placeholderOwners.set(placeholder, owner);
  addContainerOwner(container, owner);
  return owner;
}

export function getPortalOwner(vNode: object): PortalOwner | undefined {
  return portalVNodeOwners.get(vNode);
}

// Collects the Element nodes a vNode places directly into its parent DOM container, descending
// through components and fragments the same way the DOM placement helpers do.
export function collectRootElements(
  vNode: any,
  out: Element[] = [],
): Element[] {
  let v: any = vNode;

  while (v !== null && v !== undefined) {
    const flags = v.flags;

    if (flags & VNodeFlags.Element) {
      if (v.dom !== null && v.dom !== undefined) {
        out.push(v.dom);
      }
      return out;
    }
    if (flags & VNodeFlags.Text) {
      // Text nodes cannot carry delegated handlers and are not chain members
      return out;
    }
    if (flags & VNodeFlags.Portal) {
      // Its output lives in another container and is owned by that portal's owner
      return out;
    }
    if (flags & VNodeFlags.ComponentClass) {
      v = v.children.$LI;
      continue;
    }
    if (flags & VNodeFlags.ComponentFunction) {
      v = v.children;
      continue;
    }
    if (flags & VNodeFlags.Fragment) {
      if (flags & VNodeFlags.HasVNodeChildren) {
        v = v.children;
        continue;
      }
      const children = v.children as any[];

      for (let i = 0; i < children.length; ++i) {
        collectRootElements(children[i], out);
      }
      return out;
    }
    return out;
  }
  return out;
}

function claimRoots(elements: Element[], owner: PortalOwner): void {
  for (let i = 0; i < elements.length; ++i) {
    const dom = elements[i];

    portalOwners.set(dom, owner);
    mountedTreeNodes.add(dom);
    nodeRoot.set(dom, owner.root);
  }
}

// Full reconciliation after a portal mounted or patched its children
export function syncPortal(
  owner: PortalOwner,
  lastChildren: any,
  nextChildren: any,
): void {
  if (lastChildren !== null && lastChildren !== undefined) {
    const previous = collectRootElements(lastChildren);

    for (let i = 0; i < previous.length; ++i) {
      if (portalOwners.get(previous[i]) === owner) {
        portalOwners.delete(previous[i]);
      }
    }
  }
  claimRoots(collectRootElements(nextChildren), owner);
}

// A component replaced its own top-level node while rendered straight into a portal target
// container (for example a setState swapping a button for a div). The portal vNode is not
// patched in that case, so repair the claim of the boundary element(s) directly.
// findBoundaryOwner resolves the owner before the old node unmounts; the claim helpers apply
// it around the replacement.
export function findBoundaryOwner(
  lastVNode: any,
  parentDOM: Node,
): PortalOwner | null {
  const owners = containerOwners.get(parentDOM);

  if (owners === undefined) {
    return null;
  }
  // Descend through component and fragment wrappers to the element(s) placed in the container
  const boundaryDoms = collectRootElements(lastVNode);

  for (let i = 0; i < boundaryDoms.length; ++i) {
    const lastDom = boundaryDoms[i];
    const direct = portalOwners.get(lastDom);

    if (direct !== undefined) {
      return direct;
    }
    const lastRoot = nodeRoot.get(lastDom);

    if (lastRoot !== undefined) {
      for (const candidate of owners) {
        if (candidate.root === lastRoot) {
          return candidate;
        }
      }
    }
  }
  if (owners.size === 1) {
    return owners.values().next().value as PortalOwner;
  }
  return null;
}

export function releaseBoundaryRoot(
  owner: PortalOwner,
  lastVNode: any,
): void {
  const boundaryDoms = collectRootElements(lastVNode);

  for (let i = 0; i < boundaryDoms.length; ++i) {
    const lastDom = boundaryDoms[i];

    if (portalOwners.get(lastDom) === owner) {
      portalOwners.delete(lastDom);
    }
  }
}

export function claimBoundaryRoots(owner: PortalOwner, nextVNode: any): void {
  claimRoots(collectRootElements(nextVNode), owner);
}

// A portal vNode keeps its owner while patching; update the target container if it changed.
export function rehomePortal(
  owner: PortalOwner,
  nextVNode: object,
  nextContainer: Node,
): void {
  portalVNodeOwners.set(nextVNode, owner);
  if (owner.container !== nextContainer) {
    if (owner.container !== null) {
      removeContainerOwner(owner.container, owner);
    }
    owner.container = nextContainer;
    addContainerOwner(nextContainer, owner);
  }
}

export function disposePortal(vNode: any, children: any): void {
  const owner = portalVNodeOwners.get(vNode);

  if (owner === undefined) {
    return;
  }
  if (owner.container !== null) {
    removeContainerOwner(owner.container, owner);
  }
  if (owner.placeholder !== null) {
    placeholderOwners.delete(owner.placeholder);
  }
  const roots = collectRootElements(children);

  for (let i = 0; i < roots.length; ++i) {
    if (portalOwners.get(roots[i]) === owner) {
      portalOwners.delete(roots[i]);
    }
  }
  portalVNodeOwners.delete(vNode);
  owner.placeholder = null;
  owner.container = null;
}

// ----- logical ancestor walk ------------------------------------------------------------------

/*
 * Returns the next member of the synthetic propagation chain, or null at the render root.
 *
 * - A portal content root jumps to its source placeholder, never to the physical target
 *   container. Jumps that would leave the dispatch's own render root are refused, so a render()
 *   happening inside a handler cannot retarget the running dispatch to another root.
 * - Otherwise climb physical ancestors, skipping foreign (for example innerHTML) nodes until a
 *   mounted element of the same root is reached. A render root container or a portal target
 *   container is a boundary: the synthetic chain ends before the container owner's application.
 */
export function getLogicalParent(
  dom: Node,
  dispatchRoot: RootIdentity | null,
): Node | null {
  const owner = portalOwners.get(dom);

  if (owner !== undefined) {
    if (dispatchRoot !== null && owner.root !== dispatchRoot) {
      return null;
    }
    return owner.placeholder;
  }

  let parent: Node | null = dom.parentNode;

  while (parent !== null) {
    if (mountedTreeNodes.has(parent)) {
      if (
        dispatchRoot !== null &&
        nodeRoot.get(parent) !== dispatchRoot
      ) {
        return null;
      }
      return parent;
    }
    // A render root or a portal target is a boundary. A nested portal's placeholder that a
    // fragment placed directly in a target jumps through its enclosing portal; a normal node
    // stops here so the container owner's application never joins the chain.
    if (rootContainers.has(parent) || containerOwners.has(parent)) {
      const placeholderOwner = placeholderOwners.get(dom);

      if (
        placeholderOwner !== undefined &&
        placeholderOwner.parentPortal !== null
      ) {
        if (
          dispatchRoot !== null &&
          placeholderOwner.root !== dispatchRoot
        ) {
          return null;
        }
        return placeholderOwner.parentPortal.placeholder;
      }
      return null;
    }
    // Foreign DOM (innerHTML and the like): keep climbing until a mounted node or a boundary
    parent = parent.parentNode;
  }
  return null;
}
