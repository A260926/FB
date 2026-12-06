import {
  extend,
  find,
  pick,
  omit,
  tail,
  mergeR,
  values,
  unnestR,
  Predicate,
  inArray,
  arrayTuples,
} from '../common/common';
import { prop, propEq, not } from '../common/hof';

import { RawParams } from '../params/interface';
import { TreeChanges } from '../transition/interface';
import { ViewConfig } from '../view/interface';
import { _ViewDeclaration } from '../state/interface';

import { StateObject } from '../state/stateObject';
import { TargetState } from '../state/targetState';
import { GetParamsFn, PathNode } from './pathNode';
import { ViewService } from '../view/view';
import { Param } from '../params/param';
import { StateRegistry } from '../state';
import { KeepAliveAncestor, KeptBranch, KeepAliveService, KeepAlivePlan } from '../state/keepAlive';

/**
 * This class contains functions which convert TargetStates, Nodes and paths from one type to another.
 */
export class PathUtils {
  /** Given a PathNode[], create an TargetState */
  static makeTargetState(registry: StateRegistry, path: PathNode[]): TargetState {
    const state = tail(path).state;
    return new TargetState(registry, state, path.map(prop('paramValues')).reduce(mergeR, {}), {});
  }

  static buildPath(targetState: TargetState) {
    const toParams = targetState.params();
    return targetState.$state().path.map((state) => new PathNode(state).applyRawParams(toParams));
  }

  /** Given a fromPath: PathNode[] and a TargetState, builds a toPath: PathNode[] */
  static buildToPath(fromPath: PathNode[], targetState: TargetState): PathNode[] {
    const toPath: PathNode[] = PathUtils.buildPath(targetState);
    if (targetState.options().inherit) {
      return PathUtils.inheritParams(fromPath, toPath, Object.keys(targetState.params()));
    }
    return toPath;
  }

  /**
   * Creates ViewConfig objects and adds to nodes.
   *
   * On each [[PathNode]], creates ViewConfig objects from the views: property of the node's state
   */
  static applyViewConfigs($view: ViewService, path: PathNode[], states: StateObject[]) {
    // Only apply the viewConfigs to the nodes for the given states
    path
      .filter((node) => inArray(states, node.state))
      .forEach((node) => {
        const viewDecls: _ViewDeclaration[] = values(node.state.views || {});
        const subPath = PathUtils.subPath(path, (n) => n === node);
        const viewConfigs: ViewConfig[][] = viewDecls.map((view) => $view.createViewConfig(subPath, view));
        node.views = viewConfigs.reduce(unnestR, []);
      });
  }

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
  static inheritParams(fromPath: PathNode[], toPath: PathNode[], toKeys: string[] = []): PathNode[] {
    function nodeParamVals(path: PathNode[], state: StateObject): RawParams {
      const node: PathNode = find(path, propEq('state', state));
      return extend({}, node && node.paramValues);
    }

    const noInherit = fromPath
      .map((node) => node.paramSchema)
      .reduce(unnestR, [])
      .filter((param) => !param.inherit)
      .map(prop('id'));

    /**
     * Given an [[PathNode]] "toNode", return a new [[PathNode]] with param values inherited from the
     * matching node in fromPath.  Only inherit keys that aren't found in "toKeys" from the node in "fromPath""
     */
    function makeInheritedParamsNode(toNode: PathNode): PathNode {
      // All param values for the node (may include default key/vals, when key was not found in toParams)
      let toParamVals = extend({}, toNode && toNode.paramValues);
      // limited to only those keys found in toParams
      const incomingParamVals = pick(toParamVals, toKeys);
      toParamVals = omit(toParamVals, toKeys);
      const fromParamVals = omit(nodeParamVals(fromPath, toNode.state) || {}, noInherit);
      // extend toParamVals with any fromParamVals, then override any of those those with incomingParamVals
      const ownParamVals: RawParams = extend(toParamVals, fromParamVals, incomingParamVals);
      return new PathNode(toNode.state).applyRawParams(ownParamVals);
    }

    // The param keys specified by the incoming toParams
    return <PathNode[]>toPath.map(makeInheritedParamsNode);
  }

  static nonDynamicParams = (node: PathNode): Param[] =>
    node.state.parameters({ inherit: false }).filter((param) => !param.dynamic);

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
  static treeChanges(
    fromPath: PathNode[],
    toPath: PathNode[],
    reloadState: StateObject,
    keepAlive?: KeepAliveService
  ): TreeChanges {
    const max = Math.min(fromPath.length, toPath.length);
    let keep = 0;

    const nodesMatch = (node1: PathNode, node2: PathNode) => node1.equals(node2, PathUtils.nonDynamicParams);

    while (keep < max && fromPath[keep].state !== reloadState && nodesMatch(fromPath[keep], toPath[keep])) {
      keep++;
    }

    /** Given a retained node, return a new node which uses the to node's param values */
    function applyToParams(retainedNode: PathNode, idx: number): PathNode {
      const cloned = retainedNode.clone();
      cloned.paramValues = toPath[idx].paramValues;
      return cloned;
    }

    const from: PathNode[] = fromPath;
    let retained: PathNode[] = from.slice(0, Math.min(keep, fromPath.length));
    let exiting: PathNode[] = from.slice(Math.min(keep, fromPath.length));
    let entering: PathNode[] = toPath.slice(Math.min(keep, toPath.length));
    let to: PathNode[] = retained.map(applyToParams).concat(entering);

    let suspended: PathNode[] = [];
    let reactivated: PathNode[] = [];
    let exitingExtra: PathNode[] = [];
    let keepAlivePlan: KeepAlivePlan = { suspend: [], restore: [], exit: [] };

    if (keepAlive) {
      const ka = PathUtils.applyKeepAlive(fromPath, toPath, reloadState, keepAlive, {
        retained,
        exiting,
        entering,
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
    const reactivatedStates = reactivated.map((node) => node.state);
    entering = entering.filter((node) => reactivatedStates.indexOf(node.state) === -1);
    exiting = exiting.concat(exitingExtra);

    // Guard against listing the same state twice on the exit path (e.g. an active branch which is truly exited
    // because an ancestor changed, and also appears in the normal exit path).
    const seenExitStates: { [name: string]: boolean } = {};
    exiting = exiting.filter((node) => {
      if (seenExitStates[node.state.name]) return false;
      seenExitStates[node.state.name] = true;
      return true;
    });

    // `retainedWithToParams` mirrors `retained` but uses the node objects from `to`
    const retainedWithToParams = to.filter((node) => retained.some((r) => r.state === node.state));

    return {
      from,
      to,
      retained,
      retainedWithToParams,
      exiting,
      entering,
      suspended,
      reactivated,
      keepAlivePlan,
    };
  }

  /**
   * Applies keep-alive semantics to a set of tree changes.
   *
   * @internal
   */
  private static applyKeepAlive(
    fromPath: PathNode[],
    toPath: PathNode[],
    reloadState: StateObject,
    keepAlive: KeepAliveService,
    prior: { retained: PathNode[]; exiting: PathNode[]; entering: PathNode[] }
  ): {
    retained: PathNode[];
    exiting: PathNode[];
    exitingExtra: PathNode[];
    entering: PathNode[];
    to: PathNode[];
    suspended: PathNode[];
    reactivated: PathNode[];
    keepAlivePlan: KeepAlivePlan;
  } {
    const plan: KeepAlivePlan = { suspend: [], restore: [], exit: [] };
    const branchRoot = (node: PathNode) => PathUtils.keepAliveRoot(node.state);
    const includesState = (node: PathNode, state: StateObject) => !!state && !!node.state.includes[state.name];
    const nodeForState = (path: PathNode[], state: StateObject) => find(path, (node) => node.state === state);

    // --- 1) Distinct active keepAlive branch roots in the from path (outermost boundary first) ---
    const activeRoots: StateObject[] = [];
    fromPath.forEach((node) => {
      const root = branchRoot(node);
      if (root && node.state === root && activeRoots.indexOf(root) === -1) activeRoots.push(root);
    });

    // --- 2) Work out which suspended branches may be restored ---
    const restored: KeptBranch[] = [];
    const restoredRoots: StateObject[] = [];
    keepAlive.branches().forEach((branch) => {
      const root = branch.rootState;
      // A branch which is currently active in the from path is not a suspended branch to restore
      if (activeRoots.indexOf(root) !== -1) return;
      // A nested branch whose root is inside another restored branch is subsumed by that branch
      if (restoredRoots.some((restoredRoot) => root.path.indexOf(restoredRoot) !== -1)) {
        plan.restore.push(branch);
        return;
      }
      const rootTarget = nodeForState(toPath, root);
      // The branch root must still be reachable in the to path
      if (!rootTarget) return;
      // A reload of the branch root, one of its ancestors, or a state within the branch truly exits the branch
      if (PathUtils.reloadAffects(branch, reloadState)) return;
      // The suspended non-dynamic parameters (root, ancestors and restored states) must be unchanged
      if (!PathUtils.nonDynamicParamsMatch(rootTarget, branch.nodes[0])) return;
      if (!PathUtils.ancestorsMatch(toPath, branch)) return;
      const descendantParamChanged = branch.nodes.some((node) => {
        const target = nodeForState(toPath, node.state);
        return !!target && !PathUtils.nonDynamicParamsMatch(target, node);
      });
      if (descendantParamChanged) return;
      restored.push(branch);
      restoredRoots.push(root);
      plan.restore.push(branch);
    });

    // --- 3) Replace freshly built nodes with the stored nodes for restored branches, preserving object identity ---
    // Only the stored nodes which are part of the current target path are restored (the target decides the URL/params).
    const targetStates = toPath.map((node) => node.state);
    const restoredNodes: PathNode[] = [];
    restored.forEach((branch) => {
      branch.nodes.forEach((node) => {
        if (restoredNodes.indexOf(node) === -1 && targetStates.indexOf(node.state) !== -1) restoredNodes.push(node);
      });
    });
    const restoredByState: { [name: string]: PathNode } = {};
    restoredNodes.forEach((node) => (restoredByState[node.state.name] = node));
    // For the "to" path: restored states use the stored node (identity preserved); previously retained states
    // use a clone of their from-path node (carrying the already-fetched resolves); everything else is freshly built.
    const to = toPath.map((node) => {
      const restoredNode = restoredByState[node.state.name];
      if (restoredNode) return restoredNode;
      const retainedNode = prior.retained.filter((r) => r.state === node.state)[0];
      if (retainedNode) {
        const cloned = retainedNode.clone();
        cloned.paramValues = node.paramValues;
        return cloned;
      }
      return node;
    });

    // Restored nodes track the current target's parameter values (dynamic params are updated in place)
    restoredNodes.forEach((node) => {
      const target = nodeForState(toPath, node.state);
      if (target) node.paramValues = target.paramValues;
    });

    // Nodes retained across this transition keep the original (pre-keep-alive) semantics: the from-path nodes
    // which are not exited nor entered.  Restored keep-alive nodes are *reactivated*, not "retained", so they
    // do not trigger onRetain hooks; they are reported through `reactivated` instead.
    const retained: PathNode[] = prior.retained.slice();

    // --- 4) Suspend active branches which are no longer targeted by this transition ---
    // If the branch's ancestors are being exited/reloaded/param-changed by this transition, the branch is
    // truly exited instead of suspended (a suspended branch must keep depending on stable ancestors).
    // The branch is staged (not committed); see TreeChanges.keepAlivePlan.  Registration happens on success.
    const suspended: PathNode[] = [];
    const exitingExtra: PathNode[] = [];
    const suspendedRoots: StateObject[] = [];
    activeRoots.forEach((root) => {
      if (nodeForState(toPath, root)) return; // still targeted (possibly restored)
      const nodes = fromPath.filter((node) => includesState(node, root));
      if (!nodes.length) return;
      // If this boundary is nested inside another boundary being suspended, the outer branch subsumes it.
      const outerRoot = suspendedRoots.filter((outer) => root.path.indexOf(outer) !== -1)[0];
      if (outerRoot) {
        const existingInner = keepAlive.findBranch(root);
        if (existingInner) plan.exit.push(existingInner);
        return;
      }
      const ancestors = PathUtils.keepAliveAncestors(fromPath, root);
      if (PathUtils.reloadAffectsNodes(nodes, root, reloadState) || !PathUtils.ancestorsStable(ancestors, toPath)) {
        // The ancestors no longer stand: truly exit this branch (children first via the exit hook ordering)
        nodes.forEach((node) => exitingExtra.push(node));
        return;
      }
      // A previously suspended variant of the same root is replaced by this new suspension (one variant per root).
      const existing = keepAlive.findBranch(root);
      if (existing) plan.exit.push(existing);
      plan.suspend.push(keepAlive.createBranch(root, nodes, ancestors));
      suspendedRoots.push(root);
      nodes.forEach((node) => suspended.push(node));
    });

    // --- 5) Truly exit suspended branches which this transition invalidates ---
    // A branch is invalidated when it could not be restored but the transition targets its root state
    // (e.g. the root's non-dynamic params changed), or the branch's ancestors are being reloaded,
    // or the ancestors' non-dynamic params changed in the target path.
    const invalidated: KeptBranch[] = [];
    keepAlive.branches().forEach((branch) => {
      if (restored.indexOf(branch) !== -1) return;
      // A branch which is active in the from path is handled by the suspend step above
      if (activeRoots.indexOf(branch.rootState) !== -1) return;
      const targeted = !!nodeForState(toPath, branch.rootState);
      if (!targeted && !PathUtils.reloadAffects(branch, reloadState) && PathUtils.ancestorsStable(branch.ancestors, toPath)) {
        return;
      }
      invalidated.push(branch);
    });
    invalidated.forEach((branch) => {
      plan.exit.push(branch);
      branch.nodes.forEach((node) => exitingExtra.push(node));
    });

    // --- 6) `entering` is everything in `to` which is neither retained nor restored ---
    const entering = to.filter((node) => retained.indexOf(node) === -1);

    // The originally exiting nodes minus those that were suspended. A branch that was restored may also have
    // retained nodes in the from path (a no-op transition), so guard against double listing.
    const exiting = prior.exiting.filter((node) => suspended.indexOf(node) === -1 && to.indexOf(node) === -1);

    return {
      retained,
      exiting,
      exitingExtra,
      entering,
      to,
      suspended,
      reactivated: restoredNodes,
      keepAlivePlan: plan,
    };
  }

  /**
   * Returns the nearest `keepAlive` state in the given state's ancestor chain (including itself).
   *
   * This is the keep-alive boundary for a node.  Nested keep-alive states form nested boundaries:
   * when leaving an outer boundary, the outer branch is suspended (and captures the whole subtree);
   * when the outer boundary is retained but leaving an inner boundary, only the inner branch is suspended.
   */
  static keepAliveRoot(state: StateObject): StateObject {
    let current = state;
    while (current) {
      if (current.self && current.self.keepAlive) return current;
      current = current.parent;
    }
    return null;
  }

  /** Gets the ancestors of a keepAlive branch root from the from path */
  static keepAliveAncestors(fromPath: PathNode[], root: StateObject): KeepAliveAncestor[] {
    const idx = fromPath.map((node) => node.state).indexOf(root);
    return idx === -1
      ? []
      : fromPath.slice(0, idx).map((node) => ({ state: node.state, paramValues: extend({}, node.paramValues) }));
  }

  /** True if the non-dynamic parameter values of two nodes for the same state are equal */
  private static nonDynamicParamsMatch(nodeA: PathNode, nodeB: PathNode): boolean {
    return Param.changed(PathUtils.nonDynamicParams(nodeA), nodeA.paramValues, nodeB.paramValues).length === 0;
  }

  /** True if the branch's suspended ancestors still match the to path's (non-dynamic) parameter values */
  private static ancestorsMatch(toPath: PathNode[], branch: KeptBranch): boolean {
    return branch.ancestors.every((ancestor) => {
      const node = find(toPath, (n) => n.state === ancestor.state);
      if (!node) return false;
      return Param.changed(PathUtils.nonDynamicParams(node), node.paramValues, ancestor.paramValues).length === 0;
    });
  }

  /** True if an ancestor's non-dynamic parameter values still match the to path.
   *  An ancestor which is not part of the target path at all (navigation to an unrelated tree) doesn't affect it. */
  private static ancestorsStable(ancestors: KeepAliveAncestor[], toPath: PathNode[]): boolean {
    return ancestors.every((ancestor) => {
      const node = find(toPath, (n) => n.state === ancestor.state);
      if (!node) return true;
      return Param.changed(PathUtils.nonDynamicParams(node), node.paramValues, ancestor.paramValues).length === 0;
    });
  }

  /** True if the transition reloads the branch root, one of its ancestors, or a state within the branch */
  private static reloadAffects(branch: KeptBranch, reloadState: StateObject): boolean {
    if (!reloadState) return false;
    return PathUtils.reloadAffectsNodes(branch.nodes, branch.rootState, reloadState);
  }

  /** @internal */
  static reloadAffectsNodes(nodes: PathNode[], rootState: StateObject, reloadState: StateObject): boolean {
    if (!reloadState) return false;
    // reload of an ancestor of the branch root
    if (rootState.includes[reloadState.name]) return true;
    // reload of the branch root or one of its active descendants
    return nodes.some((node) => node.state.name === reloadState.name || !!node.state.includes[reloadState.name]);
  }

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
  static matching(pathA: PathNode[], pathB: PathNode[], paramsFn?: GetParamsFn): PathNode[] {
    let done = false;
    const tuples: PathNode[][] = arrayTuples(pathA, pathB);
    return tuples.reduce((matching, [nodeA, nodeB]) => {
      done = done || !nodeA.equals(nodeB, paramsFn);
      return done ? matching : matching.concat(nodeA);
    }, []);
  }

  /**
   * Returns true if two paths are identical.
   *
   * @param pathA
   * @param pathB
   * @param paramsFn a function that returns which parameters should be considered when comparing
   * @returns true if the the states and parameter values for both paths are identical
   */
  static equals(pathA: PathNode[], pathB: PathNode[], paramsFn?: GetParamsFn): boolean {
    return pathA.length === pathB.length && PathUtils.matching(pathA, pathB, paramsFn).length === pathA.length;
  }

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
  static subPath(path: PathNode[], predicate: Predicate<PathNode>): PathNode[] {
    const node = find(path, predicate);
    const elementIdx = path.indexOf(node);
    return elementIdx === -1 ? undefined : path.slice(0, elementIdx + 1);
  }

  /** Gets the raw parameter values from a path */
  static paramValues = (path: PathNode[]) => path.reduce((acc, node) => extend(acc, node.paramValues), {});
}
