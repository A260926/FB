import { css } from './css';
import { styled } from './styled';

/**
 * Attribute marking the single <style> node owned by a style session.
 */
export const SESSION_STYLE_ATTR = 'data-goober-session';

/**
 * First revision limits session ids and layer names to a conservative
 * identifier grammar.
 */
export const SESSION_NAME_RE = /^[A-Za-z][A-Za-z0-9_-]*$/;

const isBrowser = () => typeof window == 'object' && typeof document == 'object';

const isPlainObject = (value) => value !== null && typeof value === 'object' && !Array.isArray(value);

const invalid = (message) => new Error('createStyleSession: ' + message);

/**
 * Validates the session id and the predeclared, ordered layer names.
 * @param {Object} options
 * @returns {string[]}
 */
function validateDeclaration({ id, layers }) {
    if (typeof id !== 'string' || !SESSION_NAME_RE.test(id)) {
        throw invalid('id must match ' + SESSION_NAME_RE + ' (got ' + String(id) + ')');
    }
    if (!Array.isArray(layers) || layers.length === 0) {
        throw invalid('layers must be a non-empty ordered array of layer names');
    }
    let seen = Object.create(null);
    for (let i = 0; i < layers.length; i++) {
        let name = layers[i];
        if (typeof name !== 'string' || !SESSION_NAME_RE.test(name)) {
            throw invalid('layer name at index ' + i + ' is illegal: ' + String(name));
        }
        if (seen[name]) {
            throw invalid('duplicate layer name "' + name + '"');
        }
        seen[name] = true;
    }
    return layers.slice();
}

/**
 * Validates the JSON-serializable takeover snapshot against the
 * session declaration. Throws before any DOM write.
 * @param {Object} snapshot
 * @param {string} id
 * @param {string[]} layers
 */
function validateSnapshot(snapshot, id, layers) {
    if (!isPlainObject(snapshot)) {
        throw invalid('snapshot must be a JSON-serializable object returned by session.extract()');
    }
    if (typeof snapshot.id !== 'string' || !SESSION_NAME_RE.test(snapshot.id)) {
        throw invalid('snapshot id is missing or illegal');
    }
    if (snapshot.id !== id) {
        throw invalid('snapshot id "' + snapshot.id + '" does not match session id "' + id + '"');
    }
    if (!Array.isArray(snapshot.layers) || snapshot.layers.length !== layers.length) {
        throw invalid('snapshot layers must declare the same number of layers');
    }
    for (let i = 0; i < layers.length; i++) {
        if (snapshot.layers[i] !== layers[i]) {
            throw invalid(
                'snapshot layer order mismatch at index ' + i +
                    ': expected "' + layers[i] + '", got "' + String(snapshot.layers[i]) + '"'
            );
        }
    }
    if (typeof snapshot.css !== 'string') {
        throw invalid('snapshot.css must be a string');
    }
    if (snapshot.rules !== undefined) {
        if (!Array.isArray(snapshot.rules)) {
            throw invalid('snapshot.rules must be an array when provided');
        }
        for (let i = 0; i < snapshot.rules.length; i++) {
            let rule = snapshot.rules[i];
            if (
                !isPlainObject(rule) ||
                typeof rule.layer !== 'string' ||
                layers.indexOf(rule.layer) === -1 ||
                typeof rule.css !== 'string'
            ) {
                throw invalid('snapshot.rules[' + i + '] is not a valid {layer, css} registration');
            }
            if (snapshot.css.indexOf(rule.css) === -1) {
                throw invalid('snapshot.rules[' + i + '] is not present in snapshot.css');
            }
        }
    }
}

/**
 * Resolves the DOM root a session style node is scoped to.
 * @param {Document|ShadowRoot} target
 * @returns {Document|ShadowRoot|Element}
 */
function resolveRoot(target) {
    if (!isPlainObject(target) && typeof target !== 'object') {
        throw invalid('target must be a Document or ShadowRoot');
    }
    if (typeof target.querySelectorAll !== 'function' || typeof target.appendChild !== 'function') {
        throw invalid('target must be a Document or ShadowRoot');
    }
    return target;
}

/**
 * Creates the sheet adapter for a <style> element. `data` proxies the
 * text content so the core commit path keeps its {data: string} contract.
 * @param {HTMLStyleElement} node
 */
function domSheet(node) {
    return {
        get data() {
            return node.textContent;
        },
        set data(value) {
            node.textContent = value;
        }
    };
}

/**
 * Creates a named style session.
 *
 * A session owns an isolated naming cache, an isolated stylesheet and
 * per-layer global replacement slots. Without a browser target the
 * session commits to an independent in-memory sheet; in the browser the
 * target is a Document or ShadowRoot and the single owned
 * `style[data-goober-session]` node is either created or adopted from a
 * server snapshot.
 *
 * @param {Object} options
 * @param {string} options.id Stable session identifier
 * @param {string[]} options.layers Predeclared non-empty ordered layer names
 * @param {Document|ShadowRoot} [options.target] Browser root to mount into
 * @param {Object} [options.snapshot] Snapshot produced by session.extract()
 * @returns {StyleSession}
 */
export function createStyleSession(options) {
    if (!isPlainObject(options)) {
        throw invalid('options object is required');
    }
    let id = options.id;
    let layers = validateDeclaration(options);
    let preamble = '@layer ' + layers.join(', ') + ';';

    // Per-session mutable registration state. Nothing here is shared
    // with the legacy global cache or with any other session.
    let state = {
        id,
        layers,
        preamble,
        sheet: { data: preamble },
        cache: Object.create(null),
        glob: Object.create(null),
        blocks: new Map()
    };

    let node = null;
    let target = options.target || null;
    let snapshot = options.snapshot || null;
    let browser = isBrowser();
    // ids are restricted to [A-Za-z][A-Za-z0-9_-]* so the quoted
    // attribute selector below is always safe.
    let nodeSelector = 'style[' + SESSION_STYLE_ATTR + '="' + id + '"]';

    if (snapshot) {
        // Verify the snapshot contract first — no DOM access yet.
        validateSnapshot(snapshot, id, layers);
        state.sheet = { data: snapshot.css };

        if (browser && target) {
            let root = resolveRoot(target);
            // Every session owns exactly one node carrying its marker.
            let sameId = root.querySelectorAll(nodeSelector);
            if (sameId.length === 0) {
                throw invalid('no existing style node with ' + SESSION_STYLE_ATTR + '="' + id + '" was found in target');
            }
            if (sameId.length > 1) {
                throw invalid('expected exactly one style node for session "' + id + '", found ' + sameId.length);
            }
            let owned = sameId[0];

            // Compare the existing node CSS with the snapshot before writing.
            if (owned.textContent !== snapshot.css) {
                throw invalid('existing style node CSS does not match the snapshot for session "' + id + '"');
            }

            // Adoption: keep the original server node and its rules.
            node = owned;
            state.sheet = domSheet(owned);
        }
    } else if (browser && target) {
        let root = resolveRoot(target);
        let sameId = root.querySelectorAll(nodeSelector);
        if (sameId.length > 1) {
            throw invalid('expected exactly one style node for session "' + id + '", found ' + sameId.length);
        }
        if (sameId.length === 1) {
            // Idempotent reuse of the session's own node.
            node = sameId[0];
            state.sheet = domSheet(node);
        } else {
            node = document.createElement('style');
            node.setAttribute(SESSION_STYLE_ATTR, id);
            node.setAttribute('data-goober-layer-order', layers.join(','));
            node.textContent = preamble;
            let mount = root;
            if (root.nodeType === 9) {
                // Document: attach to <head> (or <html> in unusual documents).
                mount = root.head || root.documentElement || root;
            }
            mount.appendChild(node);
            state.sheet = domSheet(node);
        }
    }

    // One stable call context per declared layer.
    let layerApis = Object.create(null);

    let layer = (name) => {
        if (typeof name !== 'string' || layers.indexOf(name) === -1) {
            throw invalid('layer "' + String(name) + '" is not declared; declared layers: ' + layers.join(', '));
        }
        if (layerApis[name]) return layerApis[name];

        let layerCtx = { __session: state, layer: name };
        let globCtx = Object.create(layerCtx);
        globCtx.g = 1;
        let keyframesCtx = Object.create(layerCtx);
        keyframesCtx.k = 1;

        let api = {
            css: (val, ...defs) => css.call(layerCtx, val, ...defs),
            glob: (val, ...defs) => css.call(globCtx, val, ...defs),
            keyframes: (val, ...defs) => css.call(keyframesCtx, val, ...defs),
            styled: (tag, forwardRef) => styled.call(layerCtx, tag, forwardRef)
        };
        layerApis[name] = api;
        return api;
    };

    let extract = () => ({
        kind: 'goober-style-session',
        version: 1,
        id,
        layers: layers.slice(),
        css: state.sheet.data,
        // Registration manifest required to take over and verify the sheet.
        rules: Array.from(state.blocks.values()).map((rule) => ({ layer: rule.layer, css: rule.css }))
    });

    return {
        id,
        layers: layers.slice(),
        node,
        layer,
        extract
    };
}

/**
 * @typedef {Object} StyleSession
 * @property {string} id
 * @property {string[]} layers
 * @property {HTMLStyleElement|null} node The owned style node in the browser, null for memory sheets
 * @property {(name: string) => StyleSessionLayer} layer
 * @property {() => StyleSessionSnapshot} extract
 */

/**
 * @typedef {Object} StyleSessionLayer
 * @property {Function} css
 * @property {Function} glob
 * @property {Function} keyframes
 * @property {Function} styled
 */

/**
 * @typedef {Object} StyleSessionSnapshot
 * @property {string} kind
 * @property {number} version
 * @property {string} id
 * @property {string[]} layers
 * @property {string} css
 * @property {{layer: string, css: string}[]} rules
 */
