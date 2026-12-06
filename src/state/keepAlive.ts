import { removeFrom } from '../common/common';
import { RawParams } from '../params/interface';
import { PathNode } from '../path/pathNode';
import { StateObject } from './stateObject';

/**
 * A snapshot of an ancestor of a kept-alive branch.
 *
 * The ancestor (and its non-dynamic parameter values) is stored when a branch is suspended.
 * The branch may only be reactivated if the ancestor states are still present (and their
 * non-dynamic parameter values are unchanged) in the path targeted by a later transition.
 */
export interface KeepAliveAncestor {
  state: StateObject;
  paramValues: RawParams;
}

/**
 * A branch of the state tree which was suspended because its root state was declared with
 * `keepAlive: true`.
 *
 * The [[PathNode]] objects (and therefore their [[Resolvable]] and [[ViewConfig]] objects) are
 * retained verbatim.  When the branch is reactivated, those same objects are grafted back into
 * the transition's "to" path, so resolves and views are not recreated.
 */
export interface KeptBranch {
  id: number;
  /** The state that was declared with `keepAlive: true` */
  rootState: StateObject;
  /** The active PathNodes that were suspended (root state through deepest active descendant) */
  nodes: PathNode[];
  /** The (suspended-time) ancestor path above the root state */
  ancestors: KeepAliveAncestor[];
}

/**
 * The changes a transition makes to the suspended-branch registry.
 *
 * These are staged while the transition is being created and committed only when the transition
 * succeeds.  A transition which is blocked (e.g., by an `onBefore` hook) or whose resolve fails
 * therefore leaves all previously suspended branches intact and recoverable.
 */
export interface KeepAlivePlan {
  /** Branches to register as suspended (the root was left for another branch) */
  suspend: KeptBranch[];
  /** Branches which are being reactivated and should be removed from the suspended registry */
  restore: KeptBranch[];
  /** Branches which are being truly exited (invalidated) and should be removed */
  exit: KeptBranch[];
}

/**
 * Per-router registry of suspended (kept alive) branches.
 *
 * Every [[UIRouter]] instance gets its own service, so keep-alive data is never shared between
 * routers.  Branches are keyed by their root state; two different workspaces therefore never
 * share a suspended branch.
 */
export class KeepAliveService {
  /** @internal */
  private _branches: KeptBranch[] = [];
  /** @internal */
  private _nextId = 0;

  /** @internal Returns all currently suspended branches */
  branches(): KeptBranch[] {
    return this._branches.slice();
  }

  /** @internal Finds the suspended branch for a branch root state, if any */
  findBranch(rootState: StateObject): KeptBranch {
    return this._branches.filter((branch) => branch.rootState === rootState)[0];
  }

  /**
   * Creates (but does not register) a suspended branch.
   *
   * Registration is deferred until the transition succeeds; see [[KeepAlivePlan]].
   * @internal
   */
  createBranch(rootState: StateObject, nodes: PathNode[], ancestors: KeepAliveAncestor[]): KeptBranch {
    return { id: this._nextId++, rootState, nodes, ancestors };
  }

  /**
   * Commits a staged plan.
   *
   * Restored and exited branches are removed, and suspended branches are registered (replacing any
   * older suspended variant of the same root state).
   * @internal
   */
  commit(plan: KeepAlivePlan) {
    plan.restore.forEach((branch) => this.removeBranch(branch));
    plan.exit.forEach((branch) => this.removeBranch(branch));
    plan.suspend.forEach((branch) => this.addBranch(branch));
  }

  /** @internal */
  private addBranch(branch: KeptBranch) {
    // A root state may have only one suspended variant at a time
    this._branches = this._branches.filter((b) => b.rootState !== branch.rootState);
    this._branches.push(branch);
  }

  /** @internal */
  removeBranch(branch: KeptBranch) {
    removeFrom(this._branches)(branch);
  }

  /** @internal */
  clear() {
    this._branches = [];
  }

  /** @internal */
  dispose() {
    this.clear();
  }
}
