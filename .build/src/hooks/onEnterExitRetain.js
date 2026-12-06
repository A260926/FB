"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.registerOnReactivateHook = exports.registerOnInactivateHook = exports.registerOnEnterHook = exports.registerOnRetainHook = exports.registerOnExitHook = void 0;
/**
 * A factory which creates an onEnter, onExit or onRetain transition hook function
 *
 * The returned function invokes the (for instance) state.onEnter hook when the
 * state is being entered.
 */
function makeEnterExitRetainHook(hookName) {
    return function (transition, state) {
        var _state = state.$$state();
        var hookFn = _state[hookName];
        return hookFn(transition, state);
    };
}
/**
 * The [[TransitionStateHookFn]] for onExit
 *
 * When the state is being exited, the state's .onExit function is invoked.
 *
 * Registered using `transitionService.onExit({ exiting: (state) => !!state.onExit }, onExitHook);`
 *
 * See: [[IHookRegistry.onExit]]
 */
var onExitHook = makeEnterExitRetainHook('onExit');
var registerOnExitHook = function (transitionService) {
    return transitionService.onExit({ exiting: function (state) { return !!state.onExit; } }, onExitHook);
};
exports.registerOnExitHook = registerOnExitHook;
/**
 * The [[TransitionStateHookFn]] for onRetain
 *
 * When the state was already entered, and is not being exited or re-entered, the state's .onRetain function is invoked.
 *
 * Registered using `transitionService.onRetain({ retained: (state) => !!state.onRetain }, onRetainHook);`
 *
 * See: [[IHookRegistry.onRetain]]
 */
var onRetainHook = makeEnterExitRetainHook('onRetain');
var registerOnRetainHook = function (transitionService) {
    return transitionService.onRetain({ retained: function (state) { return !!state.onRetain; } }, onRetainHook);
};
exports.registerOnRetainHook = registerOnRetainHook;
/**
 * The [[TransitionStateHookFn]] for onEnter
 *
 * When the state is being entered, the state's .onEnter function is invoked.
 *
 * Registered using `transitionService.onEnter({ entering: (state) => !!state.onEnter }, onEnterHook);`
 *
 * See: [[IHookRegistry.onEnter]]
 */
var onEnterHook = makeEnterExitRetainHook('onEnter');
var registerOnEnterHook = function (transitionService) {
    return transitionService.onEnter({ entering: function (state) { return !!state.onEnter; } }, onEnterHook);
};
exports.registerOnEnterHook = registerOnEnterHook;
/**
 * The [[TransitionStateHookFn]] for onInactivate
 *
 * When a state is being suspended (left for an unrelated branch), the state's .onInactivate function is invoked.
 *
 * Registered using `transitionService.onInactivate({ suspended: (state) => !!state.onInactivate }, onInactivateHook);`
 *
 * See: [[IHookRegistry.onInactivate]] and [[StateDeclaration.keepAlive]]
 */
var onInactivateHook = makeEnterExitRetainHook('onInactivate');
var registerOnInactivateHook = function (transitionService) {
    return transitionService.onInactivate({ suspended: function (state) { return !!state.onInactivate; } }, onInactivateHook);
};
exports.registerOnInactivateHook = registerOnInactivateHook;
/**
 * The [[TransitionStateHookFn]] for onReactivate
 *
 * When a suspended keep-alive branch is targeted again, the state's .onReactivate function is invoked.
 *
 * Registered using `transitionService.onReactivate({ reactivated: (state) => !!state.onReactivate }, onReactivateHook);`
 *
 * See: [[IHookRegistry.onReactivate]] and [[StateDeclaration.keepAlive]]
 */
var onReactivateHook = makeEnterExitRetainHook('onReactivate');
var registerOnReactivateHook = function (transitionService) {
    return transitionService.onReactivate({ reactivated: function (state) { return !!state.onReactivate; } }, onReactivateHook);
};
exports.registerOnReactivateHook = registerOnReactivateHook;
