"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.renderNewInput = renderNewInput;
exports.createClassComponentInstance = createClassComponentInstance;
exports.renderFunctionalComponent = renderFunctionalComponent;
const inferno_shared_1 = require("../../../inferno-shared/index.js");
const common_1 = require("./common");
const inferno_vnode_flags_1 = require("../../../inferno-vnode-flags/index.js");
const implementation_1 = require("../../core/implementation");
function warnAboutOldLifecycles(component) {
    const oldLifecycles = [];
    // Don't warn about react polyfilled components.
    if (component.componentWillMount &&
        component.componentWillMount.__suppressDeprecationWarning !== true) {
        oldLifecycles.push('componentWillMount');
    }
    if (component.componentWillReceiveProps &&
        component.componentWillReceiveProps.__suppressDeprecationWarning !== true) {
        oldLifecycles.push('componentWillReceiveProps');
    }
    if (component.componentWillUpdate &&
        component.componentWillUpdate.__suppressDeprecationWarning !== true) {
        oldLifecycles.push('componentWillUpdate');
    }
    if (oldLifecycles.length > 0) {
        (0, inferno_shared_1.warning)(`
      Warning: Unsafe legacy lifecycles will not be called for components using new component APIs.
      ${(0, common_1.getComponentName)(component.constructor)} contains the following legacy lifecycles:
      ${oldLifecycles.join('\n')}
      The above lifecycles should be removed.
    `);
    }
}
function renderNewInput(instance, props, context, lastInput) {
    const nextInput = (0, implementation_1.normalizeRoot)(instance.render(props, instance.state, context), lastInput);
    let childContext = context;
    if ((0, inferno_shared_1.isFunction)(instance.getChildContext)) {
        childContext = { ...context, ...instance.getChildContext() };
    }
    instance.$CX = childContext;
    return nextInput;
}
function createClassComponentInstance(vNode, ComponentCtr, props, context, isSVG, lifecycle) {
    const instance = new ComponentCtr(props, context);
    const usesNewAPI = (instance.$N = Boolean(ComponentCtr.getDerivedStateFromProps || instance.getSnapshotBeforeUpdate));
    instance.$SVG = isSVG;
    instance.$L = lifecycle;
    if (process.env.NODE_ENV !== 'production') {
        if (instance.getDerivedStateFromProps) {
            (0, inferno_shared_1.warning)(`${(0, common_1.getComponentName)(ComponentCtr)} getDerivedStateFromProps() is defined as an instance method and will be ignored. Instead, declare it as a static method.`);
        }
        if (usesNewAPI) {
            warnAboutOldLifecycles(instance);
        }
    }
    vNode.children = instance;
    instance.$BS = false;
    instance.context = context;
    if (instance.props === common_1.EMPTY_OBJ) {
        instance.props = props;
    }
    if (!usesNewAPI) {
        if ((0, inferno_shared_1.isFunction)(instance.componentWillMount)) {
            instance.$BR = true;
            instance.componentWillMount();
            const pending = instance.$PS;
            if (!(0, inferno_shared_1.isNull)(pending)) {
                const state = instance.state;
                if ((0, inferno_shared_1.isNull)(state)) {
                    instance.state = pending;
                }
                else {
                    for (const key in pending) {
                        state[key] = pending[key];
                    }
                }
                instance.$PS = null;
            }
            instance.$BR = false;
        }
    }
    else {
        instance.state = (0, common_1.createDerivedState)(instance, props, instance.state);
    }
    instance.$LI = renderNewInput(instance, props, context);
    return instance;
}
function renderFunctionalComponent(vNode, context) {
    const props = vNode.props || common_1.EMPTY_OBJ;
    return vNode.flags & inferno_vnode_flags_1.VNodeFlags.ForwardRef
        ? vNode.type.render(props, vNode.ref, context)
        : vNode.type(props, context);
}
