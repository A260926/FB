"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.PathUtils = void 0;
var common_1 = require("../common/common");
var hof_1 = require("../common/hof");
var targetState_1 = require("../state/targetState");
var pathNode_1 = require("./pathNode");
var param_1 = require("../params/param");
/**
 * This class contains functions which convert TargetStates, Nodes and paths from one type to another.
 */
var PathUtils = /** @class */ (function () {
    function PathUtils() {
    }
    /** Given a PathNode[], create an TargetState */
    PathUtils.makeTargetState = function (registry, path) {
        var state = (0, common_1.tail)(path).state;
        return new targetState_1.TargetState(registry, state, path.map((0, hof_1.prop)('paramValues')).reduce(common_1.mergeR, {}), {});
    };
    PathUtils.buildPath = function (targetState) {
        var toParams = targetState.params();
        return targetState.$state().path.map(function (state) { return new pathNode_1.PathNode(state).applyRawParams(toParams); });
    };
    /** Given a fromPath: PathNode[] and a TargetState, builds a toPath: PathNode[] */
    PathUtils.buildToPath = function (fromPath, targetState) {
        var toPath = PathUtils.buildPath(targetState);
        if (targetState.options().inherit) {
            return PathUtils.inheritParams(fromPath, toPath, Object.keys(targetState.params()));
        }
        return toPath;
    };
    /**
     * Creates ViewConfig objects and adds to nodes.
     *
     * On each [[PathNode]], creates ViewConfig objects from the views: property of the node's state
     */
    PathUtils.applyViewConfigs = function ($view, path, states) {
        // Only apply the viewConfigs to the nodes for the given states
        path
            .filter(function (node) { return (0, common_1.inArray)(states, node.state); })
            .forEach(function (node) {
            var viewDecls = (0, common_1.values)(node.state.views || {});
            var subPath = PathUtils.subPath(path, function (n) { return n === node; });
            var viewConfigs = viewDecls.map(function (view) { return $view.createViewConfig(subPath, view); });
            node.views = viewConfigs.reduce(common_1.unnestR, []);
        });
    };
    /**
     * Given a fromPath and a toPath, returns a new to path which inherits parameters from the fromPath
     *
     * For a parameter in a node to be inherited from the from path:
     * - The toPath's node must have a matching node in the fromPath (by state).
     * - The parameter name must not be found in the toKeys parameter array.
     *
     * Note: the keys provided in toKeys are intended to be those param keys explicitly specified by some
     * caller, for instance, $state.transitionTo(..., toParams).  If a key was found in toParams,
     * it is not inherited from the fromPath.
     */
    PathUtils.inheritParams = function (fromPath, toPath, toKeys) {
        if (toKeys === void 0) { toKeys = []; }
        function nodeParamVals(path, state) {
            var node = (0, common_1.find)(path, (0, hof_1.propEq)('state', state));
            return (0, common_1.extend)({}, node && node.paramValues);
        }
        var noInherit = fromPath
            .map(function (node) { return node.paramSchema; })
            .reduce(common_1.unnestR, [])
            .filter(function (param) { return !param.inherit; })
            .map((0, hof_1.prop)('id'));
        /**
         * Given an [[PathNode]] "toNode", return a new [[PathNode]] with param values inherited from the
         * matching node in fromPath.  Only inherit keys that aren't found in "toKeys" from the node in "fromPath""
         */
        function makeInheritedParamsNode(toNode) {
            // All param values for the node (may include default key/vals, when key was not found in toParams)
            var toParamVals = (0, common_1.extend)({}, toNode && toNode.paramValues);
            // limited to only those keys found in toParams
            var incomingParamVals = (0, common_1.pick)(toParamVals, toKeys);
            toParamVals = (0, common_1.omit)(toParamVals, toKeys);
            var fromParamVals = (0, common_1.omit)(nodeParamVals(fromPath, toNode.state) || {}, noInherit);
            // extend toParamVals with any fromParamVals, then override any of those those with incomingParamVals
            var ownParamVals = (0, common_1.extend)(toParamVals, fromParamVals, incomingParamVals);
            return new pathNode_1.PathNode(toNode.state).applyRawParams(ownParamVals);
        }
        // The param keys specified by the incoming toParams
        return toPath.map(makeInheritedParamsNode);
    };
    /**
     * Computes the tree changes (entering, exiting) between a fromPath and toPath.
     *
     * When a [[KeepAliveService]] is provided, `keepAlive` states are taken into account:
     *
     * - The actively entered `keepAlive` branches in the from path which are no longer part of the to path are
     *   *suspended* (placed into the `suspended` path) instead of exited.  They are registered with the service.
     * - Any suspended branch reachable from the to path (same root state, same non-dynamic ancestor params and not
     *   invalidated by a reload) is *restored*: its stored [[PathNode]]s (and their resolves/views) are grafted onto
     *   the to path as `retained` nodes and its root states are listed in `reactivated`.
     * - Suspended branches which are affected by the transition (a non-dynamic ancestor parameter changed, an
     *   ancestor is reloaded, or the branch root is being entered anew) are truly exited and placed into `exiting`.
     *
     * See [[StateDeclaration.keepAlive]]
     */
    PathUtils.treeChanges = function (fromPath, toPath, reloadState, keepAlive) {
        var max = Math.min(fromPath.length, toPath.length);
        var keep = 0;
        var nodesMatch = function (node1, node2) { return node1.equals(node2, PathUtils.nonDynamicParams); };
        while (keep < max && fromPath[keep].state !== reloadState && nodesMatch(fromPath[keep], toPath[keep])) {
            keep++;
        }
        /** Given a retained node, return a new node which uses the to node's param values */
        function applyToParams(retainedNode, idx) {
            var cloned = retainedNode.clone();
            cloned.paramValues = toPath[idx].paramValues;
            return cloned;
        }
        var from = fromPath;
        var retained = from.slice(0, Math.min(keep, fromPath.length));
        var exiting = from.slice(Math.min(keep, fromPath.length));
        var entering = toPath.slice(Math.min(keep, toPath.length));
        var to = retained.map(applyToParams).concat(entering);
        var suspended = [];
        var reactivated = [];
        var exitingExtra = [];
        var keepAlivePlan = { suspend: [], restore: [], exit: [] };
        if (keepAlive) {
            var ka = PathUtils.applyKeepAlive(fromPath, toPath, reloadState, keepAlive, {
                retained: retained,
                exiting: exiting,
                entering: entering,
            });
            retained = ka.retained;
            exiting = ka.exiting;
            exitingExtra = ka.exitingExtra;
            entering = ka.entering;
            to = ka.to;
            suspended = ka.suspended;
            reactivated = ka.reactivated;
            keepAlivePlan = ka.keepAlivePlan;
        }
        // Restored branches do not fetch resolves nor load views again: remove their nodes from `entering`.
        var reactivatedStates = reactivated.map(function (node) { return node.state; });
        entering = entering.filter(function (node) { return reactivatedStates.indexOf(node.state) === -1; });
        exiting = exiting.concat(exitingExtra);
        // Guard against listing the same state twice on the exit path (e.g. an active branch which is truly exited
        // because an ancestor changed, and also appears in the normal exit path).
        var seenExitStates = {};
        exiting = exiting.filter(function (node) {
            if (seenExitStates[node.state.name])
                return false;
            seenExitStates[node.state.name] = true;
            return true;
        });
        // `retainedWithToParams` mirrors `retained` but uses the node objects from `to`
        var retainedWithToParams = to.filter(function (node) { return retained.some(function (r) { return r.state === node.state; }); });
        return {
            from: from,
            to: to,
            retained: retained,
            retainedWithToParams: retainedWithToParams,
            exiting: exiting,
            entering: entering,
            suspended: suspended,
            reactivated: reactivated,
            keepAlivePlan: keepAlivePlan,
        };
    };
    /**
     * Applies keep-alive semantics to a set of tree changes.
     *
     * @internal
     */
    PathUtils.applyKeepAlive = function (fromPath, toPath, reloadState, keepAlive, prior) {
        var plan = { suspend: [], restore: [], exit: [] };
        var branchRoot = function (node) { return PathUtils.keepAliveRoot(node.state); };
        var includesState = function (node, state) { return !!state && !!node.state.includes[state.name]; };
        var nodeForState = function (path, state) { return (0, common_1.find)(path, function (node) { return node.state === state; }); };
        // --- 1) Distinct active keepAlive branch roots in the from path (outermost boundary first) ---
        var activeRoots = [];
        fromPath.forEach(function (node) {
            var root = branchRoot(node);
            if (root && node.state === root && activeRoots.indexOf(root) === -1)
                activeRoots.push(root);
        });
        // --- 2) Work out which suspended branches may be restored ---
        var restored = [];
        var restoredRoots = [];
        keepAlive.branches().forEach(function (branch) {
            var root = branch.rootState;
            // A branch which is currently active in the from path is not a suspended branch to restore
            if (activeRoots.indexOf(root) !== -1)
                return;
            // A nested branch whose root is inside another restored branch is subsumed by that branch
            if (restoredRoots.some(function (restoredRoot) { return root.path.indexOf(restoredRoot) !== -1; })) {
                plan.restore.push(branch);
                return;
            }
            var rootTarget = nodeForState(toPath, root);
            // The branch root must still be reachable in the to path
            if (!rootTarget)
                return;
            // A reload of the branch root, one of its ancestors, or a state within the branch truly exits the branch
            if (PathUtils.reloadAffects(branch, reloadState))
                return;
            // The suspended non-dynamic parameters (root, ancestors and restored states) must be unchanged
            if (!PathUtils.nonDynamicParamsMatch(rootTarget, branch.nodes[0]))
                return;
            if (!PathUtils.ancestorsMatch(toPath, branch))
                return;
            var descendantParamChanged = branch.nodes.some(function (node) {
                var target = nodeForState(toPath, node.state);
                return !!target && !PathUtils.nonDynamicParamsMatch(target, node);
            });
            if (descendantParamChanged)
                return;
            restored.push(branch);
            restoredRoots.push(root);
            plan.restore.push(branch);
        });
        // --- 3) Replace freshly built nodes with the stored nodes for restored branches, preserving object identity ---
        // Only the stored nodes which are part of the current target path are restored (the target decides the URL/params).
        var targetStates = toPath.map(function (node) { return node.state; });
        var restoredNodes = [];
        restored.forEach(function (branch) {
            branch.nodes.forEach(function (node) {
                if (restoredNodes.indexOf(node) === -1 && targetStates.indexOf(node.state) !== -1)
                    restoredNodes.push(node);
            });
        });
        var restoredByState = {};
        restoredNodes.forEach(function (node) { return (restoredByState[node.state.name] = node); });
        // For the "to" path: restored states use the stored node (identity preserved); previously retained states
        // use a clone of their from-path node (carrying the already-fetched resolves); everything else is freshly built.
        var to = toPath.map(function (node) {
            var restoredNode = restoredByState[node.state.name];
            if (restoredNode)
                return restoredNode;
            var retainedNode = prior.retained.filter(function (r) { return r.state === node.state; })[0];
            if (retainedNode) {
                var cloned = retainedNode.clone();
                cloned.paramValues = node.paramValues;
                return cloned;
            }
            return node;
        });
        // Restored nodes track the current target's parameter values (dynamic params are updated in place)
        restoredNodes.forEach(function (node) {
            var target = nodeForState(toPath, node.state);
            if (target)
                node.paramValues = target.paramValues;
        });
        // Nodes retained across this transition keep the original (pre-keep-alive) semantics: the from-path nodes
        // which are not exited nor entered.  Restored keep-alive nodes are *reactivated*, not "retained", so they
        // do not trigger onRetain hooks; they are reported through `reactivated` instead.
        var retained = prior.retained.slice();
        // --- 4) Suspend active branches which are no longer targeted by this transition ---
        // If the branch's ancestors are being exited/reloaded/param-changed by this transition, the branch is
        // truly exited instead of suspended (a suspended branch must keep depending on stable ancestors).
        // The branch is staged (not committed); see TreeChanges.keepAlivePlan.  Registration happens on success.
        var suspended = [];
        var exitingExtra = [];
        var suspendedRoots = [];
        activeRoots.forEach(function (root) {
            if (nodeForState(toPath, root))
                return; // still targeted (possibly restored)
            var nodes = fromPath.filter(function (node) { return includesState(node, root); });
            if (!nodes.length)
                return;
            // If this boundary is nested inside another boundary being suspended, the outer branch subsumes it.
            var outerRoot = suspendedRoots.filter(function (outer) { return root.path.indexOf(outer) !== -1; })[0];
            if (outerRoot) {
                var existingInner = keepAlive.findBranch(root);
                if (existingInner)
                    plan.exit.push(existingInner);
                return;
            }
            var ancestors = PathUtils.keepAliveAncestors(fromPath, root);
            if (PathUtils.reloadAffectsNodes(nodes, root, reloadState) || !PathUtils.ancestorsStable(ancestors, toPath)) {
                // The ancestors no longer stand: truly exit this branch (children first via the exit hook ordering)
                nodes.forEach(function (node) { return exitingExtra.push(node); });
                return;
            }
            // A previously suspended variant of the same root is replaced by this new suspension (one variant per root).
            var existing = keepAlive.findBranch(root);
            if (existing)
                plan.exit.push(existing);
            plan.suspend.push(keepAlive.createBranch(root, nodes, ancestors));
            suspendedRoots.push(root);
            nodes.forEach(function (node) { return suspended.push(node); });
        });
        // --- 5) Truly exit suspended branches which this transition invalidates ---
        // A branch is invalidated when it could not be restored but the transition targets its root state
        // (e.g. the root's non-dynamic params changed), or the branch's ancestors are being reloaded,
        // or the ancestors' non-dynamic params changed in the target path.
        var invalidated = [];
        keepAlive.branches().forEach(function (branch) {
            if (restored.indexOf(branch) !== -1)
                return;
            // A branch which is active in the from path is handled by the suspend step above
            if (activeRoots.indexOf(branch.rootState) !== -1)
                return;
            var targeted = !!nodeForState(toPath, branch.rootState);
            if (!targeted && !PathUtils.reloadAffects(branch, reloadState) && PathUtils.ancestorsStable(branch.ancestors, toPath)) {
                return;
            }
            invalidated.push(branch);
        });
        invalidated.forEach(function (branch) {
            plan.exit.push(branch);
            branch.nodes.forEach(function (node) { return exitingExtra.push(node); });
        });
        // --- 6) `entering` is everything in `to` which is neither retained nor restored ---
        var entering = to.filter(function (node) { return retained.indexOf(node) === -1; });
        // The originally exiting nodes minus those that were suspended. A branch that was restored may also have
        // retained nodes in the from path (a no-op transition), so guard against double listing.
        var exiting = prior.exiting.filter(function (node) { return suspended.indexOf(node) === -1 && to.indexOf(node) === -1; });
        return {
            retained: retained,
            exiting: exiting,
            exitingExtra: exitingExtra,
            entering: entering,
            to: to,
            suspended: suspended,
            reactivated: restoredNodes,
            keepAlivePlan: plan,
        };
    };
    /**
     * Returns the nearest `keepAlive` state in the given state's ancestor chain (including itself).
     *
     * This is the keep-alive boundary for a node.  Nested keep-alive states form nested boundaries:
     * when leaving an outer boundary, the outer branch is suspended (and captures the whole subtree);
     * when the outer boundary is retained but leaving an inner boundary, only the inner branch is suspended.
     */
    PathUtils.keepAliveRoot = function (state) {
        var current = state;
        while (current) {
            if (current.self && current.self.keepAlive)
                return current;
            current = current.parent;
        }
        return null;
    };
    /** Gets the ancestors of a keepAlive branch root from the from path */
    PathUtils.keepAliveAncestors = function (fromPath, root) {
        var idx = fromPath.map(function (node) { return node.state; }).indexOf(root);
        return idx === -1
            ? []
            : fromPath.slice(0, idx).map(function (node) { return ({ state: node.state, paramValues: (0, common_1.extend)({}, node.paramValues) }); });
    };
    /** True if the non-dynamic parameter values of two nodes for the same state are equal */
    PathUtils.nonDynamicParamsMatch = function (nodeA, nodeB) {
        return param_1.Param.changed(PathUtils.nonDynamicParams(nodeA), nodeA.paramValues, nodeB.paramValues).length === 0;
    };
    /** True if the branch's suspended ancestors still match the to path's (non-dynamic) parameter values */
    PathUtils.ancestorsMatch = function (toPath, branch) {
        return branch.ancestors.every(function (ancestor) {
            var node = (0, common_1.find)(toPath, function (n) { return n.state === ancestor.state; });
            if (!node)
                return false;
            return param_1.Param.changed(PathUtils.nonDynamicParams(node), node.paramValues, ancestor.paramValues).length === 0;
        });
    };
    /** True if an ancestor's non-dynamic parameter values still match the to path.
     *  An ancestor which is not part of the target path at all (navigation to an unrelated tree) doesn't affect it. */
    PathUtils.ancestorsStable = function (ancestors, toPath) {
        return ancestors.every(function (ancestor) {
            var node = (0, common_1.find)(toPath, function (n) { return n.state === ancestor.state; });
            if (!node)
                return true;
            return param_1.Param.changed(PathUtils.nonDynamicParams(node), node.paramValues, ancestor.paramValues).length === 0;
        });
    };
    /** True if the transition reloads the branch root, one of its ancestors, or a state within the branch */
    PathUtils.reloadAffects = function (branch, reloadState) {
        if (!reloadState)
            return false;
        return PathUtils.reloadAffectsNodes(branch.nodes, branch.rootState, reloadState);
    };
    /** @internal */
    PathUtils.reloadAffectsNodes = function (nodes, rootState, reloadState) {
        if (!reloadState)
            return false;
        // reload of an ancestor of the branch root
        if (rootState.includes[reloadState.name])
            return true;
        // reload of the branch root or one of its active descendants
        return nodes.some(function (node) { return node.state.name === reloadState.name || !!node.state.includes[reloadState.name]; });
    };
    /**
     * Returns a new path which is: the subpath of the first path which matches the second path.
     *
     * The new path starts from root and contains any nodes that match the nodes in the second path.
     * It stops before the first non-matching node.
     *
     * Nodes are compared using their state property and their parameter values.
     * If a `paramsFn` is provided, only the [[Param]] returned by the function will be considered when comparing nodes.
     *
     * @param pathA the first path
     * @param pathB the second path
     * @param paramsFn a function which returns the parameters to consider when comparing
     *
     * @returns an array of PathNodes from the first path which match the nodes in the second path
     */
    PathUtils.matching = function (pathA, pathB, paramsFn) {
        var done = false;
        var tuples = (0, common_1.arrayTuples)(pathA, pathB);
        return tuples.reduce(function (matching, _a) {
            var nodeA = _a[0], nodeB = _a[1];
            done = done || !nodeA.equals(nodeB, paramsFn);
            return done ? matching : matching.concat(nodeA);
        }, []);
    };
    /**
     * Returns true if two paths are identical.
     *
     * @param pathA
     * @param pathB
     * @param paramsFn a function that returns which parameters should be considered when comparing
     * @returns true if the the states and parameter values for both paths are identical
     */
    PathUtils.equals = function (pathA, pathB, paramsFn) {
        return pathA.length === pathB.length && PathUtils.matching(pathA, pathB, paramsFn).length === pathA.length;
    };
    /**
     * Return a subpath of a path, which stops at the first matching node
     *
     * Given an array of nodes, returns a subset of the array starting from the first node,
     * stopping when the first node matches the predicate.
     *
     * @param path a path of [[PathNode]]s
     * @param predicate a [[Predicate]] fn that matches [[PathNode]]s
     * @returns a subpath up to the matching node, or undefined if no match is found
     */
    PathUtils.subPath = function (path, predicate) {
        var node = (0, common_1.find)(path, predicate);
        var elementIdx = path.indexOf(node);
        return elementIdx === -1 ? undefined : path.slice(0, elementIdx + 1);
    };
    PathUtils.nonDynamicParams = function (node) {
        return node.state.parameters({ inherit: false }).filter(function (param) { return !param.dynamic; });
    };
    /** Gets the raw parameter values from a path */
    PathUtils.paramValues = function (path) { return path.reduce(function (acc, node) { return (0, common_1.extend)(acc, node.paramValues); }, {}); };
    return PathUtils;
}());
exports.PathUtils = PathUtils;
