/**
 * Server-side fixture for the style-session exercise.
 *
 * Produces two interleaved style sessions with real snapshots and
 * server markup, runs actual assertions through the runner-provided
 * `check`, and returns a JSON-serializable fixture that is forwarded
 * unchanged to the browser cases and the demo.
 */
import { createStyleSession, setup } from '../src/index.js';
import {
    LAYERS,
    IDS,
    EXPECTED,
    PRIMARY_STEPS,
    PRIMARY_GLOB_STEPS,
    SECONDARY_STEPS,
    newPrimaryRefs,
    buildPrimaryMarkup,
    buildSecondaryMarkup
} from './style-session-kit.mjs';

export async function run(check) {
    // SSR pragma for the existing styled context: render to a lightweight
    // vnode descriptor so styled still drives the real css submission path.
    setup((tag, props) => (typeof tag === 'function' ? tag(props) : { tag, props }));

    const refs = newPrimaryRefs();
    const bRefs = {};

    // Session A: the headline ['base','theme','overrides'] scenario.
    const sessionA = createStyleSession({ id: IDS.primary, layers: LAYERS });
    // Session B: a second, independently registered session interleaved
    // with A on the server.
    const sessionB = createStyleSession({ id: IDS.secondary, layers: LAYERS });

    // Interleave the two sessions step by step (overrides-first ordering
    // for A is preserved inside the primary recipe).
    for (let i = 0; i < PRIMARY_STEPS.length; i++) {
        PRIMARY_STEPS[i].run(sessionA, refs);
        if (SECONDARY_STEPS[i]) SECONDARY_STEPS[i].run(sessionB, bRefs);
    }
    for (let i = PRIMARY_STEPS.length; i < SECONDARY_STEPS.length; i++) {
        SECONDARY_STEPS[i].run(sessionB, bRefs);
    }

    // Cross-layer glob update drill on A: the base-layer glob is replaced
    // in place (v1 -> v2); the theme-layer glob must survive.
    sessionA.layer('theme').glob('#acme-theme-glob{color:rgb(1,2,3);}');
    sessionA.layer('base').glob('#acme-glob-drill{color:rgb(10,20,30);}');
    let midSnapshot = sessionA.extract();
    check(
        midSnapshot.css.includes('#acme-glob-drill{color:rgb(10,20,30);}'),
        'server: base glob v1 committed'
    );
    PRIMARY_GLOB_STEPS[1].run(sessionA, refs); // final v2 value
    PRIMARY_GLOB_STEPS[0].run(sessionA, refs); // theme glob registration (idempotent content)

    // Glob replacement drill on B as well, proving per-session scoping.
    sessionB.layer('base').glob('#globex-glob{color:rgb(11,11,11);}');

    // Same-layer styled composition through the session's styled context.
    const CardInner = sessionA
        .layer('theme')
        .styled('section')
        `color:#006400;padding:6px 10px;border-radius:6px;`;
    const CardOuter = sessionA
        .layer('theme')
        .styled(CardInner)
        `color:#ff8c00;font-weight:700;`;
    const cardVNode = CardOuter({ children: 'Layer card' });
    refs.card = { className: cardVNode.props.className };

    const snapshotA = sessionA.extract();
    const snapshotB = sessionB.extract();

    const markupA = buildPrimaryMarkup(snapshotA, refs, refs.card.className);
    const markupB = buildSecondaryMarkup(snapshotB, bRefs);

    /* ------------------------------ assertions ------------------------------ */

    check(snapshotA.id === IDS.primary, 'snapshot carries stable session id');
    check(
        Array.isArray(snapshotA.layers) && snapshotA.layers.join('|') === LAYERS.join('|'),
        'snapshot carries declared ordered layers'
    );
    check(
        JSON.parse(JSON.stringify(snapshotA)).id === IDS.primary &&
            JSON.parse(JSON.stringify(snapshotB)).layers.join('|') === LAYERS.join('|'),
        'snapshots are JSON serializable'
    );
    check(
        snapshotA.css.indexOf('@layer base, theme, overrides;') === 0,
        'sheet starts with the declared layer order preamble'
    );
    for (const layer of LAYERS) {
        check(snapshotA.css.indexOf('@layer ' + layer + '{') !== -1, 'css contains ' + layer + ' layer block');
    }

    check(refs.purple === refs.purpleOver, 'same session+content keeps one identity across layers');
    check(refs.purple !== bRefs.purple, 'identical content in different sessions gets isolated names');
    check(refs.spin.name !== bRefs.spinName, 'keyframes names are isolated between sessions');
    check(/^go\d+$/.test(refs.cascade.over) && /^go\d+$/.test(refs.cascade.base), 'session class names use the go hash form');
    check(/^go\d+$/.test(refs.spin.name), 'session keyframes name uses the go hash form');

    check(
        snapshotA.css.includes('#acme-glob-drill{color:rgb(40,50,60);}') &&
            !snapshotA.css.includes('#acme-glob-drill{color:rgb(10,20,30);}'),
        'base glob replacement removes the previous block only'
    );
    check(
        snapshotA.css.includes('#acme-theme-glob{color:rgb(1,2,3);}'),
        'theme layer glob is untouched by the base glob update'
    );
    check(
        snapshotB.css.includes('#globex-glob{color:rgb(11,11,11);}') &&
            !snapshotB.css.includes('#globex-glob{color:rgb(9,9,9);}'),
        'secondary session glob replacement is scoped to its session'
    );
    check(
        !snapshotA.css.includes('.' + bRefs.box) && !snapshotB.css.includes('.' + refs.cascade.over),
        'interleaved sessions never write each other class rules'
    );
    check(
        !snapshotA.css.includes('#globex-glob') && !snapshotB.css.includes('#acme-glob-drill'),
        'interleaved sessions never write each other global rules'
    );

    check(snapshotA.rules.every((rule) => snapshotA.css.includes(rule.css)), 'snapshot rule manifest matches css');
    check(snapshotA.rules.length >= 12, 'snapshot records the registration manifest (' + snapshotA.rules.length + ')');

    const reread = sessionA.extract();
    check(reread.css === snapshotA.css, 'extract() reads without clearing the session');
    const extra = sessionA.layer('base').css({ color: '#010203' });
    check(sessionA.extract().css.includes('.' + extra), 'session keeps accepting styles after extract()');

    check(markupA.indexOf('data-goober-session="acme"') !== -1, 'primary markup embeds the session style marker');
    check(markupA.includes(snapshotA.css), 'primary markup embeds the snapshot css verbatim');
    check(markupB.indexOf('data-goober-session="globex"') !== -1, 'secondary markup embeds its session style marker');
    for (const name of [
        refs.cascade.over,
        refs.cascade.theme,
        refs.cascade.base,
        refs.important.over,
        refs.important.base,
        refs.spin.rule,
        refs.purple
    ]) {
        // Match the token inside a class attribute (quoted or whitespace
        // delimited), not the `.name` selector inside the embedded CSS.
        check(new RegExp('["\\s]' + name + '["\\s]').test(markupA), 'markup class attribute references ' + name);
    }
    check(/^go\d+ go\d+$/.test(refs.card.className), 'styled composition produced two composed class names: ' + refs.card.className);
    for (const name of refs.card.className.split(' ')) {
        check(snapshotA.css.includes('.' + name), 'composed class ' + name + ' is registered in the snapshot');
    }

    // Early rejection of bad declarations / unknown layers.
    let rejected = 0;
    const expectReject = (fn, label) => {
        try {
            fn();
        } catch (error) {
            rejected++;
            check(/createStyleSession:/.test(error.message), label + ' rejected with a clear error');
            return;
        }
        check(false, label + ' should have thrown');
    };
    expectReject(() => createStyleSession({ id: '1bad', layers: LAYERS }), 'numeric-leading id');
    expectReject(() => createStyleSession({ id: 'a.b', layers: LAYERS }), 'illegal id char');
    expectReject(() => createStyleSession({ id: 'ok', layers: [] }), 'empty layers');
    expectReject(() => createStyleSession({ id: 'ok', layers: ['base', 'base'] }), 'duplicate layers');
    expectReject(() => createStyleSession({ id: 'ok', layers: ['base', '2x'] }), 'illegal layer name');
    const probe = createStyleSession({ id: 'probe', layers: ['base'] });
    expectReject(() => probe.layer('theme').css({ color: 'red' }), 'undeclared layer');
    check(rejected >= 6, 'all declaration validation probes rejected (' + rejected + ')');

    return {
        ids: IDS,
        layers: LAYERS,
        expected: EXPECTED,
        snapshots: { acme: snapshotA, globex: snapshotB },
        refs: { acme: refs, globex: bRefs },
        markup: { acme: markupA, globex: markupB }
    };
}
