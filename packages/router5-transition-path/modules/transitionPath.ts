export interface SegementParams {
    [key: string]: string
}

export interface State {
    name: string
    params?: {
        [key: string]: any
    }
    meta?: {
        options?: {
            [key: string]: boolean
        }
        params?: {
            [key: string]: SegementParams
        }
    }
    [key: string]: any
}

export interface ParamType {
    encode?(value: any): any
    decode?(value: any): any
    equals?(a: any, b: any): boolean
}

export interface ParamTypes {
    [paramName: string]: ParamType
}

/**
 * Param types keyed by route name. A type declared on a route applies to all
 * of that route's descendants.
 */
export interface ParamTypeRegistry {
    [routeName: string]: ParamTypes
}

export interface ParamComparisonContext {
    paramTypes?: ParamTypeRegistry
    equals?(routeName: string, paramName: string, a: any, b: any): boolean
    getParamType?(routeName: string, paramName: string): ParamType | undefined
}

export interface TransitionPath {
    intersection: string
    toDeactivate: string[]
    toActivate: string[]
}

export const nameToIDs = (name: string): string[] =>
    name
        .split('.')
        .reduce(
            (ids: string[], name: string) =>
                ids.concat(
                    ids.length ? ids[ids.length - 1] + '.' + name : name
                ),
            []
        )

const exists = val => val !== undefined && val !== null

const hasMetaParams = state => state && state.meta && state.meta.params

const extractSegmentParams = (name: string, state: State): SegementParams => {
    if (!hasMetaParams(state) || !exists(state.meta.params[name])) return {}

    return Object.keys(state.meta.params[name]).reduce((params, p) => {
        params[p] = state.params[p]
        return params
    }, {})
}

const registryFromContext = (
    context?: ParamComparisonContext | ParamTypeRegistry
): ParamTypeRegistry | undefined => {
    if (!context) return undefined
    if ((context as ParamComparisonContext).paramTypes)
        return (context as ParamComparisonContext).paramTypes
    return context as ParamTypeRegistry
}

/**
 * Resolve the param type which owns `paramName` for a route. The nearest
 * ancestor declaring a type for the param wins; declarations are validated
 * to be unique along an ancestor chain.
 */
export const getParamType = (
    context: ParamComparisonContext | ParamTypeRegistry | undefined,
    routeName: string,
    paramName: string
): ParamType | undefined => {
    if (!context) return undefined

    if (typeof (context as ParamComparisonContext).getParamType === 'function') {
        return (context as ParamComparisonContext).getParamType(
            routeName,
            paramName
        )
    }

    const registry = registryFromContext(context)
    if (!registry) return undefined

    const ids = nameToIDs(routeName)
    for (let i = ids.length - 1; i >= 0; i -= 1) {
        const types = registry[ids[i]]
        if (types && types[paramName]) return types[paramName]
    }

    return undefined
}

/**
 * Compare two param values using the typed param rules supplied by `context`.
 * Untyped params fall back to strict equality, preserving existing behaviour.
 */
export const paramsEqual = (
    context: ParamComparisonContext | ParamTypeRegistry | undefined,
    routeName: string,
    paramName: string,
    a: any,
    b: any
): boolean => {
    if (
        context &&
        typeof (context as ParamComparisonContext).equals === 'function'
    ) {
        return (context as ParamComparisonContext).equals(
            routeName,
            paramName,
            a,
            b
        )
    }

    const type = getParamType(context, routeName, paramName)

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

export default function transitionPath(
    toState: State,
    fromState: State | null,
    context?: ParamComparisonContext | ParamTypeRegistry
): TransitionPath {
    const toStateOptions =
        (toState.meta && toState.meta && toState.meta.options) || {}
    const fromStateIds = fromState ? nameToIDs(fromState.name) : []
    const toStateIds = nameToIDs(toState.name)
    const maxI = Math.min(fromStateIds.length, toStateIds.length)

    function pointOfDifference() {
        let i
        for (i = 0; i < maxI; i += 1) {
            const left = fromStateIds[i]
            const right = toStateIds[i]

            if (left !== right) return i

            const leftParams = extractSegmentParams(left, toState)
            const rightParams = extractSegmentParams(right, fromState)

            if (
                Object.keys(leftParams).length !==
                Object.keys(rightParams).length
            )
                return i
            if (Object.keys(leftParams).length === 0) continue

            const different = Object.keys(leftParams).some(
                p =>
                    !paramsEqual(context, left, p, leftParams[p], rightParams[p])
            )
            if (different) {
                return i
            }
        }

        return i
    }

    let i
    if (!fromState || toStateOptions.reload) {
        i = 0
    } else if (!hasMetaParams(fromState) && !hasMetaParams(toState)) {
        i = 0
    } else {
        i = pointOfDifference()
    }

    const toDeactivate = fromStateIds.slice(i).reverse()
    const toActivate = toStateIds.slice(i)

    const intersection = fromState && i > 0 ? fromStateIds[i - 1] : ''

    return {
        intersection,
        toDeactivate,
        toActivate
    }
}
