import { Router } from '../types/router'
import { State } from '../types/base'
import { constants } from '../constants'
import { paramsEqual } from 'router5-transition-path'
import {
    getComparisonContext,
    getParamType,
    encodeTypedParams,
    decodeTypedParams,
    hasTypedParams
} from './typedParams'

export default function withState<Dependencies>(
    router: Router<Dependencies>
): Router<Dependencies> {
    let stateId = 0
    let routerState: State | null = null

    router.getState = () => routerState

    router.setState = state => {
        routerState = state
    }

    router.makeState = (name, params, path, meta, forceId) => ({
        name,
        params: {
            ...router.config.defaultParams[name],
            ...params
        },
        path,
        meta: meta
            ? {
                  ...meta,
                  id: forceId === undefined ? ++stateId : forceId
              }
            : undefined
    })

    router.makeNotFoundState = (path, options) =>
        router.makeState(constants.UNKNOWN_ROUTE, { path }, path, {
            options
        })

    const resolveEquals = context => (
        routeName: string,
        paramName: string,
        a: any,
        b: any
    ) =>
        paramsEqual(
            context || router.getParamComparisonContext(),
            routeName,
            paramName,
            a,
            b
        )

    router.areStatesEqual = (
        state1,
        state2,
        ignoreQueryParams = true,
        context?
    ) => {
        if (state1.name !== state2.name) return false

        const equals = resolveEquals(context)

        const getUrlParams = name =>
            router.rootNode
                //@ts-ignore
                .getSegmentsByName(name)
                .map(segment => segment.parser['urlParams'])
                .reduce((params, p) => params.concat(p), [])

        const state1Params = ignoreQueryParams
            ? getUrlParams(state1.name)
            : Object.keys(state1.params)
        const state2Params = ignoreQueryParams
            ? getUrlParams(state2.name)
            : Object.keys(state2.params)

        return (
            state1Params.length === state2Params.length &&
            state1Params.every(p =>
                equals(state1.name, p, state1.params[p], state2.params[p])
            )
        )
    }

    router.areStatesDescendants = (parentState, childState, context?) => {
        const regex = new RegExp('^' + parentState.name + '\\.(.*)$')
        if (!regex.test(childState.name)) return false

        const equals = resolveEquals(context)

        // If child state name extends parent state name, and all parent state
        // params are equal in child state params.
        return Object.keys(parentState.params).every(p =>
            equals(
                parentState.name,
                p,
                parentState.params[p],
                childState.params[p]
            )
        )
    }

    router.getParamComparisonContext = () => getComparisonContext(router)

    router.getParamType = (routeName, paramName) =>
        getParamType(router, routeName, paramName)

    router.serializeState = state => {
        if (!state) return state

        const hasTypes = hasTypedParams(router, state.name)
        const serialized = {
            ...state,
            params: encodeTypedParams(router, state.name, state.params)
        }

        // Mark the wire format only when a typed param is in play, so
        // untyped history entries stay byte-identical to legacy ones.
        if (hasTypes) {
            serialized.meta = {
                ...(state.meta || {}),
                typedParams: true
            }
        }

        return serialized
    }

    router.deserializeState = state => {
        // Legacy history entries predate typed serialization: use their
        // params as-is so old snapshots keep working.
        const typed = state && state.meta && state.meta.typedParams === true
        if (!typed) return state

        const { typedParams, ...meta } = state.meta

        return {
            ...state,
            params: decodeTypedParams(router, state.name, state.params),
            meta: Object.keys(meta).length ? meta : undefined
        }
    }

    router.forwardState = (routeName, routeParams) => {
        const name = router.config.forwardMap[routeName] || routeName
        const params = {
            ...router.config.defaultParams[routeName],
            ...router.config.defaultParams[name],
            ...routeParams
        }

        return {
            name,
            params
        }
    }

    router.buildState = (routeName, routeParams) => {
        const { name, params } = router.forwardState(routeName, routeParams)

        return router.rootNode.buildState(name, params)
    }

    return router
}
