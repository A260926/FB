import { RouteNode } from 'route-node'
import { constants } from '../constants'
import { Router, Route } from '../types/router'
import {
    registerParamTypes,
    decodeTypedParams,
    encodeTypedParams
} from './typedParams'

export default function withRoutes<Dependencies>(
    routes: Array<Route<Dependencies>> | RouteNode
) {
    return (router: Router<Dependencies>): Router<Dependencies> => {
        router.forward = (fromRoute, toRoute) => {
            router.config.forwardMap[fromRoute] = toRoute

            return router
        }

        const rootNode =
            routes instanceof RouteNode
                ? routes
                : new RouteNode('', '', routes, { onAdd: onRouteAdded })

        function onRouteAdded(route) {
            if (route.canActivate)
                router.canActivate(route.name, route.canActivate)

            if (route.forwardTo) router.forward(route.name, route.forwardTo)

            if (route.decodeParams)
                router.config.decoders[route.name] = route.decodeParams

            if (route.encodeParams)
                router.config.encoders[route.name] = route.encodeParams

            if (route.defaultParams)
                router.config.defaultParams[route.name] = route.defaultParams

            if (route.paramTypes)
                registerParamTypes(
                    router,
                    route.name,
                    route.path,
                    route.paramTypes
                )
        }

        // Register param types for a pre-built RouteNode tree.
        if (routes instanceof RouteNode) {
            const registerTree = (node: RouteNode, path: string) => {
                const fullName = node.parent
                    ? path
                        ? `${path}.${node.name}`
                        : node.name
                    : ''
                if (node.name !== undefined && node.name !== '') {
                    const paramTypes = (node as any).paramTypes
                    if (paramTypes) {
                        registerParamTypes(
                            router,
                            fullName,
                            node.path,
                            paramTypes
                        )
                    }
                }
                node.children.forEach(child => registerTree(child, fullName))
            }
            registerTree(rootNode, '')
        }

        router.rootNode = rootNode

        router.add = (routes, finalSort?) => {
            rootNode.add(routes, onRouteAdded, !finalSort)
            if (finalSort) {
                rootNode.sortDescendants()
            }
            return router
        }

        router.addNode = (name, path, canActivateHandler?) => {
            rootNode.addNode(name, path)
            if (canActivateHandler) router.canActivate(name, canActivateHandler)
            return router
        }

        router.isActive = (
            name,
            params = {},
            strictEquality = false,
            ignoreQueryParams = true
        ) => {
            const activeState = router.getState()

            if (!activeState) return false

            if (strictEquality || activeState.name === name) {
                return router.areStatesEqual(
                    router.makeState(name, params),
                    activeState,
                    ignoreQueryParams
                )
            }

            return router.areStatesDescendants(
                router.makeState(name, params),
                activeState
            )
        }

        router.buildPath = (route, params = {}, encode = true) => {
            if (route === constants.UNKNOWN_ROUTE) {
                return params.path
            }

            const paramsWithDefault = {
                ...router.config.defaultParams[route],
                ...params
            }

            const {
                trailingSlashMode,
                queryParamsMode,
                queryParams
            } = router.getOptions()
            const encodedParams = router.config.encoders[route]
                ? router.config.encoders[route](paramsWithDefault)
                : paramsWithDefault
            const finalParams = encode
                ? encodeTypedParams(router, route, encodedParams)
                : encodedParams

            return router.rootNode.buildPath(route, finalParams, {
                trailingSlashMode,
                queryParamsMode,
                queryParams,
                urlParamsEncoding: router.getOptions().urlParamsEncoding
            })
        }

        router.matchPath = (path, source) => {
            const options = router.getOptions()
            const match = router.rootNode.matchPath(path, options)

            if (match) {
                const { name, params, meta } = match

                let typedParams
                try {
                    typedParams = decodeTypedParams(router, name, params)
                } catch (_) {
                    // A failed typed decode must not produce a state.
                    return null
                }

                const decodedParams = router.config.decoders[name]
                    ? router.config.decoders[name](typedParams)
                    : typedParams
                const {
                    name: routeName,
                    params: routeParams
                } = router.forwardState(name, decodedParams)
                const builtPath =
                    options.rewritePathOnMatch === false
                        ? path
                        : router.buildPath(routeName, routeParams)

                return router.makeState(routeName, routeParams, builtPath, {
                    params: meta,
                    source
                })
            }

            return null
        }

        router.setRootPath = rootPath => {
            router.rootNode.setPath(rootPath)
        }

        return router
    }
}
