import type { Scope } from '@interactjs/core/scope'

/* eslint-disable import/no-duplicates -- for typescript module augmentations */
import './base'
import './dragAxis'
import './hold'
import './takeover'

import autoStart from './base'
import dragAxis from './dragAxis'
import hold from './hold'
import takeover from './takeover'
/* eslint-enable import/no-duplicates */

export default {
  id: 'auto-start',
  install(scope: Scope) {
    scope.usePlugin(autoStart)
    scope.usePlugin(hold)
    scope.usePlugin(dragAxis)
    scope.usePlugin(takeover)
  },
}
