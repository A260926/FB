"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.mount = mount;
exports.mountText = mountText;
exports.mountElement = mountElement;
exports.mountArrayChildren = mountArrayChildren;
exports.mountClassComponent = mountClassComponent;
exports.mountFunctionalComponent = mountFunctionalComponent;
exports.mountClassComponentCallbacks = mountClassComponentCallbacks;
exports.mountFunctionalComponentCallbacks = mountFunctionalComponentCallbacks;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const implementation_1 = require("../core/implementation");
const common_1 = require("./utils/common");
const props_1 = require("./props");
const componentUtil_1 = require("./utils/componentUtil");
const validate_1 = require("../core/validate");
const refs_1 = require("../core/refs");
const ancestry_1 = require("./events/ancestry");
function mount(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const flags = (vNode.flags |= inferno_vnode_flags_1.VNodeFlags.InUse);
    if ((flags & inferno_vnode_flags_1.VNodeFlags.Element) !== 0) {
        mountElement(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) !== 0) {
        mountClassComponent(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
        mountFunctionalComponent(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else if (flags & inferno_vnode_flags_1.VNodeFlags.Text) {
        mountText(vNode, parentDOM, nextNode);
    }
    else if (flags & inferno_vnode_flags_1.VNodeFlags.Fragment) {
        mountFragment(vNode, context, parentDOM, isSVG, nextNode, lifecycle, animations);
    }
    else if (flags & inferno_vnode_flags_1.VNodeFlags.Portal) {
        mountPortal(vNode, context, parentDOM, nextNode, lifecycle, animations);
    }
    else if (process.env.NODE_ENV !== 'production') {
        // Development validation, in production we don't need to throw because it crashes anyway
        if (typeof vNode === 'object') {
            (0, inferno_shared_1.throwError)(`mount() received an object that's not a valid VNode, you should stringify it first, fix createVNode flags or call normalizeChildren. Object: "${JSON.stringify(vNode)}".`);
        }
        else {
            (0, inferno_shared_1.throwError)(`mount() expects a valid VNode, instead it received an object with the type "${typeof vNode}".`);
        }
    }
}
function mountPortal(vNode, context, parentDOM, nextNode, lifecycle, animations) {
    let children = vNode.children;
    if ((0, implementation_1.mustCloneVNode)(children, null)) {
        vNode.children = children = (0, implementation_1.directClone)(children);
    }
    const placeHolderVNode = (0, implementation_1.createVoidVNode)();
    mountText(placeHolderVNode, parentDOM, nextNode);
    vNode.dom = placeHolderVNode.dom;
    // Logical ownership links the portal's target content back to this placeholder in the
    // source tree. It is created before the subtree mounts so nested portals inherit its root.
    const owner = (0, ancestry_1.createPortalOwner)(vNode, placeHolderVNode.dom, vNode.ref, parentDOM);
    (0, ancestry_1.beginPortalMount)(owner);
    mount(children, vNode.ref, context, false, null, lifecycle, animations);
    (0, ancestry_1.endPortalMount)();
    // Claim the boundary element(s) the portal places directly into its target container.
    (0, ancestry_1.syncPortal)(owner, null, children);
}
function mountFragment(vNode, context, parentDOM, isSVG, nextNode, lifecycle, animations) {
    let children = vNode.children;
    let flags = vNode.flags;
    // When fragment is optimized for multiple children, check if there is no children and change flag to invalid
    // This is the only normalization always done, to keep optimization flags API same for fragments and regular elements
    if (flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren && children.length === 0) {
        flags = vNode.flags =
            (flags & inferno_vnode_flags_1.VNodeFlags.ClearChildFlags) | inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren;
        children = vNode.children = (0, implementation_1.createVoidVNode)();
    }
    if ((flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0) {
        if ((0, implementation_1.mustCloneVNode)(children, null)) {
            vNode.children = children = (0, implementation_1.directClone)(children);
        }
        mount(children, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
    else {
        mountArrayChildren(children, parentDOM, context, isSVG, nextNode, lifecycle, animations);
    }
}
function mountText(vNode, parentDOM, nextNode) {
    const dom = (vNode.dom = document.createTextNode(vNode.children));
    if (!(0, inferno_shared_1.isNull)(parentDOM)) {
        (0, common_1.insertOrAppend)(parentDOM, dom, nextNode);
    }
}
function mountElement(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const flags = vNode.flags;
    const props = vNode.props;
    const className = vNode.className;
    const dom = (vNode.dom = (0, common_1.documentCreateElement)(vNode.type, (isSVG = isSVG || (flags & inferno_vnode_flags_1.VNodeFlags.SvgElement) > 0)));
    // Track the element and stamp its render root before the children mount, so descendants
    // resolve the same root even when they physically live inside a portal target container
    (0, ancestry_1.markMountedElement)(dom, parentDOM);
    let children = vNode.children;
    if (!(0, inferno_shared_1.isNullOrUndef)(className) && className !== '') {
        if (isSVG) {
            dom.setAttribute('class', className);
        }
        else {
            dom.className = className;
        }
    }
    if (process.env.NODE_ENV !== 'production') {
        (0, validate_1.validateKeys)(vNode);
    }
    if ((flags & inferno_vnode_flags_1.VNodeFlags.HasTextChildren) !== 0) {
        (0, common_1.setTextContent)(dom, children);
    }
    else if ((flags & inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren) === 0) {
        const childrenIsSVG = isSVG && vNode.type !== 'foreignObject';
        if ((flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0) {
            if ((0, implementation_1.mustCloneVNode)(children, null)) {
                vNode.children = children = (0, implementation_1.directClone)(children);
            }
            mount(children, dom, context, childrenIsSVG, null, lifecycle, animations);
        }
        else {
            // Keyed or non-keyed children, exactly one of the child bits is set
            mountArrayChildren(children, dom, context, childrenIsSVG, null, lifecycle, animations);
        }
    }
    // Props are set before the element enters the document: attribute changes on a connected element cost
    // style invalidation, and autofocus only works when the attribute is there on insertion.
    if (!(0, inferno_shared_1.isNull)(props)) {
        (0, props_1.mountProps)(vNode, flags, props, dom, isSVG);
    }
    if (!(0, inferno_shared_1.isNull)(parentDOM)) {
        (0, common_1.insertOrAppend)(parentDOM, dom, nextNode);
    }
    if (process.env.NODE_ENV !== 'production') {
        if ((0, inferno_shared_1.isString)(vNode.ref)) {
            (0, inferno_shared_1.throwError)('string "refs" are not supported in Inferno 1.0. Use callback ref or Inferno.createRef() API instead.');
        }
    }
    (0, refs_1.mountRef)(vNode.ref, dom, lifecycle);
}
function mountArrayChildren(children, dom, context, isSVG, nextNode, lifecycle, animations) {
    for (let i = 0; i < children.length; ++i) {
        let child = children[i];
        if ((0, implementation_1.mustCloneVNode)(child, null)) {
            children[i] = child = (0, implementation_1.directClone)(child);
        }
        mount(child, dom, context, isSVG, nextNode, lifecycle, animations);
    }
}
function mountClassComponent(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const instance = (0, componentUtil_1.createClassComponentInstance)(vNode, vNode.type, vNode.props || common_1.EMPTY_OBJ, context, isSVG, lifecycle);
    // A component that animates its own appearance does not let its children animate. Inside such a
    // component animations is NO_ANIMATIONS already, so childAnimations stays equal to it.
    let childAnimations = animations;
    if ((0, inferno_shared_1.isFunction)(instance.componentDidAppear)) {
        childAnimations = common_1.NO_ANIMATIONS;
    }
    mount(instance.$LI, parentDOM, instance.$CX, isSVG, nextNode, lifecycle, childAnimations);
    mountClassComponentCallbacks(vNode.ref, instance, lifecycle);
    if (childAnimations !== animations) {
        addAppearAnimationHookClass(animations, instance);
    }
}
function mountFunctionalComponent(vNode, parentDOM, context, isSVG, nextNode, lifecycle, animations) {
    const ref = vNode.ref;
    // A component that animates its own appearance does not let its children animate
    let childAnimations = animations;
    if (!(0, inferno_shared_1.isNullOrUndef)(ref) && (0, inferno_shared_1.isFunction)(ref.onComponentDidAppear)) {
        childAnimations = common_1.NO_ANIMATIONS;
    }
    mount((vNode.children = (0, implementation_1.normalizeRoot)((0, componentUtil_1.renderFunctionalComponent)(vNode, context))), parentDOM, context, isSVG, nextNode, lifecycle, childAnimations);
    mountFunctionalComponentCallbacks(vNode, lifecycle);
    if (childAnimations !== animations) {
        addAppearAnimationHookFunctional(animations, vNode);
    }
}
function createClassMountCallback(instance) {
    return () => {
        instance.componentDidMount();
        // A move hook assigned in componentDidMount still counts
        if (common_1.moveAnimations !== null && (0, inferno_shared_1.isFunction)(instance.componentWillMove)) {
            common_1.moveAnimations.mountClass(instance);
        }
    };
}
function addAppearAnimationHookClass(animations, instance) {
    const dom = (0, common_1.findElementFromVNode)(instance.$LI);
    if (dom !== null) {
        (animations.componentDidAppear || (animations.componentDidAppear = [])).push(() => {
            instance.componentDidAppear(dom);
        });
    }
}
function addAppearAnimationHookFunctional(animations, vNode) {
    const dom = (0, common_1.findElementFromVNode)(vNode);
    const ref = vNode.ref;
    const props = vNode.props;
    if (dom !== null) {
        (animations.componentDidAppear || (animations.componentDidAppear = [])).push(() => {
            ref.onComponentDidAppear(dom, props);
        });
    }
}
function mountClassComponentCallbacks(ref, instance, lifecycle) {
    if (common_1.moveAnimations !== null && (0, inferno_shared_1.isFunction)(instance.componentWillMove)) {
        common_1.moveAnimations.mountClass(instance);
    }
    (0, refs_1.mountRef)(ref, instance, lifecycle);
    if (process.env.NODE_ENV !== 'production') {
        if ((0, inferno_shared_1.isStringOrNumber)(ref)) {
            (0, inferno_shared_1.throwError)('string "refs" are not supported in Inferno 1.0. Use callback ref or Inferno.createRef() API instead.');
        }
        else if (!(0, inferno_shared_1.isNullOrUndef)(ref) &&
            typeof ref === 'object' &&
            ref.current === void 0) {
            (0, inferno_shared_1.throwError)('functional component lifecycle events are not supported on ES2015 class components.');
        }
    }
    if ((0, inferno_shared_1.isFunction)(instance.componentDidMount)) {
        lifecycle.push(createClassMountCallback(instance));
    }
}
function createOnMountCallback(ref, vNode) {
    return () => {
        ref.onComponentDidMount((0, common_1.findDOMFromVNode)(vNode, true), vNode.props || common_1.EMPTY_OBJ);
    };
}
function mountFunctionalComponentCallbacks(vNode, lifecycle) {
    const ref = vNode.ref;
    if (!(0, inferno_shared_1.isNullOrUndef)(ref)) {
        if (common_1.moveAnimations !== null && (0, inferno_shared_1.isFunction)(ref.onComponentWillMove)) {
            common_1.moveAnimations.updateHooks(null, ref);
        }
        (0, common_1.safeCall1)(ref.onComponentWillMount, vNode.props || common_1.EMPTY_OBJ);
        if ((0, inferno_shared_1.isFunction)(ref.onComponentDidMount)) {
            lifecycle.push(createOnMountCallback(ref, vNode));
        }
    }
}
