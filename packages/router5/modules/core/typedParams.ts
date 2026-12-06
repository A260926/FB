import * as pathParser from 'path-parser'
import { nameToIDs } from 'router5-transition-path'
import { Router, ParamType, ParamTypes } from '../types/router'
import { Params } from '../types/base'

const hasOwn = (obj, key) =>
    Object.prototype.hasOwnProperty.call(obj, key)

const isObject = value =>
    value !== null && typeof value === 'object' && !Array.isArray(value)

/**
 * Collect the param names declared by a route's own path (url params, splat,
 * matrix and query params).
 */
export function getPathParamNames(path: string): string[] {
    const cleaned = path && path.charAt(0) === '~' ? path.slice(1) : path
    if (!cleaned) return []

    try {
        const parser = new pathParser.Path(cleaned)
        return parser.params.slice()
    } catch (_) {
        return []
    }
}

/**
 * A param type declaration is only valid if it names a param declared by the
 * route's own path or query string.
 */
function validateParamTypeSpec(
    routeName: string,
    paramName: string,
    spec: ParamType
) {
    if (!isObject(spec)) {
        throw new Error(
            `[router5][paramTypes] Param type '${paramName}' on route '${routeName}' must be an object`
        )
    }

    const allowed = ['encode', 'decode', 'equals']
    Object.keys(spec).forEach(key => {
        if (allowed.indexOf(key) === -1) {
            throw new Error(
                `[router5][paramTypes] Unknown property '${key}' in param type '${paramName}' on route '${routeName}'`
            )
        }
        if (typeof spec[key] !== 'function') {
            throw new Error(
                `[router5][paramTypes] '${key}' of param type '${paramName}' on route '${routeName}' must be a function`
            )
        }
    })
}

/**
 * Register typed params declared by a route. Declarations are inherited by
 * descendants, and a param may only have a single owner along an ancestor
 * chain.
 */
export function registerParamTypes(
    router: Router,
    routeName: string,
    routePath: string,
    paramTypes: ParamTypes
) {
    if (!routeName) return
    if (!isObject(paramTypes)) {
        throw new Error(
            `[router5][paramTypes] paramTypes on route '${routeName}' must be an object`
        )
    }

    const declared = getPathParamNames(routePath)
    const ids = nameToIDs(routeName)
    const registry = router.config.paramTypes

    Object.keys(paramTypes).forEach(paramName => {
        const spec = paramTypes[paramName]
        validateParamTypeSpec(routeName, paramName, spec)

        if (declared.indexOf(paramName) === -1) {
            throw new Error(
                `[router5][paramTypes] Param '${paramName}' is not declared by the path of route '${routeName}'`
            )
        }

        // Ancestor declarations already own this param
        for (let i = 0; i < ids.length - 1; i += 1) {
            const ancestorTypes = registry[ids[i]]
            if (ancestorTypes && hasOwn(ancestorTypes, paramName)) {
                throw new Error(
                    `[router5][paramTypes] Param '${paramName}' is already declared by ancestor route '${ids[i]}'`
                )
            }
        }

        // Descendants added previously could already own this param
        Object.keys(registry).forEach(otherRoute => {
            if (
                otherRoute.indexOf(routeName + '.') === 0 &&
                hasOwn(registry[otherRoute], paramName)
            ) {
                throw new Error(
                    `[router5][paramTypes] Param '${paramName}' is already declared by descendant route '${otherRoute}'`
                )
            }
        })

        if (!registry[routeName]) registry[routeName] = {}
        registry[routeName][paramName] = {
            ...(spec.encode ? { encode: spec.encode } : {}),
            ...(spec.decode ? { decode: spec.decode } : {}),
            ...(spec.equals ? { equals: spec.equals } : {})
        }
    })
}

/**
 * Resolve the owner (nearest ancestor) of a param for a given route.
 */
export function getParamOwner(
    router: Router,
    routeName: string,
    paramName: string
): string | undefined {
    const registry = router.config.paramTypes || {}
    const ids = nameToIDs(routeName)

    for (let i = ids.length - 1; i >= 0; i -= 1) {
        const types = registry[ids[i]]
        if (types && hasOwn(types, paramName)) return ids[i]
    }

    return undefined
}

export function getParamType(
    router: Router,
    routeName: string,
    paramName: string
): ParamType | undefined {
    const owner = getParamOwner(router, routeName, paramName)
    if (owner === undefined) return undefined
    return router.config.paramTypes[owner][paramName]
}

/**
 * Names of params which have a type rule applicable to `routeName`.
 */
export function getTypedParamNames(router: Router, routeName: string) {
    const registry = router.config.paramTypes || {}
    return nameToIDs(routeName).reduce((names: string[], id) => {
        const types = registry[id]
        return types ? names.concat(Object.keys(types)) : names
    }, [])
}

export function hasTypedParams(router: Router, routeName: string): boolean {
    return getTypedParamNames(router, routeName).length > 0
}

/**
 * Apply type encoders to a copy of `params`. The caller's object is never
 * mutated. Values already absent from `params` are left untouched.
 */
export function encodeTypedParams(
    router: Router,
    routeName: string,
    params: Params
): Params {
    const routeTypes = getTypedParamNames(router, routeName)
    if (!routeTypes.length) return { ...params }

    const encoded = { ...params }
    routeTypes.forEach(paramName => {
        if (!hasOwn(params, paramName)) return
        const type = getParamType(router, routeName, paramName)
        if (type && typeof type.encode === 'function') {
            encoded[paramName] = type.encode(params[paramName])
        }
    })

    return encoded
}

/**
 * Apply type decoders to a copy of `params`. The caller's object is never
 * mutated. Values already absent from `params` are left untouched.
 */
export function decodeTypedParams(
    router: Router,
    routeName: string,
    params: Params
): Params {
    const routeTypes = getTypedParamNames(router, routeName)
    if (!routeTypes.length) return { ...params }

    const decoded = { ...params }
    routeTypes.forEach(paramName => {
        if (!hasOwn(params, paramName)) return
        const type = getParamType(router, routeName, paramName)
        if (type && typeof type.decode === 'function') {
            decoded[paramName] = type.decode(params[paramName])
        }
    })

    return decoded
}

export function paramValuesEqual(
    router: Router,
    routeName: string,
    paramName: string,
    a: any,
    b: any
): boolean {
    const type = getParamType(router, routeName, paramName)

    if (type) {
        if (typeof type.equals === 'function') return type.equals(a, b)
        if (typeof type.encode === 'function') {
            try {
                return type.encode(a) === type.encode(b)
            } catch (_) {
                return a === b
            }
        }
    }

    return a === b
}

/**
 * Comparison context for standalone transitionPath / shouldUpdateNode use.
 * It exposes the router's typed param semantics without embedding functions
 * into state snapshots.
 */
export function getComparisonContext(router: Router) {
    return {
        paramTypes: router.config.paramTypes,
        getParamType: (routeName: string, paramName: string) =>
            getParamType(router, routeName, paramName),
        equals: (routeName: string, paramName: string, a: any, b: any) =>
            paramValuesEqual(router, routeName, paramName, a, b)
    }
}
