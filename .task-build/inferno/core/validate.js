"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.validateVNodeElementChildren = validateVNodeElementChildren;
exports.validateKeys = validateKeys;
exports.validateChildFlags = validateChildFlags;
exports.throwIfObjectIsNotVNode = throwIfObjectIsNotVNode;
const inferno_shared_1 = require("../../inferno-shared/index.js");
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const common_1 = require("../DOM/utils/common");
function getTagName(input) {
    let tagName;
    if ((0, inferno_shared_1.isArray)(input)) {
        const arrayText = input.length > 3
            ? input.slice(0, 3).toString() + ',...'
            : input.toString();
        tagName = 'Array(' + arrayText + ')';
    }
    else if ((0, inferno_shared_1.isStringOrNumber)(input)) {
        tagName = 'Text(' + input + ')';
    }
    else if ((0, inferno_shared_1.isInvalid)(input)) {
        tagName = 'InvalidVNode(' + input + ')';
    }
    else {
        const flags = input?.flags;
        if (!(0, inferno_shared_1.isNumber)(flags)) {
            try {
                tagName = `Object(${JSON.stringify(input)})`;
            }
            catch {
                tagName = `Object(${String(input)})`;
            }
            return '>> ' + tagName + '\n';
        }
        if (flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            tagName = `<${input.type}${input.className ? ' class="' + input.className + '"' : ''}>`;
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.Text) {
            tagName = `Text(${input.children})`;
        }
        else if (flags & inferno_vnode_flags_1.VNodeFlags.Portal) {
            tagName = `Portal*`;
        }
        else {
            tagName = `<${(0, common_1.getComponentName)(input.type)} />`;
        }
    }
    return '>> ' + tagName + '\n';
}
function DEV_VALIDATE_KEYS(vNodeTree, parentFlags) {
    if ((parentFlags & inferno_vnode_flags_1.VNodeFlags.HasNonKeyedChildren) !== 0) {
        return null;
    }
    // No prototype: keys like "toString" are not found before they are added
    const foundKeys = Object.create(null);
    const forceKeyed = (parentFlags & inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) !== 0;
    let foundKeyCount = 0;
    for (let i = 0, len = vNodeTree.length; i < len; ++i) {
        const childNode = vNodeTree[i];
        if ((0, inferno_shared_1.isArray)(childNode)) {
            return ('Encountered ARRAY in mount, array must be flattened, or normalize used. Location: \n' +
                getTagName(childNode));
        }
        if ((0, inferno_shared_1.isInvalid)(childNode)) {
            if (forceKeyed) {
                return ('Encountered invalid node when preparing to keyed algorithm. Location: \n' +
                    getTagName(childNode));
            }
            else if (foundKeyCount !== 0) {
                return ('Encountered invalid node with mixed keys. Location: \n' +
                    getTagName(childNode));
            }
            continue;
        }
        if (typeof childNode === 'object') {
            const flags = childNode.flags;
            if (flags & inferno_vnode_flags_1.VNodeFlags.Validated) {
                continue;
            }
            // Other objects are reported by the checks below, they don't get a flags property
            if ((0, inferno_shared_1.isNumber)(flags)) {
                childNode.flags = flags | inferno_vnode_flags_1.VNodeFlags.Validated;
            }
        }
        // Key can be undefined, null too. But typescript complains for no real reason
        const key = childNode.key;
        if (!(0, inferno_shared_1.isNullOrUndef)(key) && !(0, inferno_shared_1.isStringOrNumber)(key)) {
            return ('Encountered child vNode where key property is not string or number. Location: \n' +
                getTagName(childNode));
        }
        const children = childNode.children;
        const childNodeFlags = childNode.flags;
        if (!(0, inferno_shared_1.isInvalid)(children)) {
            let val;
            if (childNodeFlags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
                val = DEV_VALIDATE_KEYS(children, childNodeFlags);
            }
            else if (childNodeFlags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) {
                val = DEV_VALIDATE_KEYS([children], childNodeFlags);
            }
            if (val) {
                val += getTagName(childNode);
                return val;
            }
        }
        if (forceKeyed && (0, inferno_shared_1.isNullOrUndef)(key)) {
            return ('Encountered child without key during keyed algorithm. If this error points to Array make sure children is flat list. Location: \n' +
                getTagName(childNode));
        }
        else if ((0, inferno_shared_1.isNullOrUndef)(key)) {
            if (foundKeyCount !== 0) {
                return ('Encountered children with key missing. Location: \n' +
                    getTagName(childNode));
            }
            continue;
        }
        if (foundKeys[key]) {
            return ('Encountered two children with same key: {' +
                key +
                '}. Location: \n' +
                getTagName(childNode));
        }
        foundKeys[key] = true;
        foundKeyCount++;
    }
    return null;
}
function validateVNodeElementChildren(vNode) {
    if (process.env.NODE_ENV !== 'production') {
        if (vNode.flags & inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren) {
            return;
        }
        if (vNode.flags & inferno_vnode_flags_1.VNodeFlags.InputElement) {
            (0, inferno_shared_1.throwError)("input elements can't have children.");
        }
        if (vNode.flags & inferno_vnode_flags_1.VNodeFlags.TextareaElement) {
            (0, inferno_shared_1.throwError)("textarea elements can't have children.");
        }
        if (vNode.flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            const tag = vNode.type.toLowerCase();
            switch (tag) {
                case 'media':
                case 'area':
                case 'base':
                case 'br':
                case 'col':
                case 'command':
                case 'embed':
                case 'hr':
                case 'img':
                case 'input':
                case 'keygen':
                case 'link':
                case 'meta':
                case 'param':
                case 'source':
                case 'track':
                case 'wbr':
                    (0, inferno_shared_1.throwError)(`${tag} elements can't have children.`);
                    break;
                default:
                    break;
            }
        }
    }
}
function validateKeys(vNode) {
    if (process.env.NODE_ENV !== 'production') {
        // Checks if there is any key missing or duplicate keys
        if ((vNode.flags & inferno_vnode_flags_1.VNodeFlags.Validated) === 0 &&
            vNode.children &&
            vNode.flags & inferno_vnode_flags_1.VNodeFlags.Element) {
            const error = DEV_VALIDATE_KEYS((0, inferno_shared_1.isArray)(vNode.children) ? vNode.children : [vNode.children], vNode.flags);
            if (error) {
                (0, inferno_shared_1.throwError)(error + getTagName(vNode));
            }
        }
        vNode.flags |= inferno_vnode_flags_1.VNodeFlags.Validated;
    }
}
function validateChildFlags(vNode) {
    if (process.env.NODE_ENV === 'production') {
        return;
    }
    const childFlags = vNode.flags & inferno_vnode_flags_1.VNodeFlags.ChildFlagsMask;
    const children = vNode.children;
    const parentTag = getTagName(vNode);
    switch (childFlags) {
        case inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren:
            return;
        case inferno_vnode_flags_1.VNodeFlags.HasTextChildren:
            if ((0, inferno_shared_1.isStringOrNumber)(children)) {
                return;
            }
            if (children &&
                (0, inferno_shared_1.isNumber)(children.flags) &&
                children.flags & inferno_vnode_flags_1.VNodeFlags.Text) {
                (0, inferno_shared_1.throwError)(`ChildFlags.HasTextChildren expects children to be a bare string, not a Text VNode. Location: \n${getTagName(children)}${parentTag}`);
            }
            (0, inferno_shared_1.throwError)(`ChildFlags.HasTextChildren expects children to be a string. Location: \n${getTagName(children)}${parentTag}`);
            return;
        case inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren:
            if ((0, inferno_shared_1.isInvalid)(children) || (0, inferno_shared_1.isArray)(children) || (0, inferno_shared_1.isStringOrNumber)(children)) {
                (0, inferno_shared_1.throwError)(`ChildFlags.HasVNodeChildren expects children to be a VNode. Location: \n${getTagName(children)}${parentTag}`);
            }
            throwIfObjectIsNotVNode(children);
            return;
        case inferno_vnode_flags_1.VNodeFlags.HasNonKeyedChildren:
        case inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren: {
            const name = childFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren
                ? 'ChildFlags.HasKeyedChildren'
                : 'ChildFlags.HasNonKeyedChildren';
            if (!(0, inferno_shared_1.isArray)(children)) {
                (0, inferno_shared_1.throwError)(`${name} expects children to be an array of VNodes. Location: \n${getTagName(children)}${parentTag}`);
            }
            for (let i = 0; i < children.length; i++) {
                if (!(i in children)) {
                    (0, inferno_shared_1.throwError)(`${name} expects children to be a flat array without holes; found a hole at index ${i}. Location: \n${parentTag}`);
                }
                const child = children[i];
                if ((0, inferno_shared_1.isArray)(child)) {
                    (0, inferno_shared_1.throwError)(`${name} expects children to be a flat array; found a nested array at index ${i}. Location: \n${getTagName(child)}${parentTag}`);
                }
                if ((0, inferno_shared_1.isInvalid)(child)) {
                    (0, inferno_shared_1.throwError)(`${name} expects children to be VNodes; found invalid child at index ${i}. Location: \n${getTagName(child)}${parentTag}`);
                }
                if ((0, inferno_shared_1.isStringOrNumber)(child)) {
                    (0, inferno_shared_1.throwError)(`${name} expects children to be VNodes; found text at index ${i}. Location: \n${getTagName(child)}${parentTag}`);
                }
                throwIfObjectIsNotVNode(child);
                if (childFlags === inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren) {
                    if ((0, inferno_shared_1.isNullOrUndef)(child.key)) {
                        (0, inferno_shared_1.throwError)(`${name} expects all children to have keys; missing key at index ${i}. Location: \n${getTagName(child)}${parentTag}`);
                    }
                }
            }
            return;
        }
        default: {
            // A vNode with unknown children has no child bit and is normalized instead of validated
            const names = [];
            const bits = [
                [inferno_vnode_flags_1.VNodeFlags.HasInvalidChildren, 'HasInvalidChildren'],
                [inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren, 'HasVNodeChildren'],
                [inferno_vnode_flags_1.VNodeFlags.HasNonKeyedChildren, 'HasNonKeyedChildren'],
                [inferno_vnode_flags_1.VNodeFlags.HasKeyedChildren, 'HasKeyedChildren'],
                [inferno_vnode_flags_1.VNodeFlags.HasTextChildren, 'HasTextChildren'],
            ];
            for (let i = 0, len = bits.length; i < len; ++i) {
                if (childFlags & bits[i][0]) {
                    names.push('VNodeFlags.' + bits[i][1]);
                }
            }
            (0, inferno_shared_1.throwError)(`VNode flags must have exactly one child bit, they have ${names.join(' | ')}. Location: \n${parentTag}`);
        }
    }
}
function throwIfObjectIsNotVNode(input) {
    if (!(0, inferno_shared_1.isNumber)(input.flags)) {
        (0, inferno_shared_1.throwError)(`normalization received an object that's not a valid VNode, you should stringify it first or fix createVNode flags. Object: "${JSON.stringify(input)}".`);
    }
}
