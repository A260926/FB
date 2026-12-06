"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.KeepAliveService = void 0;
var common_1 = require("../common/common");
/**
 * Per-router registry of suspended (kept alive) branches.
 *
 * Every [[UIRouter]] instance gets its own service, so keep-alive data is never shared between
 * routers.  Branches are keyed by their root state; two different workspaces therefore never
 * share a suspended branch.
 */
var KeepAliveService = /** @class */ (function () {
    function KeepAliveService() {
        /** @internal */
        this._branches = [];
        /** @internal */
        this._nextId = 0;
    }
    /** @internal Returns all currently suspended branches */
    KeepAliveService.prototype.branches = function () {
        return this._branches.slice();
    };
    /** @internal Finds the suspended branch for a branch root state, if any */
    KeepAliveService.prototype.findBranch = function (rootState) {
        return this._branches.filter(function (branch) { return branch.rootState === rootState; })[0];
    };
    /**
     * Creates (but does not register) a suspended branch.
     *
     * Registration is deferred until the transition succeeds; see [[KeepAlivePlan]].
     * @internal
     */
    KeepAliveService.prototype.createBranch = function (rootState, nodes, ancestors) {
        return { id: this._nextId++, rootState: rootState, nodes: nodes, ancestors: ancestors };
    };
    /**
     * Commits a staged plan.
     *
     * Restored and exited branches are removed, and suspended branches are registered (replacing any
     * older suspended variant of the same root state).
     * @internal
     */
    KeepAliveService.prototype.commit = function (plan) {
        var _this = this;
        plan.restore.forEach(function (branch) { return _this.removeBranch(branch); });
        plan.exit.forEach(function (branch) { return _this.removeBranch(branch); });
        plan.suspend.forEach(function (branch) { return _this.addBranch(branch); });
    };
    /** @internal */
    KeepAliveService.prototype.addBranch = function (branch) {
        // A root state may have only one suspended variant at a time
        this._branches = this._branches.filter(function (b) { return b.rootState !== branch.rootState; });
        this._branches.push(branch);
    };
    /** @internal */
    KeepAliveService.prototype.removeBranch = function (branch) {
        (0, common_1.removeFrom)(this._branches)(branch);
    };
    /** @internal */
    KeepAliveService.prototype.clear = function () {
        this._branches = [];
    };
    /** @internal */
    KeepAliveService.prototype.dispose = function () {
        this.clear();
    };
    return KeepAliveService;
}());
exports.KeepAliveService = KeepAliveService;
