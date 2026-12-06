"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.newVNode = newVNode;
exports.createVNode = createVNode;
exports.newComponentVNode = newComponentVNode;
exports.createComponentVNode = createComponentVNode;
exports.newTextVNode = newTextVNode;
exports.createTextVNode = createTextVNode;
exports.newFragment = newFragment;
exports.createFragment = createFragment;
exports.normalizeProps = normalizeProps;
exports.directClone = directClone;
exports.mustCloneVNode = mustCloneVNode;
exports.createVoidVNode = createVoidVNode;
exports.createPortal = createPortal;
exports._normalizeVNodes = _normalizeVNodes;
exports.getFlagsForElementVnode = getFlagsForElementVnode;
exports.normalizeChildren = normalizeChildren;
exports.normalizeRoot = normalizeRoot;
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const inferno_shared_1 = require("../../inferno-shared/index.js");
const validate_1 = require("./validate");
const common_1 = require("./../DOM/utils/common");
const keyPrefix = '$';
// Index keys are shared, so comparing a normalized key to the same index key is a reference check
const indexKeys = [];
function getIndexKey(index) {
    let key = indexKeys[index];
    if (key === void 0) {
        key = indexKeys[index] = keyPrefix + index;
    }
    return key;
}
function V(children, className, flags, key, props, ref, type) {
    this.children = children;
    this.className = className;
    this.dom = null;
    this.flags = flags;
    this.key = key === void 0 ? null : key;
    this.props = props === void 0 ? null : props;
    this.ref = ref === void 0 ? null : ref;
    this.type = type;
}
// The child bits are packed in the flags, flags without a child bit have unknown children that get normalized
function newVNode(flags, type, className, children, props, key, ref) {
    if (process.env.NODE_ENV !== 'production') {
        if (flags & inferno_vnode_flags_1.VNodeFlags.Component) {
            (0, inferno_shared_1.throwError)('Creating Component vNodes using newVNode is not allowed. Use Inferno.newComponentVNode method.');
        }
    }
    const vNode = new V(children, className, flags, key, props, ref, type);
    if (common_1.options.createVNode) {
        common_1.options.createVNode(vNode);
    }
    const hasUnknownChildren = (flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask) === 0;
    if (hasUnknownChildren) {
        normalizeChildren(vNode, vNode.children);
    }
    if (process.env.NODE_ENV !== 'production') {
        if (!hasUnknownChildren) {
            (0, validate_1.validateChildFlags)(vNode);
        }
        (0, validate_1.validateVNodeElementChildren)(vNode);
    }
    return vNode;
}
/**
 * @deprecated Use newVNode, its flags include the child bit: `VNodeFlags.HasTextChildren` for `ChildFlags.HasTextChildren` and so on.
 */
function createVNode(flags, type, className, children, childFlags, props, key, ref) {
    return newVNode(
    // The flags can be copied from another vNode (cloneVNode does), its children and validation do not apply
    (flags & inferno_vnode_flags_1.VNodeFlags.ClearOnCopy) | (0, common_1.childFlagsToBit)(childFlags), type, className, children, props, key, ref);
}
function mergeDefaultHooks(flags, type, ref) {
    if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentClass) {
        return ref;
    }
    const defaultHooks = (flags & inferno_vnode_flags_1.VNodeFlags.ForwardRef ? type.render : type)
        .defaultHooks;
    if ((0, inferno_shared_1.isNullOrUndef)(defaultHooks)) {
        return ref;
    }
    if ((0, inferno_shared_1.isNullOrUndef)(ref)) {
        return defaultHooks;
    }
    return (0, common_1.mergeUnsetProperties)(ref, defaultHooks);
}
function mergeDefaultProps(flags, type, props) {
    // set default props
    const defaultProps = (flags & inferno_vnode_flags_1.VNodeFlags.ForwardRef ? type.render : type)
        .defaultProps;
    if ((0, inferno_shared_1.isNullOrUndef)(defaultProps)) {
        return props;
    }
    if ((0, inferno_shared_1.isNullOrUndef)(props)) {
        return { ...defaultProps };
    }
    return (0, common_1.mergeUnsetProperties)(props, defaultProps);
}
function resolveComponentFlags(type) {
    if (type.prototype?.render) {
        return inferno_vnode_flags_1.VNodeFlags.ComponentClass | inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
    }
    if (type.render) {
        return inferno_vnode_flags_1.VNodeFlags.ForwardRefComponent | inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
    }
    return inferno_vnode_flags_1.VNodeFlags.ComponentFunction | inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
}
// Flags of a known component type are kept as they are, they include VNodeFlags.HasInvalidChildren
function newComponentVNode(flags, type, props, key, ref) {
    if (process.env.NODE_ENV !== 'production') {
        if ((flags & inferno_vnode_flags_1.VNodeFlags.HtmlElement) !== 0) {
            (0, inferno_shared_1.throwError)('Creating element vNodes using newComponentVNode is not allowed. Use Inferno.newVNode method.');
        }
        if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentKnown) !== 0 &&
            (flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask) !== inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren) {
            (0, inferno_shared_1.throwError)('newComponentVNode flags of a known component type must have VNodeFlags.HasInvalidChildren as their only child bit.');
        }
    }
    if ((flags & inferno_vnode_flags_1.VNodeFlags.ComponentKnown) === 0) {
        flags = resolveComponentFlags(type);
    }
    const vNode = new V(null, null, flags, key, mergeDefaultProps(flags, type, props), mergeDefaultHooks(flags, type, ref), type);
    if ((0, inferno_shared_1.isFunction)(common_1.options.createVNode)) {
        common_1.options.createVNode(vNode);
    }
    return vNode;
}
/**
 * @deprecated Use newComponentVNode, its flags of a known component type include `VNodeFlags.HasInvalidChildren`.
 */
function createComponentVNode(flags, type, props, key, ref) {
    return newComponentVNode(
    // The flags can be copied from another vNode (inferno-router Switch does), its validation does not apply
    (flags & inferno_vnode_flags_1.VNodeFlags.ClearOnCopy) | inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren, type, props, key, ref);
}
function newTextVNode(text, key) {
    return new V((0, inferno_shared_1.isInvalid)(text) ? '' : text, null, inferno_vnode_flags_1.VNodeFlags.Text | inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren, key, null, null, null);
}
/**
 * @deprecated Use newTextVNode, it takes the same arguments.
 */
function createTextVNode(text, key) {
    return newTextVNode(text, key);
}
// The flags are VNodeFlags.Fragment and the child bit, a fragment without a child bit has unknown children
function newFragment(flags, children, key) {
    if (process.env.NODE_ENV !== 'production') {
        if ((flags & inferno_vnode_flags_1.VNodeFlags.Fragment) === 0) {
            (0, inferno_shared_1.throwError)('newFragment flags must include VNodeFlags.Fragment.');
        }
    }
    const fragment = newVNode(flags, inferno_vnode_flags_1.VNodeFlags.Fragment, null, children, null, key, null);
    flags = fragment.flags;
    switch (flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask) {
        case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
            fragment.children = createVoidVNode();
            fragment.flags =
                (flags & inferno_vnode_flags_1.VNodeFlags.ClearChildFlags) | inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren;
            break;
        case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
            fragment.children = [newTextVNode(children)];
            fragment.flags =
                (flags & inferno_vnode_flags_1.VNodeFlags.ClearChildFlags) | inferno_vnode_flags_1.VNodeFlags.HasNonKeyedChildren;
            break;
        default:
            break;
    }
    return fragment;
}
/**
 * @deprecated Use newFragment, its flags are `VNodeFlags.Fragment` and the child bit, `VNodeFlags.HasTextChildren` for `ChildFlags.HasTextChildren` and so on.
 */
function createFragment(children, childFlags, key) {
    return newFragment(inferno_vnode_flags_1.VNodeFlags.Fragment | (0, common_1.childFlagsToBit)(childFlags), children, key);
}
function normalizeProps(vNode) {
    const props = vNode.props;
    if (props) {
        const flags = vNode.flags;
        if (flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            if (props.children !== void 0 && (0, inferno_shared_1.isNullOrUndef)(vNode.children)) {
                normalizeChildren(vNode, props.children);
            }
            if (props.className !== void 0) {
                if ((0, inferno_shared_1.isNullOrUndef)(vNode.className)) {
                    vNode.className = props.className || null;
                }
                props.className = undefined;
            }
        }
        if (props.key !== void 0) {
            vNode.key = props.key;
            props.key = undefined;
        }
        if (props.ref !== void 0) {
            if (flags & inferno_vnode_flags_1.VNodeFlags.ForwardRef) {
                // The ref is forwarded as is. vNode.ref holds the hooks given as props and the defaultHooks,
                // they are added to the ref the same way mergeDefaultHooks adds the defaultHooks.
                vNode.ref =
                    (0, inferno_shared_1.isNullOrUndef)(props.ref) || (0, inferno_shared_1.isNullOrUndef)(vNode.ref)
                        ? (props.ref ?? vNode.ref)
                        : (0, common_1.mergeUnsetProperties)(props.ref, vNode.ref);
            }
            else if (flags & inferno_vnode_flags_1.VNodeFlags.ComponentFunction) {
                vNode.ref = { ...vNode.ref, ...props.ref };
            }
            else {
                vNode.ref = props.ref;
            }
            props.ref = undefined;
        }
    }
    return vNode;
}
/*
 * Fragment is different from normal vNode,
 * because when it needs to be cloned we need to clone its children too
 * But not normalize, because otherwise those possibly get KEY and re-mount
 */
function cloneFragment(vNodeToClone) {
    const oldChildren = vNodeToClone.children;
    const flags = vNodeToClone.flags;
    return newFragment(inferno_vnode_flags_1.VNodeFlags.Fragment | (flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask), (flags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) !== 0
        ? directClone(oldChildren)
        : oldChildren.map(directClone), vNodeToClone.key);
}
function directClone(vNodeToClone) {
    // The clone is not mounted yet, and development validates it again
    const flags = vNodeToClone.flags & inferno_vnode_flags_1.VNodeFlags.ClearOnClone;
    let props = vNodeToClone.props;
    if (flags & inferno_vnode_flags_1.VNodeFlags.Component) {
        if (!(0, inferno_shared_1.isNull)(props)) {
            const propsToClone = props;
            props = {};
            for (const key in propsToClone) {
                props[key] = propsToClone[key];
            }
        }
    }
    if ((flags & inferno_vnode_flags_1.VNodeFlags.Fragment) === 0) {
        let children = vNodeToClone.children;
        // Mounting and patching write clones into the children array, so the clone needs its own array
        if (flags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
            children = children.slice();
        }
        return new V(children, vNodeToClone.className, flags, vNodeToClone.key, props, vNodeToClone.ref, vNodeToClone.type);
    }
    return cloneFragment(vNodeToClone);
}
/*
 * vNode can be referenced outside of render and passed to Inferno again,
 * but it holds the state of its mounted position, so it can be mounted only once.
 * lastVNode is the vNode previously mounted in the same position, or null when mounting.
 * When they are the same, vNode can be patched against itself.
 */
function mustCloneVNode(vNode, lastVNode) {
    return (vNode.flags & inferno_vnode_flags_1.VNodeFlags.InUse) !== 0 && vNode !== lastVNode;
}
function createVoidVNode() {
    return newTextVNode('', null);
}
function createPortal(children, container) {
    const normalizedRoot = normalizeRoot(children);
    // No child bit, the children are normalized
    return newVNode(inferno_vnode_flags_1.VNodeFlags.Portal, inferno_vnode_flags_1.VNodeFlags.Portal, null, normalizedRoot, null, normalizedRoot.key, container);
}
function _normalizeVNodes(nodes, result, index, currentKey) {
    for (const len = nodes.length; index < len; index++) {
        let n = nodes[index];
        if (!(0, inferno_shared_1.isInvalid)(n)) {
            const newKey = currentKey + keyPrefix + index;
            if ((0, inferno_shared_1.isArray)(n)) {
                _normalizeVNodes(n, result, 0, newKey);
            }
            else {
                if ((0, inferno_shared_1.isStringOrNumber)(n)) {
                    n = newTextVNode(n, newKey);
                }
                else {
                    if (process.env.NODE_ENV !== 'production') {
                        (0, validate_1.throwIfObjectIsNotVNode)(n);
                    }
                    const oldKey = n.key;
                    const isPrefixedKey = (0, inferno_shared_1.isString)(oldKey) && oldKey[0] === keyPrefix;
                    let nextKey = oldKey;
                    if (!isPrefixedKey) {
                        if ((0, inferno_shared_1.isNull)(oldKey)) {
                            nextKey = newKey;
                        }
                        else {
                            nextKey = currentKey + oldKey;
                        }
                    }
                    else if (oldKey.substring(0, currentKey.length) !== currentKey) {
                        nextKey = currentKey + oldKey;
                    }
                    // Key of a vNode used elsewhere must not change, placing the vNode clones it when it is mounted
                    if (nextKey !== oldKey) {
                        if (n.flags & inferno_vnode_flags_1.VNodeFlags.InUseOrNormalized || isPrefixedKey) {
                            n = directClone(n);
                        }
                        n.key = nextKey;
                    }
                    n.flags |= inferno_vnode_flags_1.VNodeFlags.Normalized;
                }
                result.push(n);
            }
        }
    }
}
function getFlagsForElementVnode(type) {
    switch (type) {
        case 'svg':
            return inferno_vnode_flags_1.VNodeFlags.SvgElement;
        case 'input':
            return inferno_vnode_flags_1.VNodeFlags.InputElement;
        case 'select':
            return inferno_vnode_flags_1.VNodeFlags.SelectElement;
        case 'textarea':
            return inferno_vnode_flags_1.VNodeFlags.TextareaElement;
        // @ts-expect-error Fragment is special case
        case common_1.Fragment:
            return inferno_vnode_flags_1.VNodeFlags.Fragment;
        default:
            return inferno_vnode_flags_1.VNodeFlags.HtmlElement;
    }
}
function normalizeChildren(vNode, children) {
    let newChildren;
    let newChildFlags = inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
    // Don't change children to match strict equal (===) true in patching
    if ((0, inferno_shared_1.isInvalid)(children)) {
        newChildren = children;
    }
    else if ((0, inferno_shared_1.isStringOrNumber)(children)) {
        newChildFlags = inferno_vnode_flags_1.VNodeFlags.HasTextChildren;
        newChildren = children;
    }
    else if ((0, inferno_shared_1.isArray)(children)) {
        const len = children.length;
        for (let i = 0; i < len; ++i) {
            let n = children[i];
            if ((0, inferno_shared_1.isInvalid)(n) || (0, inferno_shared_1.isArray)(n)) {
                newChildren = newChildren || children.slice(0, i);
                _normalizeVNodes(children, newChildren, i, '');
                break;
            }
            else if ((0, inferno_shared_1.isStringOrNumber)(n)) {
                newChildren = newChildren || children.slice(0, i);
                newChildren.push(newTextVNode(n, getIndexKey(i)));
            }
            else {
                if (process.env.NODE_ENV !== 'production') {
                    (0, validate_1.throwIfObjectIsNotVNode)(n);
                }
                const key = n.key;
                const flags = n.flags;
                const isOwned = (flags & inferno_vnode_flags_1.VNodeFlags.InUseOrNormalized) > 0;
                const isNullKey = (0, inferno_shared_1.isNull)(key);
                const isPrefixed = (0, inferno_shared_1.isString)(key) && key[0] === keyPrefix;
                // Owned vNodes are copied to new array, so each parent has its own children array
                if (isOwned || isNullKey || isPrefixed) {
                    newChildren = newChildren || children.slice(0, i);
                    const nextKey = isNullKey || isPrefixed ? getIndexKey(i) : key;
                    // Key of a vNode used elsewhere must not change, placing the vNode clones it when it is mounted
                    if (nextKey !== key) {
                        if (isOwned || isPrefixed) {
                            n = directClone(n);
                        }
                        n.key = nextKey;
                    }
                    newChildren.push(n);
                }
                else if (newChildren) {
                    newChildren.push(n);
                }
                n.flags |= inferno_vnode_flags_1.VNodeFlags.Normalized;
            }
        }
        newChildren = newChildren || children;
        if (newChildren.length === 0) {
            newChildFlags = inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren;
        }
        else {
            newChildFlags = inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren;
        }
    }
    else {
        // Single child keeps its key, placing the vNode clones it when it is mounted
        newChildren = children;
        newChildren.flags |= inferno_vnode_flags_1.VNodeFlags.Normalized;
        newChildFlags = inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren;
    }
    vNode.children = newChildren;
    vNode.flags = (vNode.flags & inferno_vnode_flags_1.VNodeFlags.ClearChildFlags) | newChildFlags;
    return vNode;
}
function normalizeRoot(input, lastInput) {
    if ((0, inferno_shared_1.isInvalid)(input) || (0, inferno_shared_1.isStringOrNumber)(input)) {
        return newTextVNode(input, null);
    }
    if ((0, inferno_shared_1.isArray)(input)) {
        return newFragment(inferno_vnode_flags_1.VNodeFlags.Fragment, input, null);
    }
    return mustCloneVNode(input, lastInput) ? directClone(input) : input;
}
