/**
 * Shared scenario definitions for the style-session exercise.
 *
 * The same registration recipe runs in the Node SSR child
 * (test/style-session-ssr.mjs) and in the real browser cases / demo
 * (test/style-session.js, examples/style-session.js), so server
 * snapshots and client re-registration use byte-identical inputs and
 * therefore deterministic class / animation names.
 */
import { setup } from '../src/index.js';

export const LAYERS = ['base', 'theme', 'overrides'];
export const IDS = { primary: 'acme', secondary: 'globex' };

/** Expected getComputedStyle().color serializations in Chrome. */
export const EXPECTED = {
    cascadeNormal: 'rgb(255, 0, 0)', // overrides wins normal declarations
    cascadeTheme: 'rgb(0, 128, 0)',
    cascadeBase: 'rgb(0, 0, 255)',
    importantWinner: 'rgb(0, 0, 255)', // base !important wins under reversed layer order
    cardOuter: 'rgb(255, 140, 0)', // outer composing rule wins inside one layer
    cardInner: 'rgb(0, 100, 0)',
    globexBox: 'rgb(171, 205, 239)', // #abcdef
    globDrillV2: 'rgb(40, 50, 60)', // #28323c
    lateBase: 'rgb(118, 84, 50)' // #765432
};

/**
 * Final primary rules in server load order: the overrides layer is
 * registered first and the base layer last, which is the exact
 * "late-loading base" scenario the cascade must survive.
 *
 * Each step writes its generated identifiers into `refs` so the SSR
 * fixture can publish them and the browser replay can reuse them.
 */
export const PRIMARY_STEPS = [
    {
        key: 'cascadeOver',
        layer: 'overrides',
        run: (s, r) => {
            r.cascade.over = s.layer('overrides').css({ color: '#ff0000' });
        }
    },
    {
        key: 'importantOver',
        layer: 'overrides',
        run: (s, r) => {
            r.important.over = s.layer('overrides').css({ color: '#ff0000 !important' });
        }
    },
    {
        key: 'cascadeTheme',
        layer: 'theme',
        run: (s, r) => {
            r.cascade.theme = s.layer('theme').css({ color: '#008000' });
        }
    },
    {
        key: 'spin',
        layer: 'theme',
        run: (s, r) => {
            r.spin.name = s
                .layer('theme')
                .keyframes({ from: { opacity: 0, transform: 'rotate(0deg)' }, to: { opacity: 1, transform: 'rotate(360deg)' } });
        }
    },
    {
        key: 'spinRule',
        layer: 'theme',
        run: (s, r) => {
            r.spin.rule = s.layer('theme').css({ animation: r.spin.name + ' 1.2s linear infinite' });
        }
    },
    {
        key: 'cascadeBase',
        layer: 'base',
        run: (s, r) => {
            r.cascade.base = s.layer('base').css({ color: '#0000ff' });
        }
    },
    {
        key: 'importantBase',
        layer: 'base',
        run: (s, r) => {
            r.important.base = s.layer('base').css({ color: '#0000ff !important' });
        }
    },
    {
        key: 'purpleBase',
        layer: 'base',
        run: (s, r) => {
            r.purple = s.layer('base').css({ color: 'purple' });
        }
    },
    {
        key: 'purpleOver',
        layer: 'overrides',
        run: (s, r) => {
            // Same session + same content + different layer => same id.
            r.purpleOver = s.layer('overrides').css({ color: 'purple' });
        }
    }
];

/**
 * Final glob registrations for the primary session. The base entry is
 * the post-update value produced by the SSR glob replacement drill.
 */
export const PRIMARY_GLOB_STEPS = [
    {
        key: 'globTheme',
        layer: 'theme',
        run: (s, r) => {
            r.globTheme = s.layer('theme').glob('#acme-theme-glob{color:rgb(1,2,3);}');
        }
    },
    {
        key: 'globBaseFinal',
        layer: 'base',
        run: (s, r) => {
            r.globBase = s.layer('base').glob('#acme-glob-drill{color:rgb(40,50,60);}');
        }
    }
];

/** Secondary session recipe, interleaved with the primary one on the server. */
export const SECONDARY_STEPS = [
    {
        key: 'box',
        layer: 'overrides',
        run: (s, r) => {
            r.box = s.layer('overrides').css({ color: '#abcdef' });
        }
    },
    {
        key: 'sharedPurple',
        layer: 'base',
        run: (s, r) => {
            r.purple = s.layer('base').css({ color: 'purple' });
        }
    },
    {
        key: 'spin',
        layer: 'theme',
        run: (s, r) => {
            r.spinName = s
                .layer('theme')
                .keyframes({ from: { opacity: 0 }, to: { opacity: 1 } });
            r.spinRule = s.layer('theme').css({ animation: r.spinName + ' 0.8s ease-in-out infinite' });
        }
    },
    {
        key: 'glob',
        layer: 'base',
        run: (s, r) => {
            r.glob = s.layer('base').glob('#globex-glob{color:rgb(9,9,9);}');
        }
    }
];

export function newPrimaryRefs() {
    return { cascade: {}, important: {}, spin: {} };
}

export function runSteps(steps, session, refs = {}, reverse = false) {
    const list = reverse ? [...steps].reverse() : steps;
    for (const step of list) step.run(session, refs);
    return refs;
}

/** Registers every final primary rule; `reverse` replays in opposite order. */
export function registerPrimaryAll(session, refs, { reverse = false } = {}) {
    runSteps(PRIMARY_STEPS, session, refs, reverse);
    runSteps(PRIMARY_GLOB_STEPS, session, refs, reverse);
    return refs;
}

/**
 * Same-layer styled composition used by the SSR markup and the browser
 * styled case. The outer component extends the inner one; goober's
 * composition ordering keeps the outer rule later inside the same layer.
 */
export function defineComposition(session) {
    const CardInner = session
        .layer('theme')
        .styled('section')
        `color:#006400;padding:6px 10px;border-radius:6px;`;
    const CardOuter = session
        .layer('theme')
        .styled(CardInner)
        `color:#ff8c00;font-weight:700;`;
    return { CardInner, CardOuter };
}

/**
 * Builds the server HTML fragment: the exact <style data-goober-session>
 * node plus the probe elements carrying the generated class names.
 */
export function buildPrimaryMarkup(snapshot, r, cardClassName) {
    const style =
        '<style data-goober-session="' + snapshot.id +
        '" data-goober-layer-order="' + snapshot.layers.join(',') + '">' +
        snapshot.css + '</style>';
    const world =
        '<div id="acme-world">' +
        '<div id="acme-cascade" class="' +
        [r.cascade.over, r.cascade.theme, r.cascade.base].join(' ') +
        '" data-case="layer-order"></div>' +
        '<div id="acme-important" class="' +
        [r.important.over, r.important.base].join(' ') +
        '" data-case="important-reversal"></div>' +
        '<div id="acme-spin" class="' + r.spin.rule + '" data-case="keyframes"></div>' +
        '<section id="acme-card" class="' + cardClassName + '" data-case="styled-composition">Layer card</section>' +
        '<div id="acme-purple" class="' + r.purple + '" data-case="same-identity"></div>' +
        '<div id="acme-theme-glob">theme glob</div>' +
        '<div id="acme-glob-drill">glob drill</div>' +
        '</div>';
    return style + world;
}

export function buildSecondaryMarkup(snapshot, r) {
    const style =
        '<style data-goober-session="' + snapshot.id +
        '" data-goober-layer-order="' + snapshot.layers.join(',') + '">' +
        snapshot.css + '</style>';
    const world =
        '<div id="globex-world">' +
        '<div id="globex-box" class="' + r.box + '">Globex</div>' +
        '<div id="globex-purple" class="' + r.purple + '">purple</div>' +
        '<div id="globex-spin" class="' + r.spinRule + '">spin</div>' +
        '<div id="globex-glob">glob</div>' +
        '</div>';
    return style + world;
}

/* ------------------------------------------------------------------ */
/* Browser-only helpers (the Node SSR child never calls these)         */
/* ------------------------------------------------------------------ */

let domSetupDone = false;

function appendChildren(el, children) {
    const list = Array.isArray(children) ? children : [children];
    for (const child of list) {
        if (child === null || child === undefined || child === false) continue;
        el.append(child instanceof Node ? child : document.createTextNode(String(child)));
    }
}

/**
 * Installs a tiny real-DOM pragma for goober's styled context. This is
 * the same `setup(h)` integration the library expects; the session layer
 * reuses the global styled context instead of shipping another engine.
 */
export function ensureDomSetup() {
    if (domSetupDone) return;
    setup((tag, props) => {
        if (typeof tag === 'function') return tag(props);
        const el = document.createElement(tag);
        if (props) {
            for (const key of Object.keys(props)) {
                const value = props[key];
                if (value === null || value === undefined || value === false) continue;
                if (key === 'className') {
                    el.className = value;
                } else if (key === 'children') {
                    appendChildren(el, value);
                } else if (key === 'ref') {
                    if (typeof value === 'function') value(el);
                } else if (key.slice(0, 2) === 'on' && typeof value === 'function') {
                    el.addEventListener(key.slice(2).toLowerCase(), value);
                } else if (key === 'style' && typeof value === 'object') {
                    Object.assign(el.style, value);
                } else {
                    el.setAttribute(key, value === true ? '' : String(value));
                }
            }
        }
        return el;
    });
    domSetupDone = true;
}

export function mountHost({ shadow = false, id } = {}) {
    const host = document.createElement('div');
    if (id) host.id = id;
    host.style.cssText = 'margin:10px;padding:10px;border:1px solid #bbb;border-radius:8px;background:#fff;';
    document.body.appendChild(host);
    const root = shadow ? host.attachShadow({ mode: 'open' }) : host;
    return { host, root };
}

export const nextFrame = () =>
    new Promise((resolve) => {
        requestAnimationFrame(() => requestAnimationFrame(resolve));
    });

export const tick = (ms = 0) => new Promise((resolve) => setTimeout(resolve, ms));

export const colorOf = (el) => getComputedStyle(el).color;

/** Runs fn and returns the thrown error (or null when it did not throw). */
export function catchError(fn) {
    try {
        fn();
        return null;
    } catch (error) {
        return error;
    }
}

export function countOccurrences(haystack, needle) {
    if (!needle) return 0;
    let count = 0;
    let index = haystack.indexOf(needle);
    while (index !== -1) {
        count++;
        index = haystack.indexOf(needle, index + needle.length);
    }
    return count;
}
