"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.patch = patch;
exports.patchSingleTextChild = patchSingleTextChild;
exports.patchElement = patchElement;
exports.updateClassComponent = updateClassComponent;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const implementation_1 = require("../core/implementation");
const mounting_1 = require("./mounting");
const unmounting_1 = require("./unmounting");
const common_1 = require("./utils/common");
const processElement_1 = require("./wrappers/processElement");
const props_1 = require("./props");
const componentUtil_1 = require("./utils/componentUtil");
const validate_1 = require("../core/validate");
const refs_1 = require("../core/refs");
const ancestry_1 = require("./events/ancestry");
function replaceWithNewNode(lastVNode, nextVNode, parentDOM, context, isSVG, lifecycle, animations) {
    // Resolve a portal boundary claim before the old node leaves, then re-apply it once the
    // replacement is mounted. This covers a component swapping its own top-level node, where
    // the portal vNode itself is never patched.
    const boundaryOwner = (0, ancestry_1.findBoundaryOwner)(lastVNode, parentDOM);
    if (boundaryOwner !== null) {
        (0, ancestry_1.releaseBoundaryRoot)(boundaryOwner, lastVNode);
    }
    (0, unmounting_1.unmount)(lastVNode, animations);
    if (boundaryOwner !== null) {
        // The replacement lands in another application's mounted host: keep the portal active so
        // the whole new subtree is stamped with the source render root, not the host's
        (0, ancestry_1.beginPortalMount)(boundaryOwner);
    }
    // One replaceChild, unless leave hooks inside lastVNode have to animate out before its removal
    if (nextVNode.flags & lastVNode.flags & inferno_vnode_flags_1.VNodeFlags.DOMRef &&
        animations.componentWillDisappear === null) {
        (0, mounting_1.mount)(nextVNode, null, context, isSVG, null, lifecycle, animations);
        // Single DOM operation, when we have dom references available
        (0, common_1.replaceChild)(parentDOM, nextVNode.dom, lastVNode.dom);
    }
    else {
        (0, mounting_1.mount)(nextVNode, parentDOM, context, isSVG, (0, common_1.findDOMFromVNode)(lastVNode, true), lifecycle, animations);
        (0, common_1.removeVNodeDOM)(lastVNode, parentDOM, animations);
    }
    if (boundaryOwner !== null) {
        (0, ancestry_1.endPortalMount)();
    }
    if (boundaryOwner !== null) {
        (0, ancestry_1.claimBoundaryRoots)(boundaryOwner, nextVNode);
    }
}
function patch(lastVNode, nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const nextFlags = (nextVNode.flags |= inferno_vnode_flags_1.VNodeFlags.InUse);
    if (
    // Normalized flag and the children shape bits are not part of the vNode type
    ((lastVNode.flags ^ nextFlags) & ~inferno_vnode_flags_1.VNodeFlags.IgnoredByPatch) !== 0 ||
        lastVNode.type !== nextVNode.type ||
        lastVNode.key !== nextVNode.key) {
        if (lastVNode.flags & inferno_vnode_flags_1.VNodeFlags.InUse) {
            replaceWithNewNode(lastVNode, nextVNode, parentDOM, context, isSVG, lifecycle, animations);
        }
        else {
            // Last vNode is not in use, it has crashed at application level. Just mount nextVNode and ignore last one
            (0, mounting_1.mount)(nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
        }
    }
    else if (nextFlags & inferno_vnode_flags_1.VNodeFlags.Element) {
        patchElement(lastVNode, nextVNode, context, isSVG, lifecycle, animations);
    }
    else if (nextFlags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
        patchClassComponent(lastVNode, nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else if (nextFlags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
        patchFunctionalComponent(lastVNode, nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else if (nextFlags & inferno_vnode_flags_1.VNodeFlags.Text) {
        patchText(lastVNode, nextVNode);
    }
    else if (nextFlags & inferno_vnode_flags_1.VNodeFlags.Fragment) {
        patchFragment(lastVNode, nextVNode, parentDOM, context, isSVG, lifecycle, animations);
    }
    else {
        patchPortal(lastVNode, nextVNode, context, lifecycle, animations);
    }
}
function patchSingleTextChild(lastChildren, nextChildren, parentDOM) {
    if (lastChildren !== nextChildren) {
        if (lastChildren !== '') {
            parentDOM.firstChild.nodeValue = nextChildren;
        }
        else {
            (0, common_1.setTextContent)(parentDOM, nextChildren);
        }
    }
}
function patchContentEditableChildren(dom, nextChildren) {
    if (dom.textContent !== nextChildren) {
        dom.textContent = nextChildren;
    }
}
function patchFragment(lastVNode, nextVNode, parentDOM, context, isSVG, lifecycle, animations) {
    const lastChildren = lastVNode.children;
    let nextChildren = nextVNode.children;
    const lastChildFlags = lastVNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
    let nextChildFlags = nextVNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
    let nextNode = null;
    // When fragment is optimized for multiple children, check if there is no children and change flag to invalid
    // This is the only normalization always done, to keep optimization flags API same for fragments and regular elements
    if (nextChildFlags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren &&
        nextChildren.length === 0) {
        nextChildFlags = inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren;
        nextVNode.flags =
            (nextVNode.flags & inferno_vnode_flags_1.VNodeFlags.ClearChildFlags) | nextChildFlags;
        nextChildren = nextVNode.children = (0, implementation_1.createVoidVNode)();
    }
    const nextIsSingle = (nextChildFlags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0;
    if (nextIsSingle && (0, implementation_1.mustCloneVNode)(nextChildren, lastChildren)) {
        nextChildren = nextVNode.children = (0, implementation_1.directClone)(nextChildren);
    }
    if (lastChildFlags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
        const lastLen = lastChildren.length;
        // We need to know Fragment's edge node when
        if (
        // It uses keyed algorithm
        (lastChildFlags & inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren &&
            nextChildFlags & inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) ||
            // It transforms from many to single
            nextIsSingle ||
            // It will append more nodes
            (!nextIsSingle && nextChildren.length > lastLen)) {
            // When fragment has multiple children there is always at least one vNode
            nextNode = (0, common_1.findDOMFromVNode)(lastChildren[lastLen - 1], false)
                .nextSibling;
        }
    }
    patchChildren(lastChildFlags, nextChildFlags, lastChildren, nextChildren, parentDOM, context, isSVG, nextNode, lastVNode, lifecycle, animations);
}
function patchPortal(lastVNode, nextVNode, context, lifecycle, animations) {
    const lastContainer = lastVNode.ref;
    const nextContainer = nextVNode.ref;
    let nextChildren = nextVNode.children;
    const nextChildFlags = nextVNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
    const owner = (0, ancestry_1.getPortalOwner)(lastVNode);
    if (nextChildFlags === inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren &&
        (0, implementation_1.mustCloneVNode)(nextChildren, lastVNode.children)) {
        nextChildren = nextVNode.children = (0, implementation_1.directClone)(nextChildren);
    }
    // The same portal keeps its source owner across renders; a changed target container only
    // rehomes it, it never re-records a physical parent
    if (owner !== undefined) {
        (0, ancestry_1.rehomePortal)(owner, nextVNode, nextContainer);
        // Keep the portal active while reconciling so newly mounted children keep the portal's
        // render root even when the target container belongs to another application
        (0, ancestry_1.beginPortalMount)(owner);
    }
    patchChildren(lastVNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask, nextChildFlags, lastVNode.children, nextChildren, lastContainer, context, false, null, lastVNode, lifecycle, animations);
    if (owner !== undefined) {
        (0, ancestry_1.endPortalMount)();
    }
    nextVNode.dom = lastVNode.dom;
    if (lastContainer !== nextContainer && !(0, inferno_shared_1.isInvalid)(nextChildren)) {
        (0, common_1.appendVNodeDOM)(nextChildren, nextContainer);
        if (common_1.activeMoveAnimations !== null) {
            common_1.activeMoveAnimations.reparent(nextChildren, nextContainer);
        }
    }
    // Rebuild the portal boundary claims from the reconciled tree, so added, removed, replaced
    // or fragment roots all keep pointing back at this portal's source placeholder
    if (owner !== undefined) {
        (0, ancestry_1.syncPortal)(owner, lastVNode.children, nextChildren);
    }
}
function patchElement(lastVNode, nextVNode, context, isSVG, lifecycle, animations) {
    const dom = (nextVNode.dom = lastVNode.dom);
    let lastChildren = lastVNode.children;
    let lastChildFlags = lastVNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
    // The move hooks of a keyed list measure its items before anything changes, props included.
    // The local test goes first, so that optimized code reads the variable only for keyed lists, and
    // a bundler that knows the variable stays null removes both.
    if (lastChildFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) {
        if (common_1.activeMoveAnimations !== null) {
            common_1.activeMoveAnimations.prepare(lastVNode, nextVNode, dom, animations);
        }
    }
    const lastProps = lastVNode.props;
    const nextProps = nextVNode.props;
    const nextFlags = nextVNode.flags;
    let isFormElement = false;
    let hasControlledValue = false;
    let nextPropsOrEmpty;
    isSVG = isSVG || (nextFlags & inferno_vnode_flags_1.VNodeFlags.SvgElement) > 0;
    // inlined patchProps  -- starts --
    if (lastProps !== nextProps) {
        const lastPropsOrEmpty = lastProps || common_1.EMPTY_OBJ;
        nextPropsOrEmpty = nextProps || common_1.EMPTY_OBJ;
        if (nextPropsOrEmpty !== common_1.EMPTY_OBJ) {
            isFormElement = (nextFlags & inferno_vnode_flags_1.VNodeFlags.FormElement) > 0;
            if (isFormElement) {
                hasControlledValue = (0, processElement_1.isControlledFormElement)(nextPropsOrEmpty);
            }
            for (const prop in nextPropsOrEmpty) {
                const lastValue = lastPropsOrEmpty[prop];
                const nextValue = nextPropsOrEmpty[prop];
                if (lastValue !== nextValue) {
                    if ((0, props_1.patchProp)(prop, lastValue, nextValue, dom, isSVG, hasControlledValue, lastVNode)) {
                        // Keep the reusable vNode intact after innerHTML unmounts its children.
                        lastChildren = null;
                        lastChildFlags = inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
                    }
                }
            }
        }
        if (lastPropsOrEmpty !== common_1.EMPTY_OBJ) {
            for (const prop in lastPropsOrEmpty) {
                if ((0, inferno_shared_1.isNullOrUndef)(nextPropsOrEmpty[prop]) &&
                    !(0, inferno_shared_1.isNullOrUndef)(lastPropsOrEmpty[prop])) {
                    if ((0, props_1.patchProp)(prop, lastPropsOrEmpty[prop], null, dom, isSVG, hasControlledValue, lastVNode)) {
                        lastChildren = null;
                        lastChildFlags = inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
                    }
                }
            }
        }
    }
    let nextChildren = nextVNode.children;
    const nextClassName = nextVNode.className;
    // inlined patchProps  -- ends --
    if (lastVNode.className !== nextClassName) {
        if ((0, inferno_shared_1.isNullOrUndef)(nextClassName)) {
            dom.removeAttribute('class');
        }
        else if (isSVG) {
            dom.setAttribute('class', nextClassName);
        }
        else {
            dom.className = nextClassName;
        }
    }
    if (process.env.NODE_ENV !== 'production') {
        (0, validate_1.validateKeys)(nextVNode);
    }
    if (nextFlags & inferno_vnode_flags_1.VNodeFlags.ContentEditable) {
        patchContentEditableChildren(dom, nextChildren);
    }
    else {
        const nextChildFlags = nextFlags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
        if (nextChildFlags === inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren &&
            (0, implementation_1.mustCloneVNode)(nextChildren, lastChildren)) {
            nextChildren = nextVNode.children = (0, implementation_1.directClone)(nextChildren);
        }
        patchChildren(lastChildFlags, nextChildFlags, lastChildren, nextChildren, dom, context, isSVG && nextVNode.type !== 'foreignObject', null, lastVNode, lifecycle, animations);
    }
    if (isFormElement) {
        (0, processElement_1.processElement)(nextFlags, nextVNode, dom, nextPropsOrEmpty, false, hasControlledValue);
    }
    const nextRef = nextVNode.ref;
    const lastRef = lastVNode.ref;
    if (lastRef !== nextRef) {
        (0, refs_1.unmountRef)(lastRef);
        (0, refs_1.mountRef)(nextRef, dom, lifecycle);
    }
}
function replaceOneVNodeWithMultipleVNodes(lastChildren, nextChildren, parentDOM, context, isSVG, lifecycle, animations) {
    (0, unmounting_1.unmount)(lastChildren, animations);
    (0, mounting_1.mountArrayChildren)(nextChildren, parentDOM, context, isSVG, (0, common_1.findDOMFromVNode)(lastChildren, true), lifecycle, animations);
    (0, common_1.removeVNodeDOM)(lastChildren, parentDOM, animations);
}
function commonChildrenSwitch(lastChildren, nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations, parentVNode, nextChildFlags, lastChildFlags) {
    const lastLength = lastChildren.length | 0;
    const nextLength = nextChildren.length | 0;
    // Fast path's for both algorithms
    if (lastLength === 0) {
        if (nextLength > 0) {
            (0, mounting_1.mountArrayChildren)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
        }
    }
    else if (nextLength === 0) {
        (0, unmounting_1.removeAllChildren)(parentDOM, parentVNode, lastChildren, animations);
    }
    else if (nextChildFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren &&
        lastChildFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) {
        patchKeyedChildren(lastChildren, nextChildren, parentDOM, context, isSVG, lastLength, nextLength, nextNode, parentVNode, lifecycle, animations);
    }
    else {
        patchNonKeyedChildren(lastChildren, nextChildren, parentDOM, context, isSVG, lastLength, nextLength, nextNode, lifecycle, animations);
    }
}
function patchChildren(lastChildFlags, nextChildFlags, lastChildren, nextChildren, parentDOM, context, isSVG, nextNode, parentVNode, lifecycle, animations) {
    switch (lastChildFlags) {
        case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
            switch (nextChildFlags) {
                case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
                    patch(lastChildren, nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
                    (0, unmounting_1.remove)(lastChildren, parentDOM, animations);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
                    (0, unmounting_1.unmount)(lastChildren, common_1.NO_ANIMATIONS);
                    (0, common_1.setTextContent)(parentDOM, nextChildren);
                    break;
                default:
                    replaceOneVNodeWithMultipleVNodes(lastChildren, nextChildren, parentDOM, context, isSVG, lifecycle, animations);
                    break;
            }
            break;
        case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
            switch (nextChildFlags) {
                case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
                    (0, mounting_1.mount)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
                    (0, common_1.setTextContent)(parentDOM, nextChildren);
                    break;
                default:
                    (0, mounting_1.mountArrayChildren)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
            }
            break;
        case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
            switch (nextChildFlags) {
                case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
                    patchSingleTextChild(lastChildren, nextChildren, parentDOM);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
                    (0, common_1.setTextContent)(parentDOM, '');
                    (0, mounting_1.mount)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
                    (0, common_1.setTextContent)(parentDOM, '');
                    break;
                default:
                    (0, common_1.setTextContent)(parentDOM, '');
                    (0, mounting_1.mountArrayChildren)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
            }
            break;
        default:
            // A keyed fragment's move hooks measure its items before any of them change
            if (lastChildFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) {
                if (common_1.activeMoveAnimations !== null &&
                    (parentVNode.flags & inferno_vnode_flags_1.VNodeFlags.Fragment) !== 0) {
                    common_1.activeMoveAnimations.prepareFragment(parentVNode, nextChildFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren
                        ? nextChildren
                        : null, parentDOM, animations);
                }
            }
            switch (nextChildFlags) {
                case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
                    (0, unmounting_1.unmountAllChildren)(lastChildren, common_1.NO_ANIMATIONS);
                    (0, common_1.setTextContent)(parentDOM, nextChildren);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
                    (0, unmounting_1.removeAllChildren)(parentDOM, parentVNode, lastChildren, animations);
                    (0, mounting_1.mount)(nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations);
                    break;
                case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
                    (0, unmounting_1.removeAllChildren)(parentDOM, parentVNode, lastChildren, animations);
                    break;
                default:
                    commonChildrenSwitch(lastChildren, nextChildren, parentDOM, context, isSVG, nextNode, lifecycle, animations, parentVNode, nextChildFlags, lastChildFlags);
                    break;
            }
            break;
    }
}
function createDidUpdate(instance, lastProps, lastState, snapshot, lifecycle) {
    lifecycle.push(() => {
        instance.componentDidUpdate(lastProps, lastState, snapshot);
    });
}
function updateClassComponent(instance, nextState, nextProps, parentDOM, context, isSVG, force, nextNode, lifecycle, animations) {
    const lastState = instance.state;
    const lastProps = instance.props;
    const usesNewAPI = Boolean(instance.$N);
    const hasSCU = (0, inferno_shared_1.isFunction)(instance.shouldComponentUpdate);
    if (usesNewAPI) {
        nextState = (0, common_1.createDerivedState)(instance, nextProps, nextState !== lastState ? { ...lastState, ...nextState } : nextState);
    }
    if (force ||
        !hasSCU ||
        (hasSCU && instance.shouldComponentUpdate(nextProps, nextState, context))) {
        if (!usesNewAPI && (0, inferno_shared_1.isFunction)(instance.componentWillUpdate)) {
            instance.componentWillUpdate(nextProps, nextState, context);
        }
        instance.props = nextProps;
        instance.state = nextState;
        instance.context = context;
        let snapshot = null;
        const nextInput = (0, componentUtil_1.renderNewInput)(instance, nextProps, context, instance.$LI);
        if (usesNewAPI && (0, inferno_shared_1.isFunction)(instance.getSnapshotBeforeUpdate)) {
            snapshot = instance.getSnapshotBeforeUpdate(lastProps, lastState);
        }
        patch(instance.$LI, nextInput, parentDOM, instance.$CX, isSVG, nextNode, lifecycle, animations);
        // Don't update Last input, until patch has been successfully executed
        instance.$LI = nextInput;
        if ((0, inferno_shared_1.isFunction)(instance.componentDidUpdate)) {
            createDidUpdate(instance, lastProps, lastState, snapshot, lifecycle);
        }
    }
    else {
        instance.props = nextProps;
        instance.state = nextState;
        instance.context = context;
    }
}
function patchClassComponent(lastVNode, nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const instance = (nextVNode.children = lastVNode.children);
    // If Component has crashed, ignore it to stay functional
    if ((0, inferno_shared_1.isNull)(instance)) {
        return;
    }
    instance.$L = lifecycle;
    const nextProps = nextVNode.props || common_1.EMPTY_OBJ;
    const nextRef = nextVNode.ref;
    const lastRef = lastVNode.ref;
    let nextState = instance.state;
    if (!instance.$N) {
        if ((0, inferno_shared_1.isFunction)(instance.componentWillReceiveProps)) {
            instance.$BR = true;
            instance.componentWillReceiveProps(nextProps, context);
            // If instance component was removed during its own update do nothing.
            if (instance.$UN) {
                return;
            }
            instance.$BR = false;
        }
        if (!(0, inferno_shared_1.isNull)(instance.$PS)) {
            nextState = { ...nextState, ...instance.$PS };
            instance.$PS = null;
        }
    }
    updateClassComponent(instance, nextState, nextProps, parentDOM, context, isSVG, false, nextNode, lifecycle, animations);
    if (lastRef !== nextRef) {
        (0, refs_1.unmountRef)(lastRef);
        (0, refs_1.mountRef)(nextRef, instance, lifecycle);
    }
}
function patchFunctionalComponent(lastVNode, nextVNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const nextProps = nextVNode.props || common_1.EMPTY_OBJ;
    const nextRef = nextVNode.ref;
    const lastProps = lastVNode.props;
    const nextHooksDefined = !(0, inferno_shared_1.isNullOrUndef)(nextRef);
    const lastInput = lastVNode.children;
    if (nextHooksDefined) {
        // A move hook that a patch adds is counted; one that a patch removes is not, which only keeps
        // inferno-animation active
        if (common_1.moveAnimations !== null && (0, inferno_shared_1.isFunction)(nextRef.onComponentWillMove)) {
            (0, common_1.updateMoveHooks)(lastVNode, nextVNode);
        }
        if ((0, inferno_shared_1.isFunction)(nextRef.onComponentShouldUpdate) &&
            !nextRef.onComponentShouldUpdate(lastProps, nextProps)) {
            nextVNode.children = lastInput;
            return;
        }
        if ((0, inferno_shared_1.isFunction)(nextRef.onComponentWillUpdate)) {
            nextRef.onComponentWillUpdate(lastProps, nextProps);
        }
    }
    const nextInput = (0, implementation_1.normalizeRoot)((0, componentUtil_1.renderFunctionalComponent)(nextVNode, context), lastInput);
    patch(lastInput, nextInput, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    nextVNode.children = nextInput;
    if (nextHooksDefined && (0, inferno_shared_1.isFunction)(nextRef.onComponentDidUpdate)) {
        nextRef.onComponentDidUpdate(lastProps, nextProps);
    }
}
function patchText(lastVNode, nextVNode) {
    const nextText = nextVNode.children;
    const dom = (nextVNode.dom = lastVNode.dom);
    if (nextText !== lastVNode.children) {
        dom.nodeValue = nextText;
    }
}
// Patching does not change last children, so that vNodes can be rendered again.
// When patching throws, last children are updated to vNodes that were patched already, so the next render continues from the current DOM.
function syncLastChildren(lastChildren, nextChildren, start, end) {
    const lastLength = lastChildren.length;
    const nextLength = nextChildren.length;
    for (let i = 0; i < start; ++i) {
        lastChildren[i] = nextChildren[i];
    }
    for (let i = 1; i <= end; ++i) {
        lastChildren[lastLength - i] = nextChildren[nextLength - i];
    }
}
function patchNonKeyedChildren(lastChildren, nextChildren, dom, context, isSVG, lastChildrenLength, nextChildrenLength, nextNode, lifecycle, animations) {
    const commonLength = lastChildrenLength > nextChildrenLength
        ? nextChildrenLength
        : lastChildrenLength;
    let i = 0;
    let nextChild;
    let lastChild;
    try {
        for (; i < commonLength; ++i) {
            nextChild = nextChildren[i];
            lastChild = lastChildren[i];
            if ((0, implementation_1.mustCloneVNode)(nextChild, lastChild)) {
                nextChild = nextChildren[i] = (0, implementation_1.directClone)(nextChild);
            }
            patch(lastChild, nextChild, dom, context, isSVG, nextNode, lifecycle, animations);
        }
        if (lastChildrenLength < nextChildrenLength) {
            for (i = commonLength; i < nextChildrenLength; ++i) {
                nextChild = nextChildren[i];
                if ((0, implementation_1.mustCloneVNode)(nextChild, null)) {
                    nextChild = nextChildren[i] = (0, implementation_1.directClone)(nextChild);
                }
                (0, mounting_1.mount)(nextChild, dom, context, isSVG, nextNode, lifecycle, animations);
            }
        }
        else if (lastChildrenLength > nextChildrenLength) {
            for (i = commonLength; i < lastChildrenLength; ++i) {
                (0, unmounting_1.remove)(lastChildren[i], dom, animations);
            }
        }
    }
    catch (e) {
        syncLastChildren(lastChildren, nextChildren, i < commonLength ? i : commonLength, 0);
        throw e;
    }
}
function patchKeyedChildren(a, b, dom, context, isSVG, aLength, bLength, outerEdge, parentVNode, lifecycle, animations) {
    let aEnd = aLength - 1;
    let bEnd = bLength - 1;
    let j = 0;
    let aNode = a[j];
    let bNode = b[j];
    let nextPos;
    let nextNode;
    // Count of vNodes patched at the beginning and at the end
    let synced = 0;
    let syncedEnd = 0;
    try {
        // Step 1
        outer: {
            // Sync nodes with the same key at the beginning.
            while (aNode.key === bNode.key) {
                if ((0, implementation_1.mustCloneVNode)(bNode, aNode)) {
                    b[j] = bNode = (0, implementation_1.directClone)(bNode);
                }
                patch(aNode, bNode, dom, context, isSVG, outerEdge, lifecycle, animations);
                synced = ++j;
                if (j > aEnd || j > bEnd) {
                    break outer;
                }
                aNode = a[j];
                bNode = b[j];
            }
            aNode = a[aEnd];
            bNode = b[bEnd];
            // Sync nodes with the same key at the end.
            while (aNode.key === bNode.key) {
                if ((0, implementation_1.mustCloneVNode)(bNode, aNode)) {
                    b[bEnd] = bNode = (0, implementation_1.directClone)(bNode);
                }
                patch(aNode, bNode, dom, context, isSVG, outerEdge, lifecycle, animations);
                syncedEnd++;
                aEnd--;
                bEnd--;
                if (j > aEnd || j > bEnd) {
                    break outer;
                }
                aNode = a[aEnd];
                bNode = b[bEnd];
            }
        }
        if (j > aEnd) {
            if (j <= bEnd) {
                nextPos = bEnd + 1;
                nextNode =
                    nextPos < bLength ? (0, common_1.findDOMFromVNode)(b[nextPos], true) : outerEdge;
                while (j <= bEnd) {
                    bNode = b[j];
                    if ((0, implementation_1.mustCloneVNode)(bNode, null)) {
                        b[j] = bNode = (0, implementation_1.directClone)(bNode);
                    }
                    ++j;
                    (0, mounting_1.mount)(bNode, dom, context, isSVG, nextNode, lifecycle, animations);
                }
            }
        }
        else if (j > bEnd) {
            while (j <= aEnd) {
                (0, unmounting_1.remove)(a[j++], dom, animations);
            }
        }
        else {
            patchKeyedChildrenComplex(a, b, context, aLength, bLength, aEnd, bEnd, j, dom, isSVG, outerEdge, parentVNode, lifecycle, animations);
        }
    }
    catch (e) {
        syncLastChildren(a, b, synced, syncedEnd);
        throw e;
    }
}
function patchKeyedChildrenComplex(a, b, context, aLength, bLength, aEnd, bEnd, j, dom, isSVG, outerEdge, parentVNode, lifecycle, animations) {
    let aNode;
    let bNode;
    // eslint-disable-next-line no-useless-assignment
    let nextPos = 0;
    // eslint-disable-next-line no-useless-assignment
    let i = 0;
    let aStart = j;
    const bStart = j;
    const aLeft = aEnd - j + 1;
    const bLeft = bEnd - j + 1;
    const sources = new Int32Array(bLeft + 1);
    // Keep track if it is possible to remove whole DOM using textContent = '';
    let canRemoveWholeContent = aLeft === aLength;
    let moved = false;
    let pos = 0;
    let patched = 0;
    try {
        // When sizes are small, just loop them through
        if (bLength < 4 || (aLeft | bLeft) < 32) {
            for (i = aStart; i <= aEnd; ++i) {
                aNode = a[i];
                if (patched < bLeft) {
                    for (j = bStart; j <= bEnd; j++) {
                        bNode = b[j];
                        if (aNode.key === bNode.key) {
                            if (canRemoveWholeContent) {
                                canRemoveWholeContent = false;
                                while (aStart < i) {
                                    (0, unmounting_1.remove)(a[aStart++], dom, animations);
                                }
                            }
                            if (pos > j) {
                                moved = true;
                            }
                            else {
                                pos = j;
                            }
                            if ((0, implementation_1.mustCloneVNode)(bNode, aNode)) {
                                b[j] = bNode = (0, implementation_1.directClone)(bNode);
                            }
                            patch(aNode, bNode, dom, context, isSVG, outerEdge, lifecycle, animations);
                            sources[j - bStart] = i + 1;
                            ++patched;
                            break;
                        }
                    }
                    if (!canRemoveWholeContent && j > bEnd) {
                        (0, unmounting_1.remove)(aNode, dom, animations);
                    }
                }
                else if (!canRemoveWholeContent) {
                    (0, unmounting_1.remove)(aNode, dom, animations);
                }
            }
        }
        else {
            const keyIndex = new Map();
            // Map keys by their index
            for (i = bStart; i <= bEnd; ++i) {
                keyIndex.set(b[i].key, i);
            }
            // Try to patch same keys
            for (i = aStart; i <= aEnd; ++i) {
                aNode = a[i];
                if (patched < bLeft) {
                    j = keyIndex.get(aNode.key);
                    if (j !== void 0) {
                        if (canRemoveWholeContent) {
                            canRemoveWholeContent = false;
                            while (i > aStart) {
                                (0, unmounting_1.remove)(a[aStart++], dom, animations);
                            }
                        }
                        if (pos > j) {
                            moved = true;
                        }
                        else {
                            pos = j;
                        }
                        bNode = b[j];
                        if ((0, implementation_1.mustCloneVNode)(bNode, aNode)) {
                            b[j] = bNode = (0, implementation_1.directClone)(bNode);
                        }
                        patch(aNode, bNode, dom, context, isSVG, outerEdge, lifecycle, animations);
                        sources[j - bStart] = i + 1;
                        ++patched;
                    }
                    else if (!canRemoveWholeContent) {
                        (0, unmounting_1.remove)(aNode, dom, animations);
                    }
                }
                else if (!canRemoveWholeContent) {
                    (0, unmounting_1.remove)(aNode, dom, animations);
                }
            }
        }
        // fast-path: if nothing patched remove all old and add all new
        if (canRemoveWholeContent) {
            (0, unmounting_1.removeAllChildren)(dom, parentVNode, a, animations);
            (0, mounting_1.mountArrayChildren)(b, dom, context, isSVG, outerEdge, lifecycle, animations);
        }
        else if (moved) {
            const seq = lisAlgorithm(sources);
            j = seq.length - 1;
            for (i = bLeft - 1; i >= 0; i--) {
                if (sources[i] === 0) {
                    pos = i + bStart;
                    bNode = b[pos];
                    if ((0, implementation_1.mustCloneVNode)(bNode, null)) {
                        b[pos] = bNode = (0, implementation_1.directClone)(bNode);
                    }
                    nextPos = pos + 1;
                    (0, mounting_1.mount)(bNode, dom, context, isSVG, nextPos < bLength ? (0, common_1.findDOMFromVNode)(b[nextPos], true) : outerEdge, lifecycle, animations);
                }
                else if (j < 0 || i !== seq[j]) {
                    pos = i + bStart;
                    bNode = b[pos];
                    nextPos = pos + 1;
                    // --- the DOM-node is moved by a call to insertAppend
                    (0, common_1.moveVNodeDOM)(bNode, dom, nextPos < bLength ? (0, common_1.findDOMFromVNode)(b[nextPos], true) : outerEdge);
                }
                else {
                    j--;
                }
            }
        }
        else if (patched !== bLeft) {
            // when patched count doesn't match b length we need to insert those new ones
            // loop backwards so we can use insertBefore
            for (i = bLeft - 1; i >= 0; i--) {
                if (sources[i] === 0) {
                    pos = i + bStart;
                    bNode = b[pos];
                    if ((0, implementation_1.mustCloneVNode)(bNode, null)) {
                        b[pos] = bNode = (0, implementation_1.directClone)(bNode);
                    }
                    nextPos = pos + 1;
                    (0, mounting_1.mount)(bNode, dom, context, isSVG, nextPos < bLength ? (0, common_1.findDOMFromVNode)(b[nextPos], true) : outerEdge, lifecycle, animations);
                }
            }
        }
    }
    catch (error) {
        for (let k = 0; k < bLeft; k++) {
            if (sources[k] !== 0)
                a[sources[k] - 1] = b[k + bStart];
        }
        throw error;
    }
}
let result;
let p;
let maxLen = 0;
// https://en.wikipedia.org/wiki/Longest_increasing_subsequence
function lisAlgorithm(arr) {
    // Assigning number here tells JIT that these variables are numbers
    /* eslint-disable no-useless-assignment */
    let arrI = 0;
    let i = 0;
    let j = 0;
    let k = 0;
    let u = 0;
    let v = 0;
    let c = 0;
    const len = arr.length;
    /* eslint-enable no-useless-assignment */
    if (len > maxLen) {
        maxLen = len;
        result = new Int32Array(len);
        p = new Int32Array(len);
    }
    for (; i < len; ++i) {
        arrI = arr[i];
        if (arrI !== 0) {
            j = result[k];
            if (arr[j] < arrI) {
                p[i] = j;
                result[++k] = i;
                continue;
            }
            u = 0;
            v = k;
            while (u < v) {
                c = (u + v) >> 1;
                if (arr[result[c]] < arrI) {
                    u = c + 1;
                }
                else {
                    v = c;
                }
            }
            if (arrI < arr[result[u]]) {
                if (u > 0) {
                    p[i] = result[u - 1];
                }
                result[u] = i;
            }
        }
    }
    u = k + 1;
    const seq = new Int32Array(u);
    v = result[u - 1];
    while (u-- > 0) {
        seq[u] = v;
        v = p[v];
        result[u] = 0;
    }
    return seq;
}
