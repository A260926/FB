"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.registerRoot = registerRoot;
exports.unregisterRoot = unregisterRoot;
exports.markMountedElement = markMountedElement;
exports.unmarkElement = unmarkElement;
exports.getDispatchRoot = getDispatchRoot;
exports.beginPortalMount = beginPortalMount;
exports.endPortalMount = endPortalMount;
exports.createPortalOwner = createPortalOwner;
exports.getPortalOwner = getPortalOwner;
exports.collectRootElements = collectRootElements;
exports.syncPortal = syncPortal;
exports.findBoundaryOwner = findBoundaryOwner;
exports.releaseBoundaryRoot = releaseBoundaryRoot;
exports.claimBoundaryRoots = claimBoundaryRoots;
exports.rehomePortal = rehomePortal;
exports.disposePortal = disposePortal;
exports.getLogicalParent = getLogicalParent;
const inferno_vnode_flags_1 = require("../../../inferno-vnode-flags/index.js");
const mountedTreeNodes = new WeakSet();
const nodeRoot = new WeakMap();
const portalOwners = new WeakMap();
const placeholderOwners = new WeakMap();
const portalVNodeOwners = new WeakMap();
const rootContainers = new Map();
const containerOwners = new Map();
// Portals whose subtree is currently mounting, innermost last. Nested portals stack.
const portalStack = [];
// ----- render root registration ---------------------------------------------------------------
function registerRoot(container) {
    let root = rootContainers.get(container);
    if (root === undefined) {
        root = { tag: Symbol('render-root') };
        rootContainers.set(container, root);
    }
    return root;
}
function unregisterRoot(container) {
    rootContainers.delete(container);
}
function findRootForDom(dom) {
    let node = dom;
    while (node !== null) {
        const root = nodeRoot.get(node);
        if (root !== undefined) {
            return root;
        }
        if (rootContainers.has(node)) {
            return rootContainers.get(node);
        }
        node = node.parentNode;
    }
    return null;
}
// ----- mounted element bookkeeping ------------------------------------------------------------
function markMountedElement(dom, parentDOM) {
    mountedTreeNodes.add(dom);
    let root;
    if (portalStack.length > 0) {
        // Everything mounted inside an active portal belongs to that portal's render root, even
        // when its target container is itself a mounted element of another application. Without
        // this precedence the container owner's root would leak into the portal subtree.
        root = portalStack[portalStack.length - 1].root;
    }
    else {
        root = parentDOM === null ? undefined : nodeRoot.get(parentDOM);
        if (root === undefined && parentDOM !== null) {
            if (rootContainers.has(parentDOM)) {
                root = rootContainers.get(parentDOM);
            }
            else {
                root = findRootForDom(parentDOM) ?? undefined;
            }
        }
    }
    if (root !== null && root !== undefined) {
        nodeRoot.set(dom, root);
    }
}
function unmarkElement(dom) {
    mountedTreeNodes.delete(dom);
    nodeRoot.delete(dom);
    portalOwners.delete(dom);
}
// The render root a dispatch started in
function getDispatchRoot(dom) {
    const direct = nodeRoot.get(dom);
    if (direct !== undefined) {
        return direct;
    }
    // Text and other non-element targets take the root of their nearest mounted element
    return findRootForDom(dom);
}
// ----- portal registration --------------------------------------------------------------------
function beginPortalMount(owner) {
    portalStack.push(owner);
}
function endPortalMount() {
    portalStack.pop();
}
function addContainerOwner(container, owner) {
    let owners = containerOwners.get(container);
    if (owners === undefined) {
        owners = new Set();
        containerOwners.set(container, owners);
    }
    owners.add(owner);
}
function removeContainerOwner(container, owner) {
    const owners = containerOwners.get(container);
    if (owners !== undefined) {
        owners.delete(owner);
        if (owners.size === 0) {
            containerOwners.delete(container);
        }
    }
}
function createPortalOwner(vNode, placeholder, container, sourceParentDOM) {
    const active = portalStack[portalStack.length - 1];
    const root = active !== undefined
        ? active.root
        : findRootForDom(sourceParentDOM);
    const owner = {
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
function getPortalOwner(vNode) {
    return portalVNodeOwners.get(vNode);
}
// Collects the Element nodes a vNode places directly into its parent DOM container, descending
// through components and fragments the same way the DOM placement helpers do.
function collectRootElements(vNode, out = []) {
    let v = vNode;
    while (v !== null && v !== undefined) {
        const flags = v.flags;
        if (flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            if (v.dom !== null && v.dom !== undefined) {
                out.push(v.dom);
            }
            return out;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.Text) {
            // Text nodes cannot carry delegated handlers and are not chain members
            return out;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.Portal) {
            // Its output lives in another container and is owned by that portal's owner
            return out;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
            v = v.children.$LI;
            continue;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
            v = v.children;
            continue;
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.Fragment) {
            if (flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) {
                v = v.children;
                continue;
            }
            const children = v.children;
            for (let i = 0; i < children.length; ++i) {
                collectRootElements(children[i], out);
            }
            return out;
        }
        return out;
    }
    return out;
}
function claimRoots(elements, owner) {
    for (let i = 0; i < elements.length; ++i) {
        const dom = elements[i];
        portalOwners.set(dom, owner);
        mountedTreeNodes.add(dom);
        nodeRoot.set(dom, owner.root);
    }
}
// Full reconciliation after a portal mounted or patched its children
function syncPortal(owner, lastChildren, nextChildren) {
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
function findBoundaryOwner(lastVNode, parentDOM) {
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
        return owners.values().next().value;
    }
    return null;
}
function releaseBoundaryRoot(owner, lastVNode) {
    const boundaryDoms = collectRootElements(lastVNode);
    for (let i = 0; i < boundaryDoms.length; ++i) {
        const lastDom = boundaryDoms[i];
        if (portalOwners.get(lastDom) === owner) {
            portalOwners.delete(lastDom);
        }
    }
}
function claimBoundaryRoots(owner, nextVNode) {
    claimRoots(collectRootElements(nextVNode), owner);
}
// A portal vNode keeps its owner while patching; update the target container if it changed.
function rehomePortal(owner, nextVNode, nextContainer) {
    portalVNodeOwners.set(nextVNode, owner);
    if (owner.container !== nextContainer) {
        if (owner.container !== null) {
            removeContainerOwner(owner.container, owner);
        }
        owner.container = nextContainer;
        addContainerOwner(nextContainer, owner);
    }
}
function disposePortal(vNode, children) {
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
function getLogicalParent(dom, dispatchRoot) {
    const owner = portalOwners.get(dom);
    if (owner !== undefined) {
        if (dispatchRoot !== null && owner.root !== dispatchRoot) {
            return null;
        }
        return owner.placeholder;
    }
    let parent = dom.parentNode;
    while (parent !== null) {
        if (mountedTreeNodes.has(parent)) {
            if (dispatchRoot !== null &&
                nodeRoot.get(parent) !== dispatchRoot) {
                return null;
            }
            return parent;
        }
        // A render root or a portal target is a boundary. A nested portal's placeholder that a
        // fragment placed directly in a target jumps through its enclosing portal; a normal node
        // stops here so the container owner's application never joins the chain.
        if (rootContainers.has(parent) || containerOwners.has(parent)) {
            const placeholderOwner = placeholderOwners.get(dom);
            if (placeholderOwner !== undefined &&
                placeholderOwner.parentPortal !== null) {
                if (dispatchRoot !== null &&
                    placeholderOwner.root !== dispatchRoot) {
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
