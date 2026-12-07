import { toHash } from './to-hash';
import { update } from './update';
import { astish } from './astish';
import { parse } from './parse';

/**
 * In-memory cache for the legacy, global API.
 */
let cache = {};

/**
 * Stringifies a object structure
 * @param {Object} data
 * @returns {String}
 */
let stringify = (data) => {
    if (typeof data == 'object') {
        let out = '';
        for (let p in data) out += p + stringify(data[p]);
        return out;
    } else {
        return data;
    }
};

/**
 * Wraps a compiled rule in the session layer block.
 * Layers only affect the cascade; the class/animation identity stays
 * independent of the layer, which is why the layer name is not part
 * of the hash input.
 * @param {String} layer
 * @param {String} css
 * @returns {String}
 */
let wrapLayer = (layer, css) => '@layer ' + layer + '{' + css + '}';

/**
 * Commits a rule for a style session. Each session owns its sheet,
 * its naming cache and its per-layer global replacement slot, so
 * sessions and layers can never mutate each other's registered CSS.
 * @param {Object} session Session state created by createStyleSession
 * @param {Object} ctx Call context carrying `layer`
 * @param {String} parsed The compiled rule (without the layer wrapper)
 * @param {Boolean} global Global (glob) submission
 * @param {Boolean} append Composition prepend flag
 */
let commitSession = (session, ctx, parsed, global, append) => {
    let layer = ctx.layer;
    let block = wrapLayer(layer, parsed);
    let data = session.sheet.data;

    if (global) {
        // glob keeps a per-layer replacement slot: a later glob call
        // replaces only this layer's previous glob block that this
        // session instance actually committed. Adopted (snapshot) blocks
        // are never registered as replacement targets.
        let previous = session.glob[layer];
        if (previous && data.includes(previous)) {
            session.sheet.data = data.replace(previous, block);
            session.glob[layer] = block;
            session.blocks.delete(previous);
            session.blocks.set(block, { layer, css: block });
            return;
        }
    }

    // Exact-string dedupe: hydration replays register the same blocks
    // and repeated calls must not insert duplicates.
    if (data.includes(block)) {
        return;
    }

    if (append) {
        // Preserve the legacy composition semantics (the wrapped/base
        // rule is ordered before the composing rule) while keeping the
        // declared layer-order preamble at the very top of the sheet.
        let preamble = session.preamble;
        if (preamble && data.charAt(0) === preamble.charAt(0) && data.indexOf(preamble) === 0) {
            session.sheet.data = preamble + block + data.slice(preamble.length);
        } else {
            session.sheet.data = block + data;
        }
    } else {
        session.sheet.data = data + block;
    }

    if (global) {
        session.glob[layer] = block;
    }
    session.blocks.set(block, { layer, css: block });
};

/**
 * Generates the needed className
 * @param {String|Object} compiled
 * @param {Object} sheet StyleSheet target
 * @param {Object} global Global flag
 * @param {Boolean} append Append or not
 * @param {Boolean} keyframes Keyframes mode. The input is the keyframes body that needs to be wrapped.
 * @param {Object} [ctx] Call context; when it carries `__session` the commit is session-scoped
 * @returns {String}
 */
export let hash = (compiled, sheet, global, append, keyframes, ctx) => {
    // Get a string representation of the object or the value that is called 'compiled'
    let stringifiedCompiled = stringify(compiled);

    let session = ctx && ctx.__session;

    // Session calls use a private cache and fold the stable session id
    // into the hash input, so identical content in different sessions
    // yields isolated names while server and browser agree. The layer
    // is deliberately excluded.
    let activeCache = session ? session.cache : cache;
    let hashInput = session ? session.id + '\u0000' + stringifiedCompiled : stringifiedCompiled;

    // Retrieve the className from cache or hash it in place.
    // Read before writing: storing on every call slows renders (#631)
    let className =
        activeCache[stringifiedCompiled] ||
        (activeCache[stringifiedCompiled] = toHash(hashInput));

    // If there's no entry for the current className
    // Parse it
    let parsed =
        activeCache[className] ||
        (activeCache[className] = parse(
            // For keyframes
            keyframes
                ? {
                      ['@keyframes ' + className]:
                          // Build the _ast_-ish structure if needed
                          stringifiedCompiled != compiled ? compiled : astish(compiled)
                  }
                : stringifiedCompiled != compiled
                ? compiled
                : astish(compiled),
            global ? '' : '.' + className
        ));

    if (session) {
        commitSession(session, ctx, parsed, global, append);
        // return hash
        return className;
    }

    // If the global flag is set, save the current stringified and compiled CSS to `cache.g`
    // to allow replacing styles in <style /> instead of appending them.
    // This is required for using `createGlobalStyles` with themes
    // add or update
    update(parsed, sheet, append, global && cache.g);
    global && (cache.g = parsed);

    // return hash
    return className;
};
