/*
 |   stable-layout.js
 |----------------
 |  stable-layout.js is copyright Patrick Rhodes Martin 2024.
 |
 |-
 */
//@include [global-constants]
//@include [util]
//@include [color]
//@include [style]
//@include [style-override]
//@include [subtitle-event]
//@include [font-server]
/**
 * @fileoverview Headless, time-independent layout planning for the
 * optional stableBottom collision mode. All measurement uses the real
 * OpenType font objects attached to the parser config; no Canvas, WebGL,
 * window or document access is required.
 */

/**
 * @private
 * @typedef {!{
 *      event:SSASubtitleEvent,
 *      x:number,
 *      y:number,
 *      width:number,
 *      height:number
 * }}
 */
let StableRect;

/**
 * @private
 * @typedef {!{
 *      id:number,
 *      layer:number,
 *      order:number,
 *      start:number,
 *      end:number,
 *      x:number,
 *      y:number,
 *      width:number,
 *      height:number,
 *      marginVertical:number,
 *      rects:Array<StableRect>
 * }}
 */
let StableBlock;

/**
 * Resolve a font the same way the renderer's _findFont does, including the
 * Arial fallback and the ascender/descender/unitsPerEm mutation performed on
 * the shared OpenType font object.
 * @param {FontServer} fontServer the font server built from the parser config.
 * @param {Map<string,{font:Font}>} cache resolution cache.
 * @param {string} name font family name to search for.
 * @param {number} weight weight to search for.
 * @param {boolean} italic whether italics are requested.
 * @return {{font:Font}} the resolved font result.
 * @private
 */
const stableResolveFont = function stableResolveFont (fontServer, cache, name, weight, italic) {
    const cacheKey = name + "\u0000" + weight + "\u0000" + (italic ? 1 : 0);
    const cached = cache.get(cacheKey);
    if (cached !== undefined) return cached;
    let result = null;
    let bestScore = 0;
    const consider = function consider (fonts) {
        for (let i = 0; i < fonts.length; i++) {
            const foundItalic = (fonts[i].selection & 1) > 0;
            const foundWeight = fonts[i].weight;
            let score = 0;
            if (foundItalic === italic) score += 10;
            score += 8 - Math.abs(weight - foundWeight) / 100;
            if (score > bestScore) {
                bestScore = score;
                result = { "font": fonts[i].font };
                result["font"].ascender = fonts[i].ascent;
                result["font"].descender = -fonts[i].descent;
                result["font"].unitsPerEm =
                    fonts[i].ascent + fonts[i].descent;
            }
        }
    };
    consider(fontServer.getFontsAndInfo(name));
    if (result === null) consider(fontServer.getFontsAndInfo("Arial"));
    if (result === null) throw "You forgot to include the font Arial.";
    cache.set(cacheKey, result);
    return result;
};

/**
 * Determine whether a whole dialogue (all fragments sharing an id) is
 * eligible for stable bottom placement. Any pos/move, drawing, rotation,
 * transition or non-bottom-center fragment excludes the entire dialogue.
 * @param {Array<SSASubtitleEvent>} fragments every parsed fragment of one dialogue.
 * @return {boolean} whether the dialogue may reserve a stable block.
 * @private
 */
const stableDialogueEligible = function stableDialogueEligible (fragments) {
    for (let i = 0; i < fragments.length; i++) {
        const event = fragments[i];
        const lineOverrides = event.getLineOverrides();
        if (lineOverrides.hasPosition() || lineOverrides.hasMovement())
            return false;
        if (lineOverrides.getRotationOrigin() !== null) return false;
        const overrides = event.getOverrides();
        if (overrides.getDrawingMode()) return false;
        const rotation = overrides.getRotation();
        if (rotation[0] !== 0 || rotation[1] !== 0 || rotation[2] !== 0)
            return false;
        if (overrides.getTransitions().length > 0) return false;
        if (event.getLineTransitionTargetOverrides().length > 0) return false;
        const alignment =
            overrides.getAlignment() ?? event.getStyle().getAlignment();
        if (alignment !== 2) return false;
    }
    return true;
};

/**
 * Headless reimplementation of Canvas2DTextRenderer.calcBounds/getBounds for
 * script pixels (pixel scale ratio 1). The arithmetic mirrors the canvas text
 * renderer exactly, but only OpenType glyph metrics are touched.
 * @param {SSASubtitleEvent} event the fragment to measure.
 * @param {FontServer} fontServer the font server.
 * @param {Map<string,{font:Font}>} fontCache resolution cache.
 * @return {{width:number,height:number}} collision bounds in script pixels.
 * @private
 */
const stableMeasureEvent = function stableMeasureEvent (event, fontServer, fontCache) {
    const style = event.getStyle();
    const overrides = event.getOverrides();
    const fontSize =
        (overrides.getFontSize() ?? style.getFontSize()) +
        overrides.getFontSizeMod();
    const fontName = overrides.getFontName() ?? style.getFontName();
    const fontWeight = overrides.getWeight() ?? style.getWeight();
    const fontItalicized = overrides.getItalic() ?? style.getItalic();
    const fontInfo = stableResolveFont(
        fontServer,
        fontCache,
        fontName,
        fontWeight,
        fontItalicized
    );
    const spacing = overrides.getSpacing() ?? style.getSpacing();
    const scale = {
        x: (overrides.getScaleX() ?? style.getScaleX()) / 100,
        y: (overrides.getScaleY() ?? style.getScaleY()) / 100
    };
    const text = event.getText();
    // Height mirrors Canvas2DTextRenderer.calcBounds: it is the scaled font
    // size even when the fragment carries no glyphs (e.g. a tag-only fragment).
    const height = fontSize * scale.y;
    if (text === "") return { "width": 0, "height": height };
    const glyphs = fontInfo.font.stringToGlyphs(text);
    const fontUnitsScale = fontInfo.font.unitsPerEm || 1000;
    let textSpacingWidth = 0;
    for (let i = 0; i < glyphs.length; i++) {
        let kerning = 0;
        if (i + 1 < glyphs.length) {
            kerning = fontInfo.font.getKerningValue(
                glyphs[i],
                glyphs[i + 1]
            );
        }
        textSpacingWidth +=
            (glyphs[i].advanceWidth + kerning) *
                (fontSize / fontUnitsScale) +
            spacing;
    }
    return {
        "width": textSpacingWidth * scale.x,
        "height": height
    };
};

/**
 * Headless port of Renderer._wordWrap, driven by real OpenType measurement
 * instead of a canvas.
 * @param {RendererData} config the parser config.
 * @param {Array<SSASubtitleEvent>} events subdivided event fragments.
 * @param {FontServer} fontServer the font server.
 * @param {Map<string,{font:Font}>} fontCache resolution cache.
 * @return {void}
 * @private
 */
const stableWordWrap = function stableWordWrap (config, events, fontServer, fontCache) {
    const measure = function measure (event) {
        return stableMeasureEvent(event, fontServer, fontCache);
    };
    let width = 0;
    let lastId = -1;
    let lineStart = 0;
    const eventWidths = [];
    const resolutionX = config.renderer["resolution_x"];
    const defaultWrapStyle = config.renderer["default_wrap_style"];
    for (let i = 0; i < events.length; i++) {
        const curEvent = events[i];
        if (curEvent.getOverrides().getDrawingMode()) continue;
        if (curEvent.getId() !== lastId) {
            lastId = events[i].getId();
            width = 0;
            lineStart = i;
        }
        let wrapStyle =
            curEvent.getOverrides().getWrapStyle() ?? defaultWrapStyle;
        if (
            wrapStyle < sabre.WrapStyleModes.SMART ||
            wrapStyle > sabre.WrapStyleModes.SMART_INVERSE
        ) {
            wrapStyle = defaultWrapStyle;
        }
        if (wrapStyle === sabre.WrapStyleModes.NONE) continue;
        const style = curEvent.getStyle();
        const overrides = curEvent.getOverrides();
        const styleMargins = style.getMargins();
        const overrideMargins = overrides.getMargins();
        const marginLeft = overrideMargins[0] ?? styleMargins[0];
        const marginRight = overrideMargins[1] ?? styleMargins[1];
        const availableWidth = resolutionX - marginLeft - marginRight;
        const eventWidth = measure(curEvent).width;
        eventWidths[i] = eventWidth;
        if (curEvent.isNewLine()) {
            width = 0;
            lineStart = i;
        }
        if (width + eventWidth > availableWidth) {
            if (
                wrapStyle === sabre.WrapStyleModes.SMART ||
                wrapStyle === sabre.WrapStyleModes.SMART_INVERSE
            ) {
                let internalWidth = 0;
                for (let j = lineStart; j <= i; j++) {
                    if (
                        internalWidth + (eventWidths[j] ?? 0) >
                        availableWidth / 2
                    ) {
                        const offset =
                            wrapStyle === sabre.WrapStyleModes.SMART ? 1 : 0;
                        if (j + offset < events.length) {
                            const internalText =
                                events[j + offset].getText();
                            if (internalText[0] === " ") {
                                if (internalText !== " ")
                                    events[j + offset].setText(
                                        internalText.slice(1)
                                    );
                                else events[j + offset].setText("");
                                eventWidths[j + offset] = measure(
                                    events[j + offset]
                                ).width;
                            }
                            events[j + offset].setNewLine(true);
                            i = j + offset - 1;
                        }
                        break;
                    } else {
                        internalWidth += eventWidths[j] ?? 0;
                    }
                }
            } else if (wrapStyle === sabre.WrapStyleModes.EOL) {
                curEvent.setNewLine(true);
                const internalText = curEvent.getText();
                if (internalText[0] === " ") {
                    if (internalText !== " ")
                        curEvent.setText(internalText.slice(1));
                    else curEvent.setText("");
                    eventWidths[i] = measure(curEvent).width;
                }
                width = eventWidths[i];
                lineStart = i;
            }
        } else {
            width += eventWidth;
        }
    }
};

/**
 * Headless port of Renderer._subdivideEvents. The algorithm is identical to
 * the renderer's; it only touches event objects and sabre helpers (no canvas).
 * @param {Array<SSASubtitleEvent>} events the event fragments to subdivide.
 * @return {void}
 * @private
 */
const stableSubdivideEvents = function stableSubdivideEvents (events) {
    let cur_event, cur_overrides, new_event, next_event, text;
    for (let i = 0; i < events.length; i++) {
        cur_event = events[i];
        cur_overrides = cur_event.getOverrides();
        if (cur_overrides.getDrawingMode()) continue;
        text = cur_event.getText();
        for (let j = 1; j < text.length; j++) {
            if (text[j] === " ") {
                new_event = sabre.cloneEventWithoutText(cur_event);
                new_event.setNewLine(cur_event.isNewLine());
                next_event = sabre.cloneEventWithoutText(cur_event);
                new_event.setText(text.slice(0, j));
                next_event.setText(text.slice(j));
                if (cur_overrides.getKaraokeMode() !== sabre.KaraokeModes.OFF) {
                    const kstart = cur_overrides.getKaraokeStart();
                    const kend = cur_overrides.getKaraokeEnd();
                    const newEnd =
                        ((kend - kstart) * (j - 1)) / (text.length - 1) +
                        kstart;
                    const nextStart =
                        ((kend - kstart) * j) / (text.length - 1) + kstart;
                    const newOverrides = cur_overrides.clone();
                    const nextOverrides = cur_overrides.clone();
                    newOverrides.setKaraokeEnd(newEnd);
                    nextOverrides.setKaraokeStart(nextStart);
                    new_event.setOverrides(newOverrides);
                    next_event.setOverrides(nextOverrides);
                }
                events.splice(i, 1, new_event, next_event);
                break;
            }
        }
        if (cur_event === events[i]) {
            events[i] = sabre.cloneEventWithoutText(cur_event);
            events[i].setText(text);
            events[i].setNewLine(cur_event.isNewLine());
        }
    }
};

/**
 * Headless port of Renderer._mergeEvents.
 * @param {Array<SSASubtitleEvent>} events the wrapped event fragments.
 * @return {void}
 * @private
 */
const stableMergeEvents = function stableMergeEvents (events) {
    for (let i = 0; i < events.length - 1; i++) {
        const firstEvent = events[i];
        const secondEvent = events[i + 1];
        if (
            !secondEvent.isNewLine() &&
            firstEvent.getId() === secondEvent.getId()
        ) {
            if (
                firstEvent.getOverrides() === secondEvent.getOverrides() &&
                firstEvent.getStyle() === secondEvent.getStyle()
            ) {
                firstEvent.setText(firstEvent.getText() + secondEvent.getText());
                events.splice(i + 1, 1);
                i--;
            }
        }
    }
};

/**
 * Compute the stable bottom layout for a parser config. Dialogues are treated
 * as whole units; positions are reserved for their full [Start, End) interval
 * per layer. Throws RangeError without mutating anything when a block cannot
 * fit.
 * @param {RendererData} config the parser config containing events and fonts.
 * @param {FontServer} fontServer the font server for the config.
 * @return {{blocks:Map<number,StableBlock>,eligible:Set<number>}} the plan.
 * @public
 */
sabre["computeStableLayout"] = function computeStableLayout (config, fontServer) {
    const resolutionX = config.renderer["resolution_x"];
    const resolutionY = config.renderer["resolution_y"];
    const fontCache = new Map();
    // Dialogue metadata is captured from the parser's own events first:
    // subdivision clones do not carry order, and these values must reflect
    // the original dialogue rather than any generated fragment.
    const dialogueInfo = new Map();
    const sourceEvents = config.renderer["events"];
    for (let i = 0; i < sourceEvents.length; i++) {
        const source = sourceEvents[i];
        const sourceId = source.getId();
        let info = dialogueInfo.get(sourceId);
        if (info === undefined) {
            info = {
                "layer": source.getLayer(),
                "start": source.getStart(),
                "end": source.getEnd(),
                "order": source.getOrder()
            };
            dialogueInfo.set(sourceId, info);
        } else {
            info.order = Math.min(info.order, source.getOrder());
        }
    }
    // Work on a private copy: subdivision and wrapping mutate arrays and
    // fragment newline/text state, never the parser's own events.
    const events = sourceEvents.slice();
    stableSubdivideEvents(events);
    stableWordWrap(config, events, fontServer, fontCache);
    stableMergeEvents(events);

    const dialogues = new Map();
    for (let i = 0; i < events.length; i++) {
        const id = events[i].getId();
        if (!dialogues.has(id)) dialogues.set(id, []);
        dialogues.get(id).push(events[i]);
    }

    const blocks = new Map();
    const eligible = new Set();
    const dialogueIds = Array.from(dialogues.keys()).sort(function (a, b) {
        const infoA = dialogueInfo.get(a);
        const infoB = dialogueInfo.get(b);
        const layerDiff = infoA.layer - infoB.layer;
        if (layerDiff !== 0) return layerDiff;
        const startDiff = infoA.start - infoB.start;
        if (startDiff !== 0) return startDiff;
        const idDiff = a - b;
        if (idDiff !== 0) return idDiff;
        return infoA.order - infoB.order;
    });

    for (let d = 0; d < dialogueIds.length; d++) {
        const id = dialogueIds[d];
        const fragments = dialogues.get(id);
        if (!stableDialogueEligible(fragments)) continue;
        const first = fragments[0];
        const info = dialogueInfo.get(id);
        const style = first.getStyle();
        const overrideMargins = first.getOverrides().getMargins();
        const styleMargins = style.getMargins();
        const marginVertical =
            overrideMargins[2] || styleMargins[2];

        // Rebuild the block line by line; line breaks come from forced \N
        // and the headless word-wrap pass, never from fragment boundaries.
        // Geometry is the same bottom-center internal layout the renderer
        // builds in _positionEvent/_collideInternally.
        const lines = [];
        let currentLine = null;
        for (let i = 0; i < fragments.length; i++) {
            const fragment = fragments[i];
            if (currentLine === null || fragment.isNewLine()) {
                currentLine = {
                    "fragments": [],
                    "width": 0,
                    "height": 0
                };
                lines.push(currentLine);
            }
            const bounds = stableMeasureEvent(
                fragment,
                fontServer,
                fontCache
            );
            currentLine.fragments.push({
                "event": fragment,
                "width": bounds.width,
                "height": bounds.height
            });
            currentLine.width += bounds.width;
            if (currentLine.fragments.length === 1)
                currentLine.height = bounds.height;
        }
        let blockWidth = 0;
        let blockHeight = 0;
        for (let i = 0; i < lines.length; i++) {
            if (lines[i].width > blockWidth) blockWidth = lines[i].width;
            blockHeight += lines[i].height;
        }
        const start = info.start;
        const end = info.end;
        const layer = info.layer;

        // Natural top when the block rests on the bottom margin.
        const naturalTop = resolutionY - marginVertical - blockHeight;
        const rects = [];
        let lineTopOffset = 0;
        for (let i = 0; i < lines.length; i++) {
            const line = lines[i];
            const lineX = (resolutionX - line.width) / 2;
            let fragmentXOffset = 0;
            for (let j = 0; j < line.fragments.length; j++) {
                const piece = line.fragments[j];
                // Tag-only fragments render as zero-size (the renderer's
                // _positionEvent returns early for empty text), but their
                // measured font height still contributes to the line/block
                // geometry accumulated above.
                const empty = piece.event.getText() === "";
                rects.push({
                    "event": piece.event,
                    "x": lineX + fragmentXOffset,
                    "y": naturalTop + lineTopOffset,
                    "width": empty ? 0 : piece.width,
                    "height": empty ? 0 : piece.height
                });
                fragmentXOffset += piece.width;
            }
            lineTopOffset += line.height;
        }
        const block = {
            "id": id,
            "layer": layer,
            "order": info.order,
            "start": start,
            "end": end,
            "x": (resolutionX - blockWidth) / 2,
            "y": naturalTop,
            "width": blockWidth,
            "height": blockHeight,
            "marginVertical": marginVertical,
            "rects": rects
        };

        // Pick the lowest band that fits, only avoiding blocks whose display
        // intervals actually intersect. Edge contact is allowed and intervals
        // are half-open, so End == Start reuses the same band.
        const placed = Array.from(blocks.values()).filter(function (other) {
            return (
                other.layer === layer &&
                other.start < end &&
                start < other.end
            );
        });
        let candidateBottom = resolutionY - marginVertical;
        for (;;) {
            const candidateTop = candidateBottom - blockHeight;
            if (candidateTop < 0) {
                throw new RangeError(
                    "stableBottom: dialogue id " +
                        id +
                        " cannot fit in the available vertical space."
                );
            }
            const blockers = placed.filter(function (other) {
                return (
                    other.y < candidateBottom &&
                    other.y + other.height > candidateTop
                );
            });
            if (blockers.length === 0) {
                // Shift the whole block, keeping every internal fragment
                // offset intact for the whole [Start, End) interval.
                const shift = candidateTop - naturalTop;
                block.y = candidateTop;
                for (let i = 0; i < block.rects.length; i++)
                    block.rects[i].y += shift;
                break;
            }
            let highestTop = blockers[0].y;
            for (let i = 1; i < blockers.length; i++) {
                if (blockers[i].y < highestTop) highestTop = blockers[i].y;
            }
            candidateBottom = highestTop;
        }
        blocks.set(id, block);
        eligible.add(id);
    }
    return { "blocks": blocks, "eligible": eligible };
};

/**
 * Headless fragment measurement in script pixels, exposed so the renderer can
 * size eligible fragments with the exact metrics the planner used without
 * touching a canvas.
 * @param {SSASubtitleEvent} event the fragment to measure.
 * @param {FontServer} fontServer the font server.
 * @param {Map<string,{font:Font}>} fontCache resolution cache.
 * @return {{width:number,height:number}} collision bounds in script pixels.
 * @public
 */
sabre["measureStableEvent"] = function measureStableEvent (
    event,
    fontServer,
    fontCache
) {
    return stableMeasureEvent(event, fontServer, fontCache);
};
