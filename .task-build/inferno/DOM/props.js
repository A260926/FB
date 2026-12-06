"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.patchEvent = patchEvent;
exports.patchProp = patchProp;
exports.mountProps = mountProps;
const constants_1 = require("./constants");
const inferno_shared_1 = require("../../inferno-shared/index.js");
const delegation_1 = require("./events/delegation");
const inferno_vnode_flags_1 = require("../../inferno-vnode-flags/index.js");
const innerHTML_1 = require("./utils/innerHTML");
const common_1 = require("./utils/common");
const processElement_1 = require("./wrappers/processElement");
const unmounting_1 = require("./unmounting");
const attachEvent_1 = require("./events/attachEvent");
const linkEvent_1 = require("./events/linkEvent");
function wrapLinkEvent(nextValue) {
    // This variable makes sure there is no "this" context in callback
    const ev = nextValue.event;
    return function (e) {
        ev(nextValue.data, e);
    };
}
function patchEvent(name, lastValue, nextValue, dom) {
    if ((0, linkEvent_1.isLinkEventObject)(nextValue)) {
        if ((0, common_1.isLastValueSameLinkEvent)(lastValue, nextValue)) {
            return;
        }
        nextValue = wrapLinkEvent(nextValue);
    }
    (0, attachEvent_1.attachEvent)(dom, (0, common_1.normalizeEventName)(name), nextValue);
}
// We are assuming here that we come from patchProp routine
// -nextAttrValue cannot be null or undefined
function patchStyle(lastAttrValue, nextAttrValue, dom) {
    if ((0, inferno_shared_1.isNullOrUndef)(nextAttrValue)) {
        dom.removeAttribute('style');
        return;
    }
    const domStyle = dom.style;
    let style;
    let value;
    if ((0, inferno_shared_1.isString)(nextAttrValue)) {
        domStyle.cssText = nextAttrValue;
        return;
    }
    if (!(0, inferno_shared_1.isNullOrUndef)(lastAttrValue) && !(0, inferno_shared_1.isString)(lastAttrValue)) {
        for (style in nextAttrValue) {
            // do not add a hasOwnProperty check here, it affects performance
            value = nextAttrValue[style];
            if (value !== lastAttrValue[style]) {
                domStyle.setProperty(style, value);
            }
        }
        for (style in lastAttrValue) {
            if ((0, inferno_shared_1.isNullOrUndef)(nextAttrValue[style])) {
                domStyle.removeProperty(style);
            }
        }
    }
    else {
        if ((0, inferno_shared_1.isString)(lastAttrValue)) {
            domStyle.cssText = '';
        }
        for (style in nextAttrValue) {
            value = nextAttrValue[style];
            domStyle.setProperty(style, value);
        }
    }
}
function patchDangerInnerHTML(lastValue, nextValue, lastVNode, dom) {
    const lastHtml = lastValue?.__html || '';
    const nextHtml = nextValue?.__html || '';
    if (lastHtml !== nextHtml) {
        if (!(0, inferno_shared_1.isNullOrUndef)(nextHtml) && !(0, innerHTML_1.isSameInnerHTML)(dom, nextHtml)) {
            if (!(0, inferno_shared_1.isNull)(lastVNode)) {
                const lastFlags = lastVNode.flags;
                // innerHTML replaces the children at once: their leave hooks have nothing to animate
                if (lastFlags & inferno_vnode_flags_1.VNodeFlags.MultipleChildren) {
                    (0, unmounting_1.unmountAllChildren)(lastVNode.children, common_1.NO_ANIMATIONS);
                }
                else if (lastFlags & inferno_vnode_flags_1.VNodeFlags.HasVNodeChildren) {
                    (0, unmounting_1.unmount)(lastVNode.children, common_1.NO_ANIMATIONS);
                }
            }
            dom.innerHTML = nextHtml;
            return true;
        }
    }
    return false;
}
function patchDomProp(nextValue, dom, prop) {
    const value = (0, inferno_shared_1.isNullOrUndef)(nextValue) ? '' : nextValue;
    if (dom[prop] !== value) {
        dom[prop] = value;
    }
}
// Returns true when innerHTML replaced the previous children.
function patchProp(prop, lastValue, nextValue, dom, isSVG, hasControlledValue, lastVNode) {
    switch (prop) {
        case 'children':
        case 'childrenType':
        case 'className':
        case 'defaultValue':
        case 'key':
        case 'multiple':
        case 'ref':
        case 'selectedIndex':
            break;
        // These properties hold the current state, which the attribute only initializes
        case 'checked':
        case 'indeterminate':
        case 'muted':
        case 'selected':
            dom[prop] = !!nextValue;
            break;
        // A string value is kept, for example hidden="until-found" or capture="user"
        case 'capture':
        case 'hidden':
            if ((0, inferno_shared_1.isString)(nextValue)) {
                dom.setAttribute(prop, nextValue);
            }
            else if (nextValue) {
                dom.setAttribute(prop, '');
            }
            else {
                dom.removeAttribute(prop);
            }
            break;
        // The JSX plugins lowercase some of these names, createVNode and createElement keep them as written
        case 'allowfullscreen':
        case 'allowFullScreen':
        case 'async':
        case 'autofocus':
        case 'autoFocus':
        case 'autoplay':
        case 'autoPlay':
        case 'controls':
        case 'default':
        case 'defer':
        case 'disabled':
        case 'disablepictureinpicture':
        case 'disablePictureInPicture':
        case 'disableremoteplayback':
        case 'disableRemotePlayback':
        case 'formnovalidate':
        case 'formNoValidate':
        case 'inert':
        case 'itemscope':
        case 'itemScope':
        case 'loop':
        case 'nomodule':
        case 'noModule':
        case 'novalidate':
        case 'noValidate':
        case 'open':
        case 'playsinline':
        case 'playsInline':
        case 'readonly':
        case 'readOnly':
        case 'required':
        case 'reversed':
        case 'scoped':
        case 'seamless':
            dom.toggleAttribute(prop.toLowerCase(), !!nextValue);
            break;
        case 'defaultChecked':
        case 'value':
        case 'volume':
            if (hasControlledValue && prop === 'value') {
                break;
            }
            patchDomProp(nextValue, dom, prop);
            break;
        case 'style':
            patchStyle(lastValue, nextValue, dom);
            break;
        case 'dangerouslySetInnerHTML':
            return patchDangerInnerHTML(lastValue, nextValue, lastVNode, dom);
        default:
            // Only "on" props can be events, attributes skip the lookup by name
            if (prop.charCodeAt(0) === 111 && prop.charCodeAt(1) === 110) {
                const delegatedEvent = delegation_1.syntheticEvents[prop];
                if (delegatedEvent !== undefined) {
                    (0, delegation_1.handleSyntheticEvent)(delegatedEvent, lastValue, nextValue, dom);
                }
                else {
                    patchEvent(prop, lastValue, nextValue, dom);
                }
            }
            else if ((0, inferno_shared_1.isNullOrUndef)(nextValue)) {
                dom.removeAttribute(prop);
            }
            else if (isSVG && constants_1.namespaces[prop]) {
                // We optimize for isSVG being false
                // If we end up in this path we can read property again
                dom.setAttributeNS(constants_1.namespaces[prop], prop, nextValue);
            }
            else {
                if (process.env.NODE_ENV !== 'production') {
                    if (prop === 'href' &&
                        (0, inferno_shared_1.isString)(nextValue) &&
                        nextValue.startsWith('javascript:')) {
                        (0, inferno_shared_1.warning)('Rendering links with javascript: URLs is not recommended. Use event handlers instead if you can. Inferno was passed "' +
                            nextValue +
                            '".');
                    }
                }
                dom.setAttribute(prop, nextValue);
            }
            break;
    }
    return false;
}
function mountProps(vNode, flags, props, dom, isSVG) {
    let hasControlledValue = false;
    const isFormElement = (flags & inferno_vnode_flags_1.VNodeFlags.FormElement) > 0;
    if (isFormElement) {
        hasControlledValue = (0, processElement_1.isControlledFormElement)(props);
        if (hasControlledValue) {
            (0, processElement_1.addFormElementEventHandlers)(flags, dom, props);
        }
    }
    for (const prop in props) {
        // do not add a hasOwnProperty check here, it affects performance
        patchProp(prop, null, props[prop], dom, isSVG, hasControlledValue, null);
    }
    if (isFormElement) {
        (0, processElement_1.processElement)(flags, vNode, dom, props, true, hasControlledValue);
    }
}
