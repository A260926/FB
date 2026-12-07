/**
 * Real-browser cases for createStyleSession, executed by
 * task_support/run.mjs target against headless Chrome.
 *
 * Groups: cascade, hydration, isolation. Every case performs observable
 * assertions against real DOM / getComputedStyle / style-node identity.
 */
import { createStyleSession } from '../src/index.js';
import {
    LAYERS,
    EXPECTED,
    registerPrimaryAll,
    ensureDomSetup,
    mountHost,
    colorOf,
    catchError,
    countOccurrences,
    tick
} from './style-session-kit.mjs';

const NAME_RE = /^go\d+$/;

export default [
    /* ============================== cascade ============================== */

    {
        group: 'cascade',
        name: 'normal declarations follow declared layer order even when overrides load first',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-cascade-normal' });
            try {
                const session = createStyleSession({ id: 'case-cascade-normal', layers: LAYERS, target: root });

                // Load order deliberately reversed relative to the declaration:
                // overrides first, theme middle, base last.
                const cOver = session.layer('overrides').css({ color: '#ff0000' });
                const cTheme = session.layer('theme').css({ color: '#008000' });
                const cBase = session.layer('base').css({ color: '#0000ff' });

                const probe = document.createElement('div');
                probe.className = [cOver, cTheme, cBase].join(' ');
                root.appendChild(probe);

                check(NAME_RE.test(cOver) && cOver !== cBase, 'session class names are hashed and distinct');
                const style = root.querySelector('style[data-goober-session="case-cascade-normal"]');
                check(!!style, 'one session style node exists in the shadow root');
                check(
                    style.textContent.indexOf('@layer base, theme, overrides;') === 0,
                    'layer order preamble is declared before any rule'
                );
                check(
                    style.textContent.indexOf('@layer overrides{') < style.textContent.indexOf('@layer base{'),
                    'registration order keeps overrides block before base block textually'
                );
                check(colorOf(probe) === EXPECTED.cascadeNormal, 'overrides red wins for equal-specificity normal declarations, got ' + colorOf(probe));
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'cascade',
        name: 'important declarations reverse the cascade-layer order',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-cascade-important' });
            try {
                const session = createStyleSession({ id: 'case-cascade-important', layers: LAYERS, target: root });
                const iOver = session.layer('overrides').css({ color: '#ff0000 !important' });
                const iBase = session.layer('base').css({ color: '#0000ff !important' });

                const probe = document.createElement('div');
                probe.className = [iOver, iBase].join(' ');
                root.appendChild(probe);

                const style = root.querySelector('style[data-goober-session="case-cascade-important"]');
                check(
                    style.textContent.includes('.' + iOver + '{color:#ff0000 !important;}') &&
                        style.textContent.includes('.' + iBase + '{color:#0000ff !important;}'),
                    'both important rules are registered in their layers'
                );
                check(colorOf(probe) === EXPECTED.importantWinner, 'earlier base layer wins among !important declarations, got ' + colorOf(probe));

                // Same pair without importance would resolve to overrides red.
                const normalOver = session.layer('overrides').css({ color: '#ff0000' });
                const normalBase = session.layer('base').css({ color: '#0000ff' });
                const normal = document.createElement('div');
                normal.className = [normalOver, normalBase].join(' ');
                root.appendChild(normal);
                check(colorOf(normal) === EXPECTED.cascadeNormal, 'normal declarations still follow forward layer order, got ' + colorOf(normal));
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'cascade',
        name: 'layer does not change same-session same-content identity',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-cascade-identity' });
            try {
                const session = createStyleSession({ id: 'case-cascade-identity', layers: LAYERS, target: root });
                const inBase = session.layer('base').css({ color: 'purple' });
                const inOver = session.layer('overrides').css({ color: 'purple' });
                check(inBase === inOver, 'identical content in different layers yields one class name: ' + inBase);

                const style = root.querySelector('style[data-goober-session="case-cascade-identity"]');
                const blockBase = '@layer base{.' + inBase + '{color:purple;}}';
                const blockOver = '@layer overrides{.' + inBase + '{color:purple;}}';
                check(style.textContent.includes(blockBase), 'same identity registered into base layer');
                check(style.textContent.includes(blockOver), 'same identity registered into overrides layer');

                const probe = document.createElement('div');
                probe.className = inBase;
                root.appendChild(probe);
                check(colorOf(probe) === 'rgb(128, 0, 128)', 'shared class renders purple, got ' + colorOf(probe));
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'cascade',
        name: 'session keyframes are registered, named and applied',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-cascade-kf' });
            try {
                const session = createStyleSession({ id: 'case-cascade-kf', layers: LAYERS, target: root });
                const anim = session
                    .layer('theme')
                    .keyframes({ from: { opacity: 0, transform: 'rotate(0deg)' }, to: { opacity: 1, transform: 'rotate(360deg)' } });
                const rule = session.layer('theme').css({ animation: anim + ' 1s linear infinite' });

                check(NAME_RE.test(anim), 'keyframes identifier is a go hash name: ' + anim);
                const style = root.querySelector('style[data-goober-session="case-cascade-kf"]');
                check(style.textContent.includes('@keyframes ' + anim), 'keyframes block committed inside the theme layer');

                const probe = document.createElement('div');
                probe.className = rule;
                root.appendChild(probe);
                const computed = getComputedStyle(probe);
                check(computed.animationName === anim, 'computed animation-name matches session keyframes (' + computed.animationName + ' vs ' + anim + ')');
                check(computed.animationDuration === '1s', 'animation duration applied');
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'cascade',
        name: 'session styled components compose through the shared styled context',
        async run({ check }) {
            ensureDomSetup();
            const { host, root } = mountHost({ shadow: true, id: 'case-cascade-styled' });
            try {
                const session = createStyleSession({ id: 'case-cascade-styled', layers: LAYERS, target: root });
                const Inner = session
                    .layer('theme')
                    .styled('section')
                    `color:#006400;padding:6px 10px;`;
                const Outer = session
                    .layer('theme')
                    .styled(Inner)
                    `color:#ff8c00;`;

                const el = Outer({ children: 'styled composition' });
                check(el instanceof Element, 'styled pragma returns a real Element');
                root.appendChild(el);
                check(el.isConnected, 'composed element is connected inside the shadow root');
                check(el.tagName === 'SECTION', 'native tag preserved through composition: ' + el.tagName);
                const classes = el.className.split(' ').filter(Boolean);
                check(classes.length === 2 && classes.every((c) => NAME_RE.test(c)), 'composition carries both go class names: ' + el.className);
                check(colorOf(el) === EXPECTED.cardOuter, 'outer composing rule wins within the same layer, got ' + colorOf(el));
                check(getComputedStyle(el).paddingTop === '6px', 'inner rule padding still applies');
            } finally {
                host.remove();
            }
        }
    },

    /* ============================== hydration ============================== */

    {
        group: 'hydration',
        name: 'document target adopts the server style node and survives reverse re-registration',
        async run({ check, fixture }) {
            const snap = fixture.snapshots.acme;
            const host = document.createElement('section');
            host.setAttribute('data-case', 'hydration-document');
            document.body.appendChild(host);
            try {
                host.innerHTML = fixture.markup.acme;
                const serverStyle = host.querySelector('style[data-goober-session="acme"]');
                check(!!serverStyle, 'server markup contains the session style node');

                const session = createStyleSession({ id: snap.id, layers: snap.layers, target: document, snapshot: snap });
                check(session.node === serverStyle, 'takeover adopts the original server node identity');
                check(
                    document.querySelectorAll('style[data-goober-session="acme"]').length === 1,
                    'exactly one acme style node exists in the document'
                );
                check(serverStyle.textContent === snap.css, 'adopted node keeps the snapshot CSS verbatim');

                check(colorOf(document.getElementById('acme-cascade')) === EXPECTED.cascadeNormal, 'hydrated cascade normal color');
                check(colorOf(document.getElementById('acme-important')) === EXPECTED.importantWinner, 'hydrated important reversal color');
                check(colorOf(document.getElementById('acme-card')) === EXPECTED.cardOuter, 'hydrated styled composition color');
                check(colorOf(document.getElementById('acme-glob-drill')) === EXPECTED.globDrillV2, 'hydrated updated glob color');
                check(getComputedStyle(document.getElementById('acme-spin')).animationName === fixture.refs.acme.spin.name, 'hydrated keyframes animation name');

                // Client re-registers the final recipe in the opposite order.
                registerPrimaryAll(session, fixture.refs.acme, { reverse: true });
                await tick(0);

                check(serverStyle.textContent === snap.css, 'reverse re-registration did not rewrite the sheet');
                check(
                    document.querySelectorAll('style[data-goober-session="acme"]').length === 1,
                    'reverse re-registration did not create extra nodes'
                );
                for (const rule of snap.rules) {
                    check(countOccurrences(serverStyle.textContent, rule.css) === 1, 'rule registered exactly once after replay: ' + rule.layer);
                }
                check(colorOf(document.getElementById('acme-cascade')) === EXPECTED.cascadeNormal, 'colors unchanged after reverse replay');
                check(colorOf(document.getElementById('acme-important')) === EXPECTED.importantWinner, 'important colors unchanged after reverse replay');
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'hydration',
        name: 'ShadowRoot target adopts the server node and computes styles inside the root',
        async run({ check, fixture }) {
            const snap = fixture.snapshots.acme;
            const { host, root } = mountHost({ shadow: true, id: 'case-hydration-shadow' });
            try {
                root.innerHTML = fixture.markup.acme;
                const serverStyle = root.querySelector('style[data-goober-session="acme"]');
                check(!!serverStyle, 'server markup injected into ShadowRoot contains the style node');

                const session = createStyleSession({ id: snap.id, layers: snap.layers, target: root, snapshot: snap });
                check(session.node === serverStyle, 'shadow takeover keeps the original node');
                check(root.querySelectorAll('style[data-goober-session="acme"]').length === 1, 'one style node in the shadow root');
                check(colorOf(root.getElementById('acme-cascade')) === EXPECTED.cascadeNormal, 'shadow cascade red');
                check(colorOf(root.getElementById('acme-important')) === EXPECTED.importantWinner, 'shadow important blue');
                check(getComputedStyle(root.getElementById('acme-spin')).animationName === fixture.refs.acme.spin.name, 'shadow keyframes name');

                // A new style added after takeover lands in the declared layer.
                const extra = session.layer('overrides').css({ color: '#deadbe' });
                const probe = document.createElement('div');
                probe.className = extra;
                root.appendChild(probe);
                check(colorOf(probe) === 'rgb(222, 173, 190)', 'post-takeover rule enters its layer and applies');
                check(root.querySelector('style[data-goober-session="acme"]') === serverStyle, 'new rule reuses the adopted node');
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'hydration',
        name: 'snapshot and node mismatches are rejected before any DOM write',
        async run({ check, fixture }) {
            const snap = fixture.snapshots.acme;
            const hosts = [];
            const shadowOf = () => {
                const h = document.createElement('div');
                document.body.appendChild(h);
                hosts.push(h);
                return h.attachShadow({ mode: 'open' });
            };
            try {
                // Bad option declaration.
                let err = catchError(() => createStyleSession({ id: '1bad', layers: LAYERS }));
                check(err instanceof Error && /id must match/.test(err.message), 'invalid session id rejected');
                err = catchError(() => createStyleSession({ id: 'acme', layers: ['base', 'base'] }));
                check(err instanceof Error && /duplicate layer/.test(err.message), 'duplicate layers rejected');
                err = catchError(() => createStyleSession({ id: 'acme', layers: ['base', '2x'] }));
                check(err instanceof Error && /illegal layer name/.test(err.message), 'illegal layer name rejected');

                // Bad snapshot structure / identity / order.
                const root0 = shadowOf();
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: root0, snapshot: 'not-a-snapshot' }));
                check(err instanceof Error && /snapshot must be/.test(err.message), 'non-object snapshot rejected');
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: root0, snapshot: {} }));
                check(err instanceof Error && /snapshot id/.test(err.message), 'snapshot without id rejected');
                err = catchError(() =>
                    createStyleSession({ id: 'acme', layers: LAYERS, target: root0, snapshot: { ...snap, id: 'other' } })
                );
                check(err instanceof Error && /snapshot id/.test(err.message), 'snapshot id mismatch rejected');
                err = catchError(() =>
                    createStyleSession({
                        id: 'acme',
                        layers: LAYERS,
                        target: root0,
                        snapshot: { ...snap, layers: ['base', 'overrides', 'theme'] }
                    })
                );
                check(err instanceof Error && /layer order mismatch/.test(err.message), 'snapshot layer order mismatch rejected');
                check(root0.querySelectorAll('style').length === 0, 'failed structural validation wrote no DOM node');

                // Missing matching node.
                const rootMissing = shadowOf();
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: rootMissing, snapshot: snap }));
                check(err instanceof Error && /no existing style node/.test(err.message), 'missing node rejected');
                check(rootMissing.querySelectorAll('style[data-goober-session="acme"]').length === 0, 'missing-node failure writes nothing');

                // Existing node CSS mismatch.
                const rootMismatch = shadowOf();
                const badNode = document.createElement('style');
                badNode.setAttribute('data-goober-session', 'acme');
                badNode.textContent = 'garbage';
                rootMismatch.appendChild(badNode);
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: rootMismatch, snapshot: snap }));
                check(err instanceof Error && /CSS does not match/.test(err.message), 'node CSS mismatch rejected');
                check(rootMismatch.querySelector('style[data-goober-session="acme"]').textContent === 'garbage', 'mismatched node left untouched');
                check(rootMismatch.querySelectorAll('style').length === 1, 'mismatch attempt added no node');

                // Duplicate matching nodes.
                const rootDup = shadowOf();
                for (let i = 0; i < 2; i++) {
                    const node = document.createElement('style');
                    node.setAttribute('data-goober-session', 'acme');
                    node.textContent = snap.css;
                    rootDup.appendChild(node);
                }
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: rootDup, snapshot: snap }));
                check(err instanceof Error && /exactly one style node/.test(err.message), 'duplicate nodes rejected');
                check(rootDup.querySelectorAll('style[data-goober-session="acme"]').length === 2, 'duplicate failure wrote no extra node');

                // Snapshot css tampered while node matches the original snapshot.
                const rootTamper = shadowOf();
                const tampered = { ...snap, css: snap.css + '\n/* tampered */' };
                const node = document.createElement('style');
                node.setAttribute('data-goober-session', 'acme');
                node.textContent = snap.css;
                rootTamper.appendChild(node);
                err = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: rootTamper, snapshot: tampered }));
                check(err instanceof Error && /CSS does not match/.test(err.message), 'tampered snapshot css rejected against node');
            } finally {
                for (const h of hosts) h.remove();
            }
        }
    },

    {
        group: 'hydration',
        name: 'takeover failure can be retried after the server node arrives',
        async run({ check, fixture }) {
            const snap = fixture.snapshots.acme;
            const { host, root } = mountHost({ shadow: true, id: 'case-hydration-retry' });
            try {
                const firstError = catchError(() => createStyleSession({ id: 'acme', layers: LAYERS, target: root, snapshot: snap }));
                check(firstError instanceof Error && /no existing style node/.test(firstError.message), 'first takeover fails without the node');
                check(root.querySelectorAll('style').length === 0, 'failed attempt did not insert a style');

                root.innerHTML = fixture.markup.acme;
                const serverStyle = root.querySelector('style[data-goober-session="acme"]');
                check(!!serverStyle, 'server markup now present');

                const session = createStyleSession({ id: 'acme', layers: LAYERS, target: root, snapshot: snap });
                check(session.node === serverStyle, 'retry adopts the node');
                check(colorOf(root.getElementById('acme-cascade')) === EXPECTED.cascadeNormal, 'colors correct after retry');
                check(colorOf(root.getElementById('acme-important')) === EXPECTED.importantWinner, 'important colors correct after retry');

                const late = session.layer('overrides').css({ color: '#123456' });
                const probe = document.createElement('div');
                probe.className = late;
                root.appendChild(probe);
                check(colorOf(probe) === 'rgb(18, 52, 86)', 'new registration after successful retry works');
                check(root.querySelectorAll('style[data-goober-session="acme"]').length === 1, 'still exactly one node after retry');
            } finally {
                host.remove();
            }
        }
    },

    /* ============================== isolation ============================== */

    {
        group: 'isolation',
        name: 'different sessions sharing one target keep separate names and sheets',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-iso-same-target' });
            try {
                const a = createStyleSession({ id: 'iso-same-a', layers: LAYERS, target: root });
                const b = createStyleSession({ id: 'iso-same-b', layers: LAYERS, target: root });

                const ca = a.layer('base').css({ color: 'red' });
                const cb = b.layer('base').css({ color: 'red' });
                check(ca !== cb, 'same content in two sessions yields different class names: ' + ca + ' vs ' + cb);

                const pa = document.createElement('div');
                pa.className = ca;
                const pb = document.createElement('div');
                pb.className = cb;
                root.append(pa, pb);
                check(colorOf(pa) === 'rgb(255, 0, 0)', 'session A rule applies');
                check(colorOf(pb) === 'rgb(255, 0, 0)', 'session B rule applies');

                const na = root.querySelector('style[data-goober-session="iso-same-a"]');
                const nb = root.querySelector('style[data-goober-session="iso-same-b"]');
                check(!!na && !!nb && na !== nb, 'each session owns its own style node on the shared target');
                check(na.textContent.includes('.' + ca) && !na.textContent.includes('.' + cb), 'session A sheet has only A rule');
                check(nb.textContent.includes('.' + cb) && !nb.textContent.includes('.' + ca), 'session B sheet has only B rule');
                check(root.querySelectorAll('style[data-goober-session]').length === 2, 'two marker nodes total');

                // Interleaved extra registration must not cross wires.
                const ca2 = a.layer('overrides').css({ color: '#010203' });
                const cb2 = b.layer('overrides').css({ color: '#040506' });
                check(ca2 !== cb2, 'interleaved follow-up names stay isolated');
                check(na.textContent.includes('.' + ca2) && !nb.textContent.includes('.' + ca2), 'A follow-up lands in A node');
                check(nb.textContent.includes('.' + cb2) && !na.textContent.includes('.' + cb2), 'B follow-up lands in B node');
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'isolation',
        name: 'separate ShadowRoots and their glob replacements never share state',
        async run({ check }) {
            const hostA = document.createElement('div');
            const hostB = document.createElement('div');
            document.body.append(hostA, hostB);
            const rootA = hostA.attachShadow({ mode: 'open' });
            const rootB = hostB.attachShadow({ mode: 'open' });
            try {
                const a = createStyleSession({ id: 'iso-shadow-a', layers: LAYERS, target: rootA });
                const b = createStyleSession({ id: 'iso-shadow-b', layers: LAYERS, target: rootB });
                const ca = a.layer('base').css({ color: '#112233' });
                const cb = b.layer('base').css({ color: '#112233' });
                check(ca !== cb, 'same id grammar? distinct session ids isolate names across roots');

                const pa = document.createElement('div');
                pa.className = ca;
                pa.id = 'iso-shadow-probe-a';
                const pb = document.createElement('div');
                pb.className = cb;
                pb.id = 'iso-shadow-probe-b';
                rootA.appendChild(pa);
                rootB.appendChild(pb);

                // Glob update chain in A only.
                a.layer('base').glob('#iso-shadow-glob-a{color:rgb(10,20,30);}');
                const ga = document.createElement('div');
                ga.id = 'iso-shadow-glob-a';
                rootA.appendChild(ga);
                a.layer('base').glob('#iso-shadow-glob-a{color:rgb(40,50,60);}');
                check(colorOf(ga) === EXPECTED.globDrillV2, 'A glob replacement changes computed color');

                const nodeA = rootA.querySelector('style[data-goober-session="iso-shadow-a"]');
                const nodeB = rootB.querySelector('style[data-goober-session="iso-shadow-b"]');
                check(nodeA.textContent.includes('rgb(40,50,60)') && !nodeA.textContent.includes('rgb(10,20,30)'), 'A glob old block replaced');
                check(!nodeA.textContent.includes('iso-shadow-glob-b'), 'A node never contains B glob');
                check(!nodeB.textContent.includes('iso-shadow-glob-a'), 'B node never contains A glob');
                check(colorOf(pb) === 'rgb(17, 34, 51)', 'B root styles unaffected by A glob update');

                // B performs its own glob update.
                b.layer('base').glob('#iso-shadow-glob-b{color:rgb(7,8,9);}');
                const gb = document.createElement('div');
                gb.id = 'iso-shadow-glob-b';
                rootB.appendChild(gb);
                b.layer('base').glob('#iso-shadow-glob-b{color:rgb(11,12,13);}');
                check(colorOf(gb) === 'rgb(11, 12, 13)', 'B glob replacement works independently');
                check(colorOf(ga) === EXPECTED.globDrillV2, 'A glob color unchanged by B update');
            } finally {
                hostA.remove();
                hostB.remove();
            }
        }
    },

    {
        group: 'isolation',
        name: 'glob replacement is scoped to one session layer across layers',
        async run({ check }) {
            const { host, root } = mountHost({ shadow: true, id: 'case-iso-glob-layers' });
            try {
                const session = createStyleSession({ id: 'iso-glob-layers', layers: LAYERS, target: root });
                const other = createStyleSession({ id: 'iso-glob-other', layers: LAYERS, target: root });

                const baseProbe = document.createElement('div');
                baseProbe.id = 'iso-glob-base-probe';
                const themeProbe = document.createElement('div');
                themeProbe.id = 'iso-glob-theme-probe';
                const otherProbe = document.createElement('div');
                otherProbe.id = 'iso-glob-other-probe';
                root.append(baseProbe, themeProbe, otherProbe);

                // Base-layer glob chain v1 -> v2.
                session.layer('base').glob('#iso-glob-base-probe{color:rgb(10,20,30);}');
                check(colorOf(baseProbe) === 'rgb(10, 20, 30)', 'base glob v1 applied');
                session.layer('base').glob('#iso-glob-base-probe{color:rgb(40,50,60);}');
                check(colorOf(baseProbe) === EXPECTED.globDrillV2, 'base glob v2 applied after replacement');

                // Theme-layer glob chain v1 -> v2.
                session.layer('theme').glob('#iso-glob-theme-probe{color:rgb(100,110,120);}');
                check(colorOf(themeProbe) === 'rgb(100, 110, 120)', 'theme glob v1 applied');
                session.layer('theme').glob('#iso-glob-theme-probe{color:rgb(120,130,140);}');
                check(colorOf(themeProbe) === 'rgb(120, 130, 140)', 'theme glob v2 applied after replacement');
                check(colorOf(baseProbe) === EXPECTED.globDrillV2, 'base layer glob survives theme replacement');

                // A glob in another session on the same root.
                other.layer('base').glob('#iso-glob-other-probe{color:rgb(1,2,3);}');
                check(colorOf(otherProbe) === 'rgb(1, 2, 3)', 'other session glob applies');

                const node = root.querySelector('style[data-goober-session="iso-glob-layers"]');
                const otherNode = root.querySelector('style[data-goober-session="iso-glob-other"]');
                check(node.textContent.includes('@layer base{#iso-glob-base-probe{color:rgb(40,50,60);}}'), 'base replacement stays wrapped in base layer');
                check(node.textContent.includes('@layer theme{#iso-glob-theme-probe{color:rgb(120,130,140);}}'), 'theme replacement stays wrapped in theme layer');
                check(!node.textContent.includes('rgb(10,20,30)') && !node.textContent.includes('rgb(100,110,120)'), 'previous glob blocks removed from this layer chain');
                check(!node.textContent.includes('iso-glob-other-probe'), 'session layer sheet never contains another session glob');
                check(!otherNode.textContent.includes('iso-glob-base-probe'), 'other session sheet never contains this session glob');
                check(root.querySelectorAll('style[data-goober-session]').length === 2, 'both session nodes present');
            } finally {
                host.remove();
            }
        }
    },

    {
        group: 'isolation',
        name: 'two interleaved server renders hydrate as independent sessions',
        async run({ check, fixture }) {
            const hostA = document.createElement('section');
            const hostB = document.createElement('section');
            document.body.append(hostA, hostB);
            try {
                const snapA = fixture.snapshots.acme;
                const snapB = fixture.snapshots.globex;
                hostA.innerHTML = fixture.markup.acme;
                hostB.innerHTML = fixture.markup.globex;

                const sessionA = createStyleSession({ id: snapA.id, layers: snapA.layers, target: document, snapshot: snapA });
                const sessionB = createStyleSession({ id: snapB.id, layers: snapB.layers, target: document, snapshot: snapB });

                check(sessionA.node === hostA.querySelector('style[data-goober-session="acme"]'), 'acme adopts its server node');
                check(sessionB.node === hostB.querySelector('style[data-goober-session="globex"]'), 'globex adopts its server node');
                check(fixture.refs.acme.purple !== fixture.refs.globex.purple, 'shared-content identities differ across the two server sessions');
                check(!snapA.css.includes('.' + fixture.refs.globex.purple), 'acme snapshot lacks globex identity');
                check(!snapB.css.includes('.' + fixture.refs.acme.purple), 'globex snapshot lacks acme identity');

                check(colorOf(document.getElementById('acme-cascade')) === EXPECTED.cascadeNormal, 'acme cascade from first server render');
                check(colorOf(document.getElementById('globex-box')) === EXPECTED.globexBox, 'globex box color from second interleaved render');
                check(colorOf(document.getElementById('globex-purple')) === 'rgb(128, 0, 128)', 'globex shared purple renders');
                check(getComputedStyle(document.getElementById('globex-spin')).animationName === fixture.refs.globex.spinName, 'globex animation name matches its keyframes');

                check(document.querySelectorAll('style[data-goober-session="acme"]').length === 1, 'acme node unique in document');
                check(document.querySelectorAll('style[data-goober-session="globex"]').length === 1, 'globex node unique in document');
            } finally {
                hostA.remove();
                hostB.remove();
            }
        }
    }
];
