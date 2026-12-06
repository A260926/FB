"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.remove = remove;
exports.unmount = unmount;
exports.unmountAllChildren = unmountAllChildren;
exports.clearDOM = clearDOM;
exports.removeAllChildren = removeAllChildren;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const delegation_1 = require("./events/delegation");
const ancestry_1 = require("./events/ancestry");
const common_1 = require("./utils/common");
const refs_1 = require("../core/refs");
function remove(vNode, parentDOM, animations) {
    unmount(vNode, animations);
    (0, common_1.removeVNodeDOM)(vNode, parentDOM, animations);
}
function unmount(vNode, animations) {
    const flags = vNode.flags;
    const children = vNode.children;
    let ref;
    if ((flags & inferno_vnode_flags_1.VNodeFlags.Element) !== 0) {
        ref = vNode.ref;
        (0, refs_1.unmountRef)(ref);
        // Delegated handlers come from props, and the bits of $EV are the ones the element registered.
        // Elements without props skip the read from the DOM node.
        if (!(0, inferno_shared_1.isNull)(vNode.props)) {
            const dom = vNode.dom;
            const bits = dom.$EV;
            if (bits) {
                (0, delegation_1.unmountSyntheticEvents)(dom, bits);
            }
        }
        // Drop logical ownership: an unmounted node re-inserted by foreign code must not resolve
        // back to this tree anymore
        (0, ancestry_1.unmarkElement)(vNode.dom);
        if (flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
            if (flags & inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) {
                if (common_1.activeMoveAnimations !== null) {
                    common_1.activeMoveAnimations.unmountList(vNode);
                }
            }
            unmountAllChildren(children, animations);
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) {
            unmount(children, animations);
        }
    }
    else if (children) {
        if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
            if ((0, inferno_shared_1.isFunction)(children.componentWillUnmount)) {
                // TODO: Possible entrypoint
                children.componentWillUnmount();
            }
            // A component that animates its own removal does not let its children animate. Inside such a
            // component animations is NO_ANIMATIONS, and its hook does not run either.
            let childAnimations = animations;
            if ((0, inferno_shared_1.isFunction)(children.componentWillDisappear) &&
                animations !== common_1.NO_ANIMATIONS) {
                childAnimations = common_1.NO_ANIMATIONS;
                addDisappearAnimationHook(animations, children, (0, common_1.findElementFromVNode)(children.$LI), flags, undefined);
            }
            if (common_1.activeMoveAnimations !== null &&
                (0, inferno_shared_1.isFunction)(children.componentWillMove)) {
                common_1.activeMoveAnimations.unmountClass(children);
            }
            (0, refs_1.unmountRef)(vNode.ref);
            children.$UN = true;
            unmount(children.$LI, childAnimations);
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
            // If we have a onComponentWillDisappear on this component, block children from animating
            let childAnimations = animations;
            ref = vNode.ref;
            if (!(0, inferno_shared_1.isNullOrUndef)(ref)) {
                let domEl;
                if ((0, inferno_shared_1.isFunction)(ref.onComponentWillUnmount)) {
                    domEl = (0, common_1.findDOMFromVNode)(vNode, true);
                    ref.onComponentWillUnmount(domEl, vNode.props || common_1.EMPTY_OBJ);
                }
                if ((0, inferno_shared_1.isFunction)(ref.onComponentWillDisappear) &&
                    animations !== common_1.NO_ANIMATIONS) {
                    childAnimations = common_1.NO_ANIMATIONS;
                    domEl = (0, common_1.findElementFromVNode)(vNode);
                    addDisappearAnimationHook(animations, ref, domEl, flags, vNode.props);
                }
                if (common_1.activeMoveAnimations !== null &&
                    (0, inferno_shared_1.isFunction)(ref.onComponentWillMove)) {
                    common_1.activeMoveAnimations.updateHooks(ref, null);
                }
            }
            unmount(children, childAnimations);
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.Portal) {
            // Release the portal's source-tree links before its content is torn down
            (0, ancestry_1.disposePortal)(vNode, children);
            remove(children, vNode.ref, animations);
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.Fragment) {
            if (flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
                if (common_1.activeMoveAnimations !== null &&
                    (flags & inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) !== 0) {
                    common_1.activeMoveAnimations.unmountList(vNode);
                }
                unmountAllChildren(children, animations);
            }
            else {
                unmount(children, animations);
            }
        }
    }
}
function unmountAllChildren(children, animations) {
    for (let i = 0, len = children.length; i < len; ++i) {
        const child = children[i];
        unmount(child, animations);
    }
}
function createClearAllCallback(children, parentDOM) {
    return (0, common_1.deferRemoval)(parentDOM, () => {
        // We need to remove children one by one because elements can be added during animation
        if (parentDOM) {
            for (let i = 0, len = children.length; i < len; ++i) {
                const vNode = children[i];
                (0, common_1.clearVNodeDOM)(vNode, parentDOM, true);
            }
        }
    });
}
function clearDOM(parentDOM, children, animations) {
    const hooks = animations.componentWillDisappear;
    if (hooks !== null) {
        // The leave hooks queued while unmounting children belong to this removal.
        // Wait until animations are finished before removing actual dom nodes
        // Be aware that the element could be removed by a later operation
        animations.componentWillDisappear = null;
        (0, common_1.callAllAnimationHooks)(hooks, createClearAllCallback(children, parentDOM));
    }
    else {
        // Optimization for clearing dom
        parentDOM.textContent = '';
    }
}
function removeAllChildren(dom, vNode, children, animations) {
    unmountAllChildren(children, animations);
    if (vNode.flags & inferno_vnode_flags_1.VNodeFlags.Fragment) {
        (0, common_1.removeVNodeDOM)(vNode, dom, animations);
    }
    else {
        clearDOM(dom, children, animations);
    }
}
// Only add animations to queue in browser
function addDisappearAnimationHook(animations, instanceOrRef, dom, flags, props) {
    if (dom === null)
        return;
    const queue = animations.componentWillDisappear ||
        (animations.componentWillDisappear = []);
    // @ts-expect-error TODO: Here is something weird check this behavior
    queue.push((callback) => {
        if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
            instanceOrRef.componentWillDisappear(dom, callback);
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
            instanceOrRef.onComponentWillDisappear(dom, props, callback);
        }
    });
}
