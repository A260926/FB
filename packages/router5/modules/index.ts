import createRouter from './createRouter'
import { RouteNode } from 'route-node'
import transitionPath from 'router5-transition-path'
import { constants, errorCodes, ErrorCodes, Constants } from './constants'
import cloneRouter from './clone'

// Types
export {
    Route,
    Options,
    ActivationFn,
    ActivationFnFactory,
    Router,
    Plugin,
    PluginFactory,
    Middleware,
    SubscribeState,
    SubscribeFn,
    Listener,
    Subscription,
    ParamType,
    ParamTypes,
    ParamTypeRegistry,
    ParamComparisonContext
} from './types/router'
export { State, StateMeta, NavigationOptions } from './types/base'

export { getParamType, paramsEqual } from 'router5-transition-path'

export {
    createRouter,
    cloneRouter,
    RouteNode,
    transitionPath,
    constants,
    errorCodes,
    ErrorCodes,
    Constants
}

export default createRouter
