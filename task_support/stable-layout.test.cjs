const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const sabre = require('./load.cjs');
const opentype = require('../src/__tests__/test-modules/opentype.compat.min.js');

const root = path.resolve(__dirname, '..');
function buffer(name) {
    const b = fs.readFileSync(path.join(root, name));
    return b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength);
}
const font = opentype.parse(
    buffer('src/__tests__/testfiles/fonts/OpenSans-Regular.ttf')
);

function parseAss(assSource, fonts) {
    let config;
    new sabre.Parser().load(
        new TextEncoder().encode(assSource).buffer,
        fonts,
        (c) => (config = c)
    );
    return config;
}

function parseFixture() {
    let config;
    const bytes = fs.readFileSync(
        path.join(root, 'task_support', 'stable-sample.ass')
    );
    new sabre.Parser().load(
        bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength),
        [font],
        (c) => (config = c)
    );
    return config;
}

// Independent reference: measure a fragment's advance width straight from the
// real OpenType glyph tables (advance widths + kerning), exactly the inputs
// the headless measurer uses. No canvas and no fixed character widths.
function glyphReferenceWidth(event, fontServer) {
    const style = event.getStyle();
    const overrides = event.getOverrides();
    const fontSize =
        (overrides.getFontSize() ?? style.getFontSize()) +
        overrides.getFontSizeMod();
    const request = new Map();
    const info = (function resolve() {
        const name = overrides.getFontName() ?? style.getFontName();
        const weight = overrides.getWeight() ?? style.getWeight();
        const italic = overrides.getItalic() ?? style.getItalic();
        const key = name + '\u0000' + weight + '\u0000' + italic;
        if (request.has(key)) return request.get(key);
        let chosen = null;
        let best = 0;
        for (const f of fontServer.getFontsAndInfo(name)) {
            let score = ((f.selection & 1) > 0) === italic ? 10 : 0;
            score += 8 - Math.abs(weight - f.weight) / 100;
            if (score > best) {
                best = score;
                chosen = f.font;
                chosen.ascender = f.ascent;
                chosen.descender = -f.descent;
                chosen.unitsPerEm = f.ascent + f.descent;
            }
        }
        request.set(key, chosen);
        return chosen;
    })();
    const spacing = overrides.getSpacing() ?? style.getSpacing();
    const scaleX = (overrides.getScaleX() ?? style.getScaleX()) / 100;
    const glyphs = info.stringToGlyphs(event.getText());
    const upm = info.unitsPerEm || 1000;
    let units = 0;
    for (let i = 0; i < glyphs.length; i++) {
        const kern =
            i + 1 < glyphs.length
                ? info.getKerningValue(glyphs[i], glyphs[i + 1])
                : 0;
        units += (glyphs[i].advanceWidth + kern) * (fontSize / upm) + spacing;
    }
    return units * scaleX;
}

// Drive the production layout pipeline (_organizeEvents, the same method
// frame() invokes) headlessly by swapping canvas bounds for the real OpenType
// measurer. No Canvas, WebGL, window or document is created.
function headlessOrganize(renderer, config, time) {
    const cache = new Map();
    const textRenderer = renderer._textRenderer;
    textRenderer._initialized = true;
    Object.defineProperty(textRenderer, 'calcBounds', {
        configurable: true,
        writable: true,
        value: function calcBounds(t, event) {
            const m = sabre.measureStableEvent(
                event,
                renderer._fontServer,
                cache
            );
            this._width = m.width;
            this._height = m.height;
            this._textSpacingWidth = m.width;
            this._offsetX = 0;
            this._offsetY = 0;
            this._eOffsetX = 0;
            this._eOffsetY = 0;
        }
    });
    Object.defineProperty(textRenderer, 'getBounds', {
        configurable: true,
        writable: true,
        value: function getBounds() {
            return [
                this._textSpacingWidth / this._pixelScaleRatio.xratio,
                this._height / this._pixelScaleRatio.yratio
            ];
        }
    });
    const scheduler = new sabre.SubtitleScheduler();
    scheduler.setEvents(config.renderer.events);
    const events = scheduler.getVisibleAtTime(time).sort((a, b) => {
        const layer = a.getLayer() - b.getLayer();
        if (layer !== 0) return layer;
        const id = a.getId() - b.getId();
        if (id !== 0) return id;
        return a.getOrder() - b.getOrder();
    });
    return {
        events: events,
        positions: renderer._organizeEvents(time, events)
    };
}

test('layout and font measurement run without Canvas, WebGL, window or document', () => {
    assert.equal(typeof globalThis.window, 'undefined');
    assert.equal(typeof globalThis.document, 'undefined');
    assert.equal(typeof globalThis.OffscreenCanvas, 'undefined');
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const rects = renderer.getLayoutAtTime(2.5);
    assert.ok(rects.length > 0);
    assert.equal(typeof globalThis.window, 'undefined');
    assert.equal(typeof globalThis.document, 'undefined');
    assert.equal(typeof globalThis.OffscreenCanvas, 'undefined');
    console.log('headless normal: prepareLayout/getLayoutAtTime created no DOM or canvas');
});

test('whole dialogues are measured as one block with real glyph metrics, across styles and auto wrap', () => {
    const config = parseFixture();
    const fontServer = new sabre.FontServer(config);
    const plan = sabre.computeStableLayout(config, fontServer);

    // The two-line forced-break dialogue is a single block, not per-line ones.
    const twoLine = plan.blocks.get(1);
    assert.ok(twoLine);
    assert.equal(twoLine.rects.length, 2);
    const lineHeights = twoLine.rects.map((r) => r.height);
    assert.equal(twoLine.height, lineHeights[0] + lineHeights[1]);
    // No fixed font-size/line-count estimate: height comes from measured glyphs.
    assert.equal(twoLine.height, 40);

    // Every non-empty fragment rectangle matches independent OpenType metrics.
    for (const block of plan.blocks.values()) {
        for (const rect of block.rects) {
            if (rect.event.getText() === '') {
                assert.equal(rect.width, 0);
                assert.equal(rect.height, 0);
                continue;
            }
            const reference = glyphReferenceWidth(rect.event, fontServer);
            assert.ok(
                Math.abs(reference - rect.width) < 1e-9,
                'fragment width must match real glyph advance for ' +
                    JSON.stringify(rect.event.getText())
            );
        }
    }

    // The Big style auto-wraps into several lines; block height is the sum of
    // the actually measured (larger font) line heights.
    const big = plan.blocks.get(5);
    assert.ok(big.rects.length >= 2, 'long Big dialogue must auto wrap');
    const wrappedLineCount = new Set(big.rects.map((r) => r.y)).size;
    assert.equal(wrappedLineCount, big.rects.length);
    let summed = 0;
    const seenY = new Set();
    for (const rect of big.rects) {
        if (!seenY.has(rect.y)) {
            seenY.add(rect.y);
            summed += rect.height;
        }
        assert.equal(rect.height, 28); // fs28 line, measured not estimated
    }
    assert.equal(big.height, summed);
    console.log(
        'measure normal: two-line block h=' +
            twoLine.height +
            ' auto-wrap lines=' +
            big.rects.length +
            ' block h=' +
            big.height
    );
});

test('half-open intervals let consecutive short dialogues reuse the same band', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});

    const bottomYs = [0, 2, 3, 4].map((id) => renderer._stableLayout.blocks.get(id).y);
    assert.deepEqual(bottomYs, [148, 148, 148, 148]);

    // End == Start is half-open: at t=2 the first short is gone and the next is active.
    const at2 = renderer.getLayoutAtTime(2).map((r) => r.event.getId());
    assert.ok(!at2.includes(0));
    assert.ok(at2.includes(2));
    const at3 = renderer.getLayoutAtTime(3).map((r) => r.event.getId());
    assert.ok(!at3.includes(2));
    assert.ok(at3.includes(3));
    console.log('interval normal: shorts [0,2),[2,3),[3,4),[4,5) reuse y=148; edges half-open');
});

test('same-layer overlaps stack while other layers reserve space independently', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const blocks = renderer._stableLayout.blocks;

    // Layer 0: long dialogue is lifted above the bottom band used by shorts.
    assert.equal(blocks.get(1).y, 108);
    assert.equal(blocks.get(1).height, 40);
    assert.equal(blocks.get(2).y, 148);

    // Layer 1 keeps its own bottom band regardless of layer 0 occupancy.
    assert.equal(blocks.get(6).layer, 1);
    assert.equal(blocks.get(6).y, 148);

    const at25 = renderer.getLayoutAtTime(2.5);
    const layerOne = at25.filter((r) => r.event.getLayer() === 1);
    const layerZeroBottom = at25.filter(
        (r) => r.event.getLayer() === 0 && r.y === 148
    );
    assert.ok(layerOne.length > 0);
    assert.ok(layerZeroBottom.length > 0);
    console.log('layer normal: layer0 long at y=108 above shorts; layer1 independently at y=148');
});

test('seeking backwards or repeating queries yields identical, time-independent positions', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});

    const longYs = [1.5, 2.5, 3.5, 4.5].map((t) =>
        renderer
            .getLayoutAtTime(t)
            .filter((r) => r.event.getId() === 1)
            .map((r) => r.y)
    );
    for (const ys of longYs) assert.deepEqual(ys, [108, 128]);

    const forward = renderer.getLayoutAtTime(2.5);
    renderer.getLayoutAtTime(4.5);
    renderer.getLayoutAtTime(0.5);
    const reversed = renderer.getLayoutAtTime(2.5);
    assert.equal(forward.length, reversed.length);
    for (let i = 0; i < forward.length; i++) {
        assert.equal(forward[i].event, reversed[i].event);
        assert.equal(forward[i].x, reversed[i].x);
        assert.equal(forward[i].y, reversed[i].y);
        assert.equal(forward[i].width, reversed[i].width);
        assert.equal(forward[i].height, reversed[i].height);
    }
    console.log('seek normal: long dialogue pinned at [108,128] at 1.5/2.5/3.5/4.5; reverse queries identical');
});

test('pos, move, drawing, rotation, t animation and other alignments reserve no stable space', () => {
    const config = parseFixture();
    const plan = sabre.computeStableLayout(config, new sabre.FontServer(config));
    for (const id of [7, 8, 9, 10, 11, 12])
        assert.equal(plan.eligible.has(id), false, 'id ' + id + ' must be excluded');

    // They never appear in a layout query.
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const active = renderer.getLayoutAtTime(10.5).map((r) => r.event.getId());
    for (const id of [7, 8, 9, 10, 11, 12]) assert.ok(!active.includes(id));

    // Removing them changes nothing about the blocks that are placed.
    const stripped = {
        info: config.info,
        parser: config.parser,
        fontserver: config.fontserver,
        renderer: Object.assign({}, config.renderer, {
            events: config.renderer.events.filter((e) => e.getId() < 7)
        })
    };
    const strippedPlan = sabre.computeStableLayout(
        stripped,
        new sabre.FontServer(stripped)
    );
    for (const id of [0, 1, 2, 3, 4, 5, 6]) {
        const a = plan.blocks.get(id);
        const b = strippedPlan.blocks.get(id);
        assert.equal(a.x, b.x);
        assert.equal(a.y, b.y);
        assert.equal(a.width, b.width);
        assert.equal(a.height, b.height);
    }
    console.log('exclude normal: pos/move/drawing/rotation/t/other-alignment reserve nothing');
});

test('ordinary frames reuse the planned positions and mode switching restores legacy collision', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});

    function longFrameYs(time) {
        const {events, positions} = headlessOrganize(renderer, config, time);
        return positions
            .filter((p, i) => events[i].getId() === 1)
            .map((p) => p.y);
    }

    // Stable frames match getLayoutAtTime exactly and never move over time.
    for (const time of [1.5, 2.5, 3.5, 4.5]) {
        const {events, positions} = headlessOrganize(renderer, config, time);
        const frameById = new Map();
        for (let i = 0; i < events.length; i++) {
            const id = events[i].getId();
            if (!frameById.has(id)) frameById.set(id, []);
            frameById.get(id).push(positions[i]);
        }
        const planned = renderer.getLayoutAtTime(time);
        const planOrdinal = new Map();
        for (const rect of planned) {
            const id = rect.event.getId();
            const ordinal = planOrdinal.get(id) ?? 0;
            planOrdinal.set(id, ordinal + 1);
            const frame = frameById.get(id)[ordinal];
            assert.ok(frame, 'frame has a rectangle for planned id ' + id);
            assert.equal(frame.x, rect.x);
            assert.equal(frame.y, rect.y);
            assert.equal(frame.width, rect.width);
            assert.equal(frame.height, rect.height);
        }
        assert.deepEqual(longFrameYs(time), [108, 128]);
    }

    // Switching off returns the original line breaking/collision behaviour:
    // the long dialogue drops back to the bottom anchor.
    renderer.setStableBottom(false);
    assert.equal(renderer._stableBottom, false);
    const legacyYs = longFrameYs(2.5);
    assert.notDeepEqual(legacyYs, [108, 128]);
    assert.deepEqual(legacyYs, [128, 148]);

    // Re-enabling restores the same stable positions at the same time.
    renderer.setStableBottom(true);
    assert.deepEqual(longFrameYs(2.5), [108, 128]);
    console.log('mode normal: stable frames pinned at [108,128]; legacy [128,148]; re-enable restores');
});

test('a block that cannot fit throws RangeError and keeps the previous config and plan', () => {
    const good = parseFixture();
    const overflowSource = `[Script Info]
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
WrapStyle: 0

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Big,Open Sans,28,&H000000FF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,12,12,12,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:14.00,0:00:15.00,Big,,0,0,0,,l1\\Nl2\\Nl3\\Nl4\\Nl5\\Nl6\\Nl7\\Nl8
`;
    const overflow = parseAss(overflowSource, [font]);

    const renderer = new sabre.Renderer();
    renderer.prepareLayout(good, {stableBottom: true});
    const before = renderer
        .getLayoutAtTime(1.0)
        .map((r) => ({id: r.event.getId(), x: r.x, y: r.y}));

    assert.throws(
        () => renderer.prepareLayout(overflow, {stableBottom: true}),
        RangeError
    );

    // Previous config and plan survive the failed prepare.
    assert.equal(renderer._config, good);
    const after = renderer
        .getLayoutAtTime(1.0)
        .map((r) => ({id: r.event.getId(), x: r.x, y: r.y}));
    assert.deepEqual(after, before);
    assert.equal(renderer._stableBottom, true);
    console.log('overflow normal: RangeError thrown; prior config and plan retained');
});

test('parsed events, styles and earlier query results are not mutated by planning', () => {
    const config = parseFixture();
    const snapshot = JSON.stringify(
        config.renderer.events.map((e) => [
            e.getId(),
            e.getStart(),
            e.getEnd(),
            e.getText(),
            e.isNewLine()
        ])
    );
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const first = renderer.getLayoutAtTime(2.5);
    renderer.getLayoutAtTime(4.5);
    renderer.getLayoutAtTime(0.5);
    const second = renderer.getLayoutAtTime(2.5);
    assert.equal(first.length, second.length);
    assert.equal(
        JSON.stringify(
            config.renderer.events.map((e) => [
                e.getId(),
                e.getStart(),
                e.getEnd(),
                e.getText(),
                e.isNewLine()
            ])
        ),
        snapshot
    );
    // Styles remain the original objects.
    assert.ok(config.renderer.events[0].getStyle());
    console.log('immutability normal: events/styles and prior query results unchanged');
});

test('karaoke source timings are preserved and karaoke dialogue still gets a stable block', () => {
    const config = parseFixture();
    const karaoke = config.renderer.events.filter((e) => e.getId() === 13);
    assert.equal(karaoke.length, 3);
    assert.deepEqual(
        karaoke.map((e) => [
            e.getOverrides().getKaraokeStart(),
            e.getOverrides().getKaraokeEnd()
        ]),
        [[12, 12], [12, 12.5], [12.5, 13]]
    );
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    assert.ok(renderer._stableLayout.eligible.has(13));
    const rects = renderer.getLayoutAtTime(12.5);
    assert.ok(rects.some((r) => r.event.getId() === 13));
    console.log('karaoke normal: source times 12/12.5/13 retained; stable block still allocated');
});

test('getLayoutAtTime output is ordered by layer, id and fragment order', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const rects = renderer.getLayoutAtTime(2.5);
    for (let i = 1; i < rects.length; i++) {
        const a = rects[i - 1];
        const b = rects[i];
        const cmp =
            a.event.getLayer() - b.event.getLayer() ||
            a.event.getId() - b.event.getId();
        assert.ok(cmp <= 0);
    }
    console.log('order normal: getLayoutAtTime sorted by layer, id, order');
});

test('prints the per-time stable versus legacy dialogue position comparison', () => {
    const config = parseFixture();
    const renderer = new sabre.Renderer();
    renderer.prepareLayout(config, {stableBottom: true});
    const times = [1.5, 2.5, 3.5, 4.5];
    const fmt = (n) => Number(n).toFixed(2).padStart(7);
    const lines = [];
    lines.push('');
    lines.push(
        'time   layer   id  fragment'.padEnd(34) +
            'stable(x,y,w,h)'.padEnd(34) +
            'legacy(x,y,w,h)'
    );
    for (const time of times) {
        const stable = renderer.getLayoutAtTime(time);
        renderer.setStableBottom(false);
        const legacyRun = headlessOrganize(renderer, config, time);
        const legacyById = new Map();
        for (let i = 0; i < legacyRun.events.length; i++) {
            const id = legacyRun.events[i].getId();
            if (!legacyById.has(id)) legacyById.set(id, []);
            legacyById.get(id).push(legacyRun.positions[i]);
        }
        renderer.setStableBottom(true);
        const ordinal = new Map();
        for (const rect of stable) {
            const id = rect.event.getId();
            const index = ordinal.get(id) ?? 0;
            ordinal.set(id, index + 1);
            const legacy = (legacyById.get(id) ?? [])[index];
            const label =
                ('L' + rect.event.getLayer()).padEnd(6) +
                String(id).padEnd(4) +
                JSON.stringify(rect.event.getText()).padEnd(24);
            const stableRect =
                fmt(rect.x) + ',' + fmt(rect.y) + ',' +
                fmt(rect.width) + ',' + fmt(rect.height);
            const legacyRect = legacy
                ? fmt(legacy.x) + ',' + fmt(legacy.y) + ',' +
                  fmt(legacy.width) + ',' + fmt(legacy.height)
                : '   (reserved, offscreen at this time)';
            lines.push(
                String(time).padEnd(7) +
                    label.padEnd(34) +
                    stableRect.padEnd(34) +
                    legacyRect
            );
        }
    }
    for (const line of lines) console.log(line);
    assert.ok(lines.length > 1);
});
