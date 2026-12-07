"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.ErrorResponseImpl = exports.replace = exports.redirectDocument = exports.redirect = exports.defer = exports.DeferredData = exports.AbortedDeferredError = exports.DataWithResponseInit = exports.json = exports.normalizeHash = exports.normalizeSearch = exports.normalizePathname = exports.joinPaths = exports.immutableRouteKeys = exports.ResultType = void 0;
exports.convertRoutesToDataRoutes = convertRoutesToDataRoutes;
exports.matchRoutes = matchRoutes;
exports.matchRoutesImpl = matchRoutesImpl;
exports.convertRouteMatchToUiMatch = convertRouteMatchToUiMatch;
exports.generatePath = generatePath;
exports.matchPath = matchPath;
exports.decodePath = decodePath;
exports.stripBasename = stripBasename;
exports.resolvePath = resolvePath;
exports.getPathContributingMatches = getPathContributingMatches;
exports.getResolveToMatches = getResolveToMatches;
exports.resolveTo = resolveTo;
exports.getToPathname = getToPathname;
exports.data = data;
exports.isRouteErrorResponse = isRouteErrorResponse;
const history_1 = require("./history");
var ResultType;
(function (ResultType) {
    ResultType["data"] = "data";
    ResultType["deferred"] = "deferred";
    ResultType["redirect"] = "redirect";
    ResultType["error"] = "error";
})(ResultType || (exports.ResultType = ResultType = {}));
exports.immutableRouteKeys = new Set([
    "lazy",
    "caseSensitive",
    "path",
    "id",
    "index",
    "children",
]);
function isIndexRoute(route) {
    return route.index === true;
}
// Walk the route tree generating unique IDs where necessary, so we are working
// solely with AgnosticDataRouteObject's within the Router
function convertRoutesToDataRoutes(routes, mapRouteProperties, parentPath = [], manifest = {}) {
    return routes.map((route, index) => {
        let treePath = [...parentPath, String(index)];
        let id = typeof route.id === "string" ? route.id : treePath.join("-");
        (0, history_1.invariant)(route.index !== true || !route.children, `Cannot specify children on an index route`);
        (0, history_1.invariant)(!manifest[id], `Found a route id collision on id "${id}".  Route ` +
            "id's must be globally unique within Data Router usages");
        if (isIndexRoute(route)) {
            let indexRoute = {
                ...route,
                ...mapRouteProperties(route),
                id,
            };
            manifest[id] = indexRoute;
            return indexRoute;
        }
        else {
            let pathOrLayoutRoute = {
                ...route,
                ...mapRouteProperties(route),
                id,
                children: undefined,
            };
            manifest[id] = pathOrLayoutRoute;
            if (route.children) {
                pathOrLayoutRoute.children = convertRoutesToDataRoutes(route.children, mapRouteProperties, treePath, manifest);
            }
            return pathOrLayoutRoute;
        }
    });
}
/**
 * Matches the given routes to a location and returns the match data.
 *
 * @see https://reactrouter.com/v6/utils/match-routes
 */
function matchRoutes(routes, locationArg, basename = "/") {
    return matchRoutesImpl(routes, locationArg, basename, false);
}
function matchRoutesImpl(routes, locationArg, basename, allowPartial) {
    let location = typeof locationArg === "string" ? (0, history_1.parsePath)(locationArg) : locationArg;
    let pathname = stripBasename(location.pathname || "/", basename);
    if (pathname == null) {
        return null;
    }
    let branches = flattenRoutes(routes);
    rankRouteBranches(branches);
    let matches = null;
    for (let i = 0; matches == null && i < branches.length; ++i) {
        // Incoming pathnames are generally encoded from either window.location
        // or from router.navigate, but we want to match against the unencoded
        // paths in the route definitions.  Memory router locations won't be
        // encoded here but there also shouldn't be anything to decode so this
        // should be a safe operation.  This avoids needing matchRoutes to be
        // history-aware.
        let decoded = decodePath(pathname);
        matches = matchRouteBranch(branches[i], decoded, allowPartial);
    }
    return matches;
}
function convertRouteMatchToUiMatch(match, loaderData) {
    let { route, pathname, params } = match;
    return {
        id: route.id,
        pathname,
        params,
        data: loaderData[route.id],
        handle: route.handle,
    };
}
function flattenRoutes(routes, branches = [], parentsMeta = [], parentPath = "") {
    let flattenRoute = (route, index, relativePath) => {
        let meta = {
            relativePath: relativePath === undefined ? route.path || "" : relativePath,
            caseSensitive: route.caseSensitive === true,
            childrenIndex: index,
            route,
        };
        if (meta.relativePath.startsWith("/")) {
            (0, history_1.invariant)(meta.relativePath.startsWith(parentPath), `Absolute route path "${meta.relativePath}" nested under path ` +
                `"${parentPath}" is not valid. An absolute child route path ` +
                `must start with the combined path of all its parent routes.`);
            meta.relativePath = meta.relativePath.slice(parentPath.length);
        }
        let path = (0, exports.joinPaths)([parentPath, meta.relativePath]);
        let routesMeta = parentsMeta.concat(meta);
        // Add the children before adding this route to the array, so we traverse the
        // route tree depth-first and child routes appear before their parents in
        // the "flattened" version.
        if (route.children && route.children.length > 0) {
            (0, history_1.invariant)(
            // Our types know better, but runtime JS may not!
            // @ts-expect-error
            route.index !== true, `Index routes must not have child routes. Please remove ` +
                `all child routes from route path "${path}".`);
            flattenRoutes(route.children, branches, routesMeta, path);
        }
        // Routes without a path shouldn't ever match by themselves unless they are
        // index routes, so don't add them to the list of possible branches.
        if (route.path == null && !route.index) {
            return;
        }
        branches.push({
            path,
            score: computeScore(path, route.index),
            routesMeta,
        });
    };
    routes.forEach((route, index) => {
        // coarse-grain check for optional params
        if (route.path === "" || !route.path?.includes("?")) {
            flattenRoute(route, index);
        }
        else {
            for (let exploded of explodeOptionalSegments(route.path)) {
                flattenRoute(route, index, exploded);
            }
        }
    });
    return branches;
}
/**
 * Computes all combinations of optional path segments for a given path,
 * excluding combinations that are ambiguous and of lower priority.
 *
 * For example, `/one/:two?/three/:four?/:five?` explodes to:
 * - `/one/three`
 * - `/one/:two/three`
 * - `/one/three/:four`
 * - `/one/three/:five`
 * - `/one/:two/three/:four`
 * - `/one/:two/three/:five`
 * - `/one/three/:four/:five`
 * - `/one/:two/three/:four/:five`
 */
function explodeOptionalSegments(path) {
    let segments = path.split("/");
    if (segments.length === 0)
        return [];
    let [first, ...rest] = segments;
    // Optional path segments are denoted by a trailing `?`
    let isOptional = first.endsWith("?");
    // Compute the corresponding required segment: `foo?` -> `foo`
    let required = first.replace(/\?$/, "");
    if (rest.length === 0) {
        // Intepret empty string as omitting an optional segment
        // `["one", "", "three"]` corresponds to omitting `:two` from `/one/:two?/three` -> `/one/three`
        return isOptional ? [required, ""] : [required];
    }
    let restExploded = explodeOptionalSegments(rest.join("/"));
    let result = [];
    // All child paths with the prefix.  Do this for all children before the
    // optional version for all children, so we get consistent ordering where the
    // parent optional aspect is preferred as required.  Otherwise, we can get
    // child sections interspersed where deeper optional segments are higher than
    // parent optional segments, where for example, /:two would explode _earlier_
    // then /:one.  By always including the parent as required _for all children_
    // first, we avoid this issue
    result.push(...restExploded.map((subpath) => subpath === "" ? required : [required, subpath].join("/")));
    // Then, if this is an optional value, add all child versions without
    if (isOptional) {
        result.push(...restExploded);
    }
    // for absolute paths, ensure `/` instead of empty segment
    return result.map((exploded) => path.startsWith("/") && exploded === "" ? "/" : exploded);
}
function rankRouteBranches(branches) {
    branches.sort((a, b) => a.score !== b.score
        ? b.score - a.score // Higher score first
        : compareIndexes(a.routesMeta.map((meta) => meta.childrenIndex), b.routesMeta.map((meta) => meta.childrenIndex)));
}
const paramRe = /^:[\w-]+$/;
const dynamicSegmentValue = 3;
const indexRouteValue = 2;
const emptySegmentValue = 1;
const staticSegmentValue = 10;
const splatPenalty = -2;
const isSplat = (s) => s === "*";
function computeScore(path, index) {
    let segments = path.split("/");
    let initialScore = segments.length;
    if (segments.some(isSplat)) {
        initialScore += splatPenalty;
    }
    if (index) {
        initialScore += indexRouteValue;
    }
    return segments
        .filter((s) => !isSplat(s))
        .reduce((score, segment) => score +
        (paramRe.test(segment)
            ? dynamicSegmentValue
            : segment === ""
                ? emptySegmentValue
                : staticSegmentValue), initialScore);
}
function compareIndexes(a, b) {
    let siblings = a.length === b.length && a.slice(0, -1).every((n, i) => n === b[i]);
    return siblings
        ? // If two routes are siblings, we should try to match the earlier sibling
            // first. This allows people to have fine-grained control over the matching
            // behavior by simply putting routes with identical paths in the order they
            // want them tried.
            a[a.length - 1] - b[b.length - 1]
        : // Otherwise, it doesn't really make sense to rank non-siblings by index,
            // so they sort equally.
            0;
}
function matchRouteBranch(branch, pathname, allowPartial = false) {
    let { routesMeta } = branch;
    let matchedParams = {};
    let matchedPathname = "/";
    let matches = [];
    for (let i = 0; i < routesMeta.length; ++i) {
        let meta = routesMeta[i];
        let end = i === routesMeta.length - 1;
        let remainingPathname = matchedPathname === "/"
            ? pathname
            : pathname.slice(matchedPathname.length) || "/";
        let match = matchPath({ path: meta.relativePath, caseSensitive: meta.caseSensitive, end }, remainingPathname);
        let route = meta.route;
        if (!match &&
            end &&
            allowPartial &&
            !routesMeta[routesMeta.length - 1].route.index) {
            match = matchPath({
                path: meta.relativePath,
                caseSensitive: meta.caseSensitive,
                end: false,
            }, remainingPathname);
        }
        if (!match) {
            return null;
        }
        Object.assign(matchedParams, match.params);
        matches.push({
            // TODO: Can this as be avoided?
            params: matchedParams,
            pathname: (0, exports.joinPaths)([matchedPathname, match.pathname]),
            pathnameBase: (0, exports.normalizePathname)((0, exports.joinPaths)([matchedPathname, match.pathnameBase])),
            route,
        });
        if (match.pathnameBase !== "/") {
            matchedPathname = (0, exports.joinPaths)([matchedPathname, match.pathnameBase]);
        }
    }
    return matches;
}
/**
 * Returns a path with params interpolated.
 *
 * @see https://reactrouter.com/v6/utils/generate-path
 */
function generatePath(originalPath, params = {}) {
    let path = originalPath;
    if (path.endsWith("*") && path !== "*" && !path.endsWith("/*")) {
        (0, history_1.warning)(false, `Route path "${path}" will be treated as if it were ` +
            `"${path.replace(/\*$/, "/*")}" because the \`*\` character must ` +
            `always follow a \`/\` in the pattern. To get rid of this warning, ` +
            `please change the route path to "${path.replace(/\*$/, "/*")}".`);
        path = path.replace(/\*$/, "/*");
    }
    // ensure `/` is added at the beginning if the path is absolute
    const prefix = path.startsWith("/") ? "/" : "";
    const stringify = (p) => p == null ? "" : typeof p === "string" ? p : String(p);
    const segments = path
        .split(/\/+/)
        .map((segment, index, array) => {
        const isLastSegment = index === array.length - 1;
        // only apply the splat if it's the last segment
        if (isLastSegment && segment === "*") {
            const star = "*";
            // Apply the splat
            return stringify(params[star]);
        }
        const keyMatch = segment.match(/^:([\w-]+)(\??)$/);
        if (keyMatch) {
            const [, key, optional] = keyMatch;
            let param = params[key];
            (0, history_1.invariant)(optional === "?" || param != null, `Missing ":${key}" param`);
            return stringify(param);
        }
        // Remove any optional markers from optional static segments
        return segment.replace(/\?$/g, "");
    })
        // Remove empty segments
        .filter((segment) => !!segment);
    return prefix + segments.join("/");
}
/**
 * Performs pattern matching on a URL pathname and returns information about
 * the match.
 *
 * @see https://reactrouter.com/v6/utils/match-path
 */
function matchPath(pattern, pathname) {
    if (typeof pattern === "string") {
        pattern = { path: pattern, caseSensitive: false, end: true };
    }
    let [matcher, compiledParams] = compilePath(pattern.path, pattern.caseSensitive, pattern.end);
    let match = pathname.match(matcher);
    if (!match)
        return null;
    let matchedPathname = match[0];
    let pathnameBase = matchedPathname.replace(/(.)\/+$/, "$1");
    let captureGroups = match.slice(1);
    let params = compiledParams.reduce((memo, { paramName, isOptional }, index) => {
        // We need to compute the pathnameBase here using the raw splat value
        // instead of using params["*"] later because it will be decoded then
        if (paramName === "*") {
            let splatValue = captureGroups[index] || "";
            pathnameBase = matchedPathname
                .slice(0, matchedPathname.length - splatValue.length)
                .replace(/(.)\/+$/, "$1");
        }
        const value = captureGroups[index];
        if (isOptional && !value) {
            memo[paramName] = undefined;
        }
        else {
            memo[paramName] = (value || "").replace(/%2F/g, "/");
        }
        return memo;
    }, {});
    return {
        params,
        pathname: matchedPathname,
        pathnameBase,
        pattern,
    };
}
function compilePath(path, caseSensitive = false, end = true) {
    (0, history_1.warning)(path === "*" || !path.endsWith("*") || path.endsWith("/*"), `Route path "${path}" will be treated as if it were ` +
        `"${path.replace(/\*$/, "/*")}" because the \`*\` character must ` +
        `always follow a \`/\` in the pattern. To get rid of this warning, ` +
        `please change the route path to "${path.replace(/\*$/, "/*")}".`);
    let params = [];
    let regexpSource = "^" +
        path
            .replace(/\/*\*?$/, "") // Ignore trailing / and /*, we'll handle it below
            .replace(/^\/*/, "/") // Make sure it has a leading /
            .replace(/[\\.*+^${}|()[\]]/g, "\\$&") // Escape special regex chars
            .replace(/\/:([\w-]+)(\?)?/g, (_, paramName, isOptional) => {
            params.push({ paramName, isOptional: isOptional != null });
            return isOptional ? "/?([^\\/]+)?" : "/([^\\/]+)";
        });
    if (path.endsWith("*")) {
        params.push({ paramName: "*" });
        regexpSource +=
            path === "*" || path === "/*"
                ? "(.*)$" // Already matched the initial /, just match the rest
                : "(?:\\/(.+)|\\/*)$"; // Don't include the / in params["*"]
    }
    else if (end) {
        // When matching to the end, ignore trailing slashes
        regexpSource += "\\/*$";
    }
    else if (path !== "" && path !== "/") {
        // If our path is non-empty and contains anything beyond an initial slash,
        // then we have _some_ form of path in our regex, so we should expect to
        // match only if we find the end of this path segment.  Look for an optional
        // non-captured trailing slash (to match a portion of the URL) or the end
        // of the path (if we've matched to the end).  We used to do this with a
        // word boundary but that gives false positives on routes like
        // /user-preferences since `-` counts as a word boundary.
        regexpSource += "(?:(?=\\/|$))";
    }
    else {
        // Nothing to match for "" or "/"
    }
    let matcher = new RegExp(regexpSource, caseSensitive ? undefined : "i");
    return [matcher, params];
}
function decodePath(value) {
    try {
        return value
            .split("/")
            .map((v) => decodeURIComponent(v).replace(/\//g, "%2F"))
            .join("/");
    }
    catch (error) {
        (0, history_1.warning)(false, `The URL path "${value}" could not be decoded because it is is a ` +
            `malformed URL segment. This is probably due to a bad percent ` +
            `encoding (${error}).`);
        return value;
    }
}
/**
 * @private
 */
function stripBasename(pathname, basename) {
    if (basename === "/")
        return pathname;
    if (!pathname.toLowerCase().startsWith(basename.toLowerCase())) {
        return null;
    }
    // We want to leave trailing slash behavior in the user's control, so if they
    // specify a basename with a trailing slash, we should support it
    let startIndex = basename.endsWith("/")
        ? basename.length - 1
        : basename.length;
    let nextChar = pathname.charAt(startIndex);
    if (nextChar && nextChar !== "/") {
        // pathname does not start with basename/
        return null;
    }
    return pathname.slice(startIndex) || "/";
}
/**
 * Returns a resolved path object relative to the given pathname.
 *
 * @see https://reactrouter.com/v6/utils/resolve-path
 */
function resolvePath(to, fromPathname = "/") {
    let { pathname: toPathname, search = "", hash = "", } = typeof to === "string" ? (0, history_1.parsePath)(to) : to;
    let pathname = toPathname
        ? toPathname.startsWith("/")
            ? toPathname
            : resolvePathname(toPathname, fromPathname)
        : fromPathname;
    return {
        pathname,
        search: (0, exports.normalizeSearch)(search),
        hash: (0, exports.normalizeHash)(hash),
    };
}
function resolvePathname(relativePath, fromPathname) {
    let segments = fromPathname.replace(/\/+$/, "").split("/");
    let relativeSegments = relativePath.split("/");
    relativeSegments.forEach((segment) => {
        if (segment === "..") {
            // Keep the root "" segment so the pathname starts at /
            if (segments.length > 1)
                segments.pop();
        }
        else if (segment !== ".") {
            segments.push(segment);
        }
    });
    return segments.length > 1 ? segments.join("/") : "/";
}
function getInvalidPathError(char, field, dest, path) {
    return (`Cannot include a '${char}' character in a manually specified ` +
        `\`to.${field}\` field [${JSON.stringify(path)}].  Please separate it out to the ` +
        `\`to.${dest}\` field. Alternatively you may provide the full path as ` +
        `a string in <Link to="..."> and the router will parse it for you.`);
}
/**
 * @private
 *
 * When processing relative navigation we want to ignore ancestor routes that
 * do not contribute to the path, such that index/pathless layout routes don't
 * interfere.
 *
 * For example, when moving a route element into an index route and/or a
 * pathless layout route, relative link behavior contained within should stay
 * the same.  Both of the following examples should link back to the root:
 *
 *   <Route path="/">
 *     <Route path="accounts" element={<Link to=".."}>
 *   </Route>
 *
 *   <Route path="/">
 *     <Route path="accounts">
 *       <Route element={<AccountsLayout />}>       // <-- Does not contribute
 *         <Route index element={<Link to=".."} />  // <-- Does not contribute
 *       </Route
 *     </Route>
 *   </Route>
 */
function getPathContributingMatches(matches) {
    return matches.filter((match, index) => index === 0 || (match.route.path && match.route.path.length > 0));
}
// Return the array of pathnames for the current route matches - used to
// generate the routePathnames input for resolveTo()
function getResolveToMatches(matches, v7_relativeSplatPath) {
    let pathMatches = getPathContributingMatches(matches);
    // When v7_relativeSplatPath is enabled, use the full pathname for the leaf
    // match so we include splat values for "." links.  See:
    // https://github.com/remix-run/react-router/issues/11052#issuecomment-1836589329
    if (v7_relativeSplatPath) {
        return pathMatches.map((match, idx) => idx === pathMatches.length - 1 ? match.pathname : match.pathnameBase);
    }
    return pathMatches.map((match) => match.pathnameBase);
}
/**
 * @private
 */
function resolveTo(toArg, routePathnames, locationPathname, isPathRelative = false) {
    let to;
    if (typeof toArg === "string") {
        to = (0, history_1.parsePath)(toArg);
    }
    else {
        to = { ...toArg };
        (0, history_1.invariant)(!to.pathname || !to.pathname.includes("?"), getInvalidPathError("?", "pathname", "search", to));
        (0, history_1.invariant)(!to.pathname || !to.pathname.includes("#"), getInvalidPathError("#", "pathname", "hash", to));
        (0, history_1.invariant)(!to.search || !to.search.includes("#"), getInvalidPathError("#", "search", "hash", to));
    }
    let isEmptyPath = toArg === "" || to.pathname === "";
    let toPathname = isEmptyPath ? "/" : to.pathname;
    let from;
    // Routing is relative to the current pathname if explicitly requested.
    //
    // If a pathname is explicitly provided in `to`, it should be relative to the
    // route context. This is explained in `Note on `<Link to>` values` in our
    // migration guide from v5 as a means of disambiguation between `to` values
    // that begin with `/` and those that do not. However, this is problematic for
    // `to` values that do not provide a pathname. `to` can simply be a search or
    // hash string, in which case we should assume that the navigation is relative
    // to the current location's pathname and *not* the route pathname.
    if (toPathname == null) {
        from = locationPathname;
    }
    else {
        let routePathnameIndex = routePathnames.length - 1;
        // With relative="route" (the default), each leading .. segment means
        // "go up one route" instead of "go up one URL segment".  This is a key
        // difference from how <a href> works and a major reason we call this a
        // "to" value instead of a "href".
        if (!isPathRelative && toPathname.startsWith("..")) {
            let toSegments = toPathname.split("/");
            while (toSegments[0] === "..") {
                toSegments.shift();
                routePathnameIndex -= 1;
            }
            to.pathname = toSegments.join("/");
        }
        from = routePathnameIndex >= 0 ? routePathnames[routePathnameIndex] : "/";
    }
    let path = resolvePath(to, from);
    // Ensure the pathname has a trailing slash if the original "to" had one
    let hasExplicitTrailingSlash = toPathname && toPathname !== "/" && toPathname.endsWith("/");
    // Or if this was a link to the current path which has a trailing slash
    let hasCurrentTrailingSlash = (isEmptyPath || toPathname === ".") && locationPathname.endsWith("/");
    if (!path.pathname.endsWith("/") &&
        (hasExplicitTrailingSlash || hasCurrentTrailingSlash)) {
        path.pathname += "/";
    }
    return path;
}
/**
 * @private
 */
function getToPathname(to) {
    // Empty strings should be treated the same as / paths
    return to === "" || to.pathname === ""
        ? "/"
        : typeof to === "string"
            ? (0, history_1.parsePath)(to).pathname
            : to.pathname;
}
/**
 * @private
 */
const joinPaths = (paths) => paths.join("/").replace(/\/\/+/g, "/");
exports.joinPaths = joinPaths;
/**
 * @private
 */
const normalizePathname = (pathname) => pathname.replace(/\/+$/, "").replace(/^\/*/, "/");
exports.normalizePathname = normalizePathname;
/**
 * @private
 */
const normalizeSearch = (search) => !search || search === "?"
    ? ""
    : search.startsWith("?")
        ? search
        : "?" + search;
exports.normalizeSearch = normalizeSearch;
/**
 * @private
 */
const normalizeHash = (hash) => !hash || hash === "#" ? "" : hash.startsWith("#") ? hash : "#" + hash;
exports.normalizeHash = normalizeHash;
/**
 * This is a shortcut for creating `application/json` responses. Converts `data`
 * to JSON and sets the `Content-Type` header.
 *
 * @deprecated The `json` method is deprecated in favor of returning raw objects.
 * This method will be removed in v7.
 */
const json = (data, init = {}) => {
    let responseInit = typeof init === "number" ? { status: init } : init;
    let headers = new Headers(responseInit.headers);
    if (!headers.has("Content-Type")) {
        headers.set("Content-Type", "application/json; charset=utf-8");
    }
    return new Response(JSON.stringify(data), {
        ...responseInit,
        headers,
    });
};
exports.json = json;
class DataWithResponseInit {
    constructor(data, init) {
        this.type = "DataWithResponseInit";
        this.data = data;
        this.init = init || null;
    }
}
exports.DataWithResponseInit = DataWithResponseInit;
/**
 * Create "responses" that contain `status`/`headers` without forcing
 * serialization into an actual `Response` - used by Remix single fetch
 */
function data(data, init) {
    return new DataWithResponseInit(data, typeof init === "number" ? { status: init } : init);
}
class AbortedDeferredError extends Error {
}
exports.AbortedDeferredError = AbortedDeferredError;
class DeferredData {
    constructor(data, responseInit) {
        this.pendingKeysSet = new Set();
        this.subscribers = new Set();
        this.deferredKeys = [];
        (0, history_1.invariant)(data && typeof data === "object" && !Array.isArray(data), "defer() only accepts plain objects");
        // Set up an AbortController + Promise we can race against to exit early
        // cancellation
        let reject;
        this.abortPromise = new Promise((_, r) => (reject = r));
        this.controller = new AbortController();
        let onAbort = () => reject(new AbortedDeferredError("Deferred data aborted"));
        this.unlistenAbortSignal = () => this.controller.signal.removeEventListener("abort", onAbort);
        this.controller.signal.addEventListener("abort", onAbort);
        this.data = Object.entries(data).reduce((acc, [key, value]) => Object.assign(acc, {
            [key]: this.trackPromise(key, value),
        }), {});
        if (this.done) {
            // All incoming values were resolved
            this.unlistenAbortSignal();
        }
        this.init = responseInit;
    }
    trackPromise(key, value) {
        if (!(value instanceof Promise)) {
            return value;
        }
        this.deferredKeys.push(key);
        this.pendingKeysSet.add(key);
        // We store a little wrapper promise that will be extended with
        // _data/_error props upon resolve/reject
        let promise = Promise.race([value, this.abortPromise]).then((data) => this.onSettle(promise, key, undefined, data), (error) => this.onSettle(promise, key, error));
        // Register rejection listeners to avoid uncaught promise rejections on
        // errors or aborted deferred values
        promise.catch(() => { });
        Object.defineProperty(promise, "_tracked", { get: () => true });
        return promise;
    }
    onSettle(promise, key, error, data) {
        if (this.controller.signal.aborted &&
            error instanceof AbortedDeferredError) {
            this.unlistenAbortSignal();
            Object.defineProperty(promise, "_error", { get: () => error });
            return Promise.reject(error);
        }
        this.pendingKeysSet.delete(key);
        if (this.done) {
            // Nothing left to abort!
            this.unlistenAbortSignal();
        }
        // If the promise was resolved/rejected with undefined, we'll throw an error as you
        // should always resolve with a value or null
        if (error === undefined && data === undefined) {
            let undefinedError = new Error(`Deferred data for key "${key}" resolved/rejected with \`undefined\`, ` +
                `you must resolve/reject with a value or \`null\`.`);
            Object.defineProperty(promise, "_error", { get: () => undefinedError });
            this.emit(false, key);
            return Promise.reject(undefinedError);
        }
        if (data === undefined) {
            Object.defineProperty(promise, "_error", { get: () => error });
            this.emit(false, key);
            return Promise.reject(error);
        }
        Object.defineProperty(promise, "_data", { get: () => data });
        this.emit(false, key);
        return data;
    }
    emit(aborted, settledKey) {
        this.subscribers.forEach((subscriber) => subscriber(aborted, settledKey));
    }
    subscribe(fn) {
        this.subscribers.add(fn);
        return () => this.subscribers.delete(fn);
    }
    cancel() {
        this.controller.abort();
        this.pendingKeysSet.forEach((v, k) => this.pendingKeysSet.delete(k));
        this.emit(true);
    }
    async resolveData(signal) {
        let aborted = false;
        if (!this.done) {
            let onAbort = () => this.cancel();
            signal.addEventListener("abort", onAbort);
            aborted = await new Promise((resolve) => {
                this.subscribe((aborted) => {
                    signal.removeEventListener("abort", onAbort);
                    if (aborted || this.done) {
                        resolve(aborted);
                    }
                });
            });
        }
        return aborted;
    }
    get done() {
        return this.pendingKeysSet.size === 0;
    }
    get unwrappedData() {
        (0, history_1.invariant)(this.data !== null && this.done, "Can only unwrap data on initialized and settled deferreds");
        return Object.entries(this.data).reduce((acc, [key, value]) => Object.assign(acc, {
            [key]: unwrapTrackedPromise(value),
        }), {});
    }
    get pendingKeys() {
        return Array.from(this.pendingKeysSet);
    }
}
exports.DeferredData = DeferredData;
function isTrackedPromise(value) {
    return (value instanceof Promise && value._tracked === true);
}
function unwrapTrackedPromise(value) {
    if (!isTrackedPromise(value)) {
        return value;
    }
    if (value._error) {
        throw value._error;
    }
    return value._data;
}
/**
 * @deprecated The `defer` method is deprecated in favor of returning raw
 * objects. This method will be removed in v7.
 */
const defer = (data, init = {}) => {
    let responseInit = typeof init === "number" ? { status: init } : init;
    return new DeferredData(data, responseInit);
};
exports.defer = defer;
/**
 * A redirect response. Sets the status code and the `Location` header.
 * Defaults to "302 Found".
 */
const redirect = (url, init = 302) => {
    let responseInit = init;
    if (typeof responseInit === "number") {
        responseInit = { status: responseInit };
    }
    else if (typeof responseInit.status === "undefined") {
        responseInit.status = 302;
    }
    let headers = new Headers(responseInit.headers);
    headers.set("Location", url);
    return new Response(null, {
        ...responseInit,
        headers,
    });
};
exports.redirect = redirect;
/**
 * A redirect response that will force a document reload to the new location.
 * Sets the status code and the `Location` header.
 * Defaults to "302 Found".
 */
const redirectDocument = (url, init) => {
    let response = (0, exports.redirect)(url, init);
    response.headers.set("X-Remix-Reload-Document", "true");
    return response;
};
exports.redirectDocument = redirectDocument;
/**
 * A redirect response that will perform a `history.replaceState` instead of a
 * `history.pushState` for client-side navigation redirects.
 * Sets the status code and the `Location` header.
 * Defaults to "302 Found".
 */
const replace = (url, init) => {
    let response = (0, exports.redirect)(url, init);
    response.headers.set("X-Remix-Replace", "true");
    return response;
};
exports.replace = replace;
/**
 * @private
 * Utility class we use to hold auto-unwrapped 4xx/5xx Response bodies
 *
 * We don't export the class for public use since it's an implementation
 * detail, but we export the interface above so folks can build their own
 * abstractions around instances via isRouteErrorResponse()
 */
class ErrorResponseImpl {
    constructor(status, statusText, data, internal = false) {
        this.status = status;
        this.statusText = statusText || "";
        this.internal = internal;
        if (data instanceof Error) {
            this.data = data.toString();
            this.error = data;
        }
        else {
            this.data = data;
        }
    }
}
exports.ErrorResponseImpl = ErrorResponseImpl;
/**
 * Check if the given error is an ErrorResponse generated from a 4xx/5xx
 * Response thrown from an action/loader
 */
function isRouteErrorResponse(error) {
    return (error != null &&
        typeof error.status === "number" &&
        typeof error.statusText === "string" &&
        typeof error.internal === "boolean" &&
        "data" in error);
}
