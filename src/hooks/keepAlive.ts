import { Transition } from '../transition/transition';
import { TransitionService } from '../transition/transitionService';
import { TransitionHookFn } from '../transition/interface';

/**
 * A [[TransitionHookFn]] which commits the staged keep-alive plan after a successful transition.
 *
 * While a transition is being created, [[PathUtils.treeChanges]] stages the set of branches to suspend,
 * restore and exit on the transition's `keepAlivePlan`.  Those changes are only applied once the
 * transition succeeds.  A transition which is blocked (e.g. an `onBefore` hook returns `false`) or whose
 * resolve fails therefore leaves all previously suspended branches intact and recoverable.
 */
const commitKeepAlivePlan: TransitionHookFn = (trans: Transition) => {
  const plan = trans.treeChanges().keepAlivePlan;
  if (plan) trans.router.keepAliveService.commit(plan);
};

export const registerKeepAlivePlanHook = (transitionService: TransitionService) =>
  transitionService.onSuccess({}, commitKeepAlivePlan, { priority: -1000 });
