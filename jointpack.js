/**
 * Joint placement for a group of fixed-size, associated texture atlases
 * (e.g. base-color at 2x density plus block-compressed normal / roughness
 * pages that must share one UV set).
 *
 * The packer places ONE shared content rectangle per material in *base
 * pixel* coordinates.  Every channel derives its own pixel rectangles by
 * multiplying the base rect by the channel's integer `scale`, and its
 * allocation (occupied) box is the smallest rectangle that
 *
 *   1. contains the channel content plus that channel's four-side
 *      padding (padding is rotated together with the material), and
 *   2. has all four edges on the channel's horizontal / vertical
 *      compression grid (`blockW` / `blockH`).
 *
 * Because the shared base content rect is the single source of truth, the
 * content boxes of every channel coincide exactly when mapped back to
 * base coordinates and therefore share one UV set.  Occupied boxes are
 * allowed to differ per channel (different padding / block specs /
 * alignment slack), and are checked for non-overlap independently on
 * every channel page.
 *
 * The input (`spec`, its `channels` and `materials` arrays and every
 * field inside them) is never mutated and the input order is preserved in
 * the returned `placements` / `failed` lists.
 *
 * @typedef {Object} JointPadding
 * @property {number} left   Left padding, in the channel's pixels.
 * @property {number} right  Right padding, in the channel's pixels.
 * @property {number} top    Top padding, in the channel's pixels.
 * @property {number} bottom Bottom padding, in the channel's pixels.
 */

/**
 * @typedef {Object} JointChannelSpec
 * @property {string} id          Stable channel id (referenced by
 *                                `material.padding`).
 * @property {number} scale       Positive integer pixel multiplier
 *                                relative to the base page.
 * @property {number} blockW      Horizontal compression block size
 *                                (e.g. 4 for BCn, 6 for an ASTC 6x5
 *                                block).
 * @property {number} blockH      Vertical compression block size.
 * @property {string} [label]    Optional human-readable label.
 */

/**
 * @typedef {Object} JointMaterialSpec
 * @property {string|number} id       Material id (returned in `failed`
 *                                    when it cannot be placed).
 * @property {number} width           Base content width in base pixels.
 * @property {number} height          Base content height in base pixels.
 * @property {boolean} rotatable      Whether a unified 90 degree turn is
 *                                    allowed for this material.
 * @property {Object<string, JointPadding>|JointPadding[]} padding
 *                                    Per-channel four-side padding in
 *                                    channel pixels.  Either a map keyed
 *                                    by channel id or an array aligned
 *                                    with `spec.channels`.
 */

/**
 * @typedef {Object} JointAtlasSpec
 * @property {{width: number, height: number}} base
 *                                    Fixed base page size in base pixels.
 * @property {JointChannelSpec[]} channels
 *                                    Fixed channel pages; channel page
 *                                    size is `base * scale`.
 * @property {JointMaterialSpec[]} materials
 *                                    Materials to place, in input order.
 */

/**
 * @typedef {Object} Rect
 * @property {number} x
 * @property {number} y
 * @property {number} w
 * @property {number} h
 */

/**
 * Rotate four-side padding together with a 90 degree clockwise turn in
 * the top-left-origin (y-down) atlas frame: the old left margin becomes
 * the new top margin, old top becomes new right, old right becomes new
 * bottom and old bottom becomes new left.
 *
 * @param {JointPadding} p
 * @return {JointPadding}
 */
export function rotatePaddingCW(p) {
    return {left: p.bottom, right: p.top, top: p.left, bottom: p.right};
}

/**
 * Normalize a material's per-channel padding into a map keyed by channel
 * id, validating every value.  Returns fresh objects; the input is not
 * touched.
 *
 * @param {JointMaterialSpec} material
 * @param {JointChannelSpec[]} channels
 * @return {Object<string, JointPadding>}
 */
function resolvePadding(material, channels) {
    const raw = material.padding;
    const map = {};

    if (Array.isArray(raw)) {
        if (raw.length !== channels.length) {
            throw new TypeError(
                `material "${material.id}": padding array length ` +
                `${raw.length} does not match ${channels.length} channels`);
        }
        channels.forEach((ch, i) => {
            map[ch.id] = normalizePadding(raw[i], material.id, ch.id);
        });
    } else if (raw && typeof raw === 'object') {
        for (const ch of channels) {
            const p = raw[ch.id];
            if (!p) {
                throw new TypeError(
                    `material "${material.id}": missing padding for channel "${ch.id}"`);
            }
            map[ch.id] = normalizePadding(p, material.id, ch.id);
        }
    } else {
        throw new TypeError(`material "${material.id}": padding must be a map or array`);
    }

    return map;
}

function normalizePadding(p, materialId, channelId) {
    if (!p || typeof p !== 'object') {
        throw new TypeError(`material "${materialId}", channel "${channelId}": invalid padding`);
    }
    for (const side of ['left', 'right', 'top', 'bottom']) {
        if (!Number.isInteger(p[side]) || p[side] < 0) {
            throw new TypeError(
                `material "${materialId}", channel "${channelId}": padding.${side} ` +
                `must be a non-negative integer (got ${p[side]})`);
        }
    }
    return {left: p.left, right: p.right, top: p.top, bottom: p.bottom};
}

function validateSpec(spec) {
    if (!spec || typeof spec !== 'object') {
        throw new TypeError('packJointAtlases: spec must be an object');
    }
    if (!spec.base || !isPositiveInt(spec.base.width) || !isPositiveInt(spec.base.height)) {
        throw new TypeError('packJointAtlases: spec.base.width/height must be positive integers');
    }
    if (!Array.isArray(spec.channels) || spec.channels.length === 0) {
        throw new TypeError('packJointAtlases: spec.channels must be a non-empty array');
    }
    const channelIds = new Set();
    for (const ch of spec.channels) {
        if (!ch || typeof ch.id !== 'string' || ch.id.length === 0) {
            throw new TypeError('packJointAtlases: every channel needs a string id');
        }
        if (channelIds.has(ch.id)) {
            throw new TypeError(`packJointAtlases: duplicate channel id "${ch.id}"`);
        }
        channelIds.add(ch.id);
        if (!isPositiveInt(ch.scale)) {
            throw new TypeError(`channel "${ch.id}": scale must be a positive integer`);
        }
        if (!isPositiveInt(ch.blockW) || !isPositiveInt(ch.blockH)) {
            throw new TypeError(`channel "${ch.id}": blockW/blockH must be positive integers`);
        }
    }
    if (!Array.isArray(spec.materials)) {
        throw new TypeError('packJointAtlases: spec.materials must be an array');
    }
    const materialIds = new Set();
    spec.materials.forEach((m, i) => {
        if (!m || typeof m !== 'object') {
            throw new TypeError(`materials[${i}] must be an object`);
        }
        const id = m.id === undefined ? i : m.id;
        if (materialIds.has(id)) {
            throw new TypeError(`packJointAtlases: duplicate material id "${id}"`);
        }
        materialIds.add(id);
        if (!isPositiveInt(m.width) || !isPositiveInt(m.height)) {
            throw new TypeError(`material "${id}": width/height must be positive integers`);
        }
        if (typeof m.rotatable !== 'boolean') {
            throw new TypeError(`material "${id}": rotatable must be a boolean`);
        }
        resolvePadding(m, spec.channels); // validates eagerly
    });
}

function isPositiveInt(v) {
    return Number.isInteger(v) && v > 0;
}

/**
 * Effective (rotation-aware) padding for one material/channel.
 *
 * @param {JointPadding} padding
 * @param {boolean} rotated
 * @return {JointPadding} fresh object
 */
function effectivePadding(padding, rotated) {
    return rotated ? rotatePaddingCW(padding) : {
        left: padding.left, right: padding.right,
        top: padding.top, bottom: padding.bottom,
    };
}

/**
 * Compute every channel's geometry for a candidate shared base content
 * origin.  All coordinates are integers in the channel's pixel space.
 *
 * @param {JointMaterialSpec} material
 * @param {Object<string, JointPadding>} paddingByChannel
 * @param {JointChannelSpec} channel
 * @param {boolean} rotated
 * @param {number} bx Base-space content origin x.
 * @param {number} by Base-space content origin y.
 * @return {{content: Rect, padding: JointPadding, padded: Rect, occupied: Rect, baseW: number, baseH: number}}
 */
function channelGeometry(material, paddingByChannel, channel, rotated, bx, by) {
    const scale = channel.scale;
    const baseW = rotated ? material.height : material.width;
    const baseH = rotated ? material.width : material.height;
    const padding = effectivePadding(paddingByChannel[channel.id], rotated);

    const content = {x: bx * scale, y: by * scale, w: baseW * scale, h: baseH * scale};

    // Content expanded by the requested four-side padding (pre-snap).
    const padded = {
        x: content.x - padding.left,
        y: content.y - padding.top,
        w: content.w + padding.left + padding.right,
        h: content.h + padding.top + padding.bottom,
    };

    // Grid-aligned allocation: edges snap outward so the occupied box
    // always contains the padded box and every edge lies on the block
    // grid.  Extra band between `padded` and `occupied` is alignment
    // slack that may stay empty.
    const occupiedX = Math.floor(padded.x / channel.blockW) * channel.blockW;
    const occupiedY = Math.floor(padded.y / channel.blockH) * channel.blockH;
    const occupiedRight = Math.ceil((padded.x + padded.w) / channel.blockW) * channel.blockW;
    const occupiedBottom = Math.ceil((padded.y + padded.h) / channel.blockH) * channel.blockH;
    const occupied = {
        x: occupiedX,
        y: occupiedY,
        w: occupiedRight - occupiedX,
        h: occupiedBottom - occupiedY,
    };

    return {content, padding, padded, occupied, baseW, baseH};
}

function rectsOverlap(a, b) {
    // Half-open intervals: touching edges are allowed.
    return !(
        a.x + a.w <= b.x ||
        b.x + b.w <= a.x ||
        a.y + a.h <= b.y ||
        b.y + b.h <= a.y
    );
}

function toUV(rect, pageW, pageH) {
    return {
        u0: rect.x / pageW,
        v0: rect.y / pageH,
        u1: (rect.x + rect.w) / pageW,
        v1: (rect.y + rect.h) / pageH,
    };
}

/**
 * Evaluate one candidate base content position against the already placed
 * materials.  Returns the per-channel geometry map when every channel
 * fits its fixed page and its occupied box is disjoint from every placed
 * occupied box on that channel; otherwise `null`.
 *
 * @return {Object<string, ReturnType<typeof channelGeometry>>|null}
 */
function evaluateCandidate(material, paddingByChannel, spec, rotated, bx, by, placed) {
    const baseW = rotated ? material.height : material.width;
    const baseH = rotated ? material.width : material.height;

    // The shared content rect must live inside the fixed base page.
    if (bx < 0 || by < 0 || bx + baseW > spec.base.width || by + baseH > spec.base.height) {
        return null;
    }

    const geometries = {};
    for (const channel of spec.channels) {
        const g = channelGeometry(material, paddingByChannel, channel, rotated, bx, by);
        const pageW = spec.base.width * channel.scale;
        const pageH = spec.base.height * channel.scale;
        const o = g.occupied;

        if (o.x < 0 || o.y < 0 || o.x + o.w > pageW || o.y + o.h > pageH) {
            return null;
        }

        for (const p of placed) {
            if (rectsOverlap(o, p.channelGeometry[channel.id].occupied)) {
                return null;
            }
        }

        geometries[channel.id] = g;
    }
    return geometries;
}

/**
 * Build the sorted set of candidate base-coordinate origins for a
 * material.  Coordinates are the exact contact thresholds where the
 * candidate's grid-snapped occupied edges become adjacent to a placed
 * occupied edge (per channel, using the candidate's own rotated padding
 * and block spec), plus page-edge anchors and shared content-edge
 * corners used by guillotine-style packers.  The Cartesian product of
 * the x and y anchors is searched; evaluation is exact, so anchor
 * completeness only affects search effort, never correctness.
 *
 * @return {{xs: number[], ys: number[]}}
 */
function candidateAnchors(material, paddingByChannel, spec, rotated, placed) {
    const baseW = rotated ? material.height : material.width;
    const baseH = rotated ? material.width : material.height;
    const xSet = new Set([0]);
    const ySet = new Set([0]);

    const addX = (v) => {
        if (Number.isInteger(v) && v >= 0 && v <= spec.base.width - baseW) xSet.add(v);
    };
    const addY = (v) => {
        if (Number.isInteger(v) && v >= 0 && v <= spec.base.height - baseH) ySet.add(v);
    };

    for (const channel of spec.channels) {
        const s = channel.scale;
        const pad = effectivePadding(paddingByChannel[channel.id], rotated);
        const pageW = spec.base.width * s;
        const pageH = spec.base.height * s;

        // Page-edge contact thresholds (occupied box inside the page).
        addX(Math.ceil(pad.left / s));
        addY(Math.ceil(pad.top / s));
        const gridMaxRight = Math.floor(pageW / channel.blockW) * channel.blockW;
        const gridMaxBottom = Math.floor(pageH / channel.blockH) * channel.blockH;
        addX(Math.floor((gridMaxRight - baseW * s - pad.right) / s));
        addY(Math.floor((gridMaxBottom - baseH * s - pad.bottom) / s));

        for (const p of placed) {
            const o = p.channelGeometry[channel.id].occupied;

            // Candidate to the right of the placed occupied box:
            // its left grid edge must reach o.x + o.w.
            addX(Math.ceil((o.x + o.w + pad.left) / s));
            // Candidate to the left: its right grid edge may not pass o.x.
            addX(Math.floor((o.x - baseW * s - pad.right) / s));
            // Candidate below the placed occupied box.
            addY(Math.ceil((o.y + o.h + pad.top) / s));
            // Candidate above it.
            addY(Math.floor((o.y - baseH * s - pad.bottom) / s));

            // Shared base content corners (zero-padding / 1px-grid
            // channels line up with these directly).
            addX(p.base.x);
            addX(p.base.x + p.base.w);
            addY(p.base.y);
            addY(p.base.y + p.base.h);
        }
    }

    return {
        xs: [...xSet].sort((a, b) => a - b),
        ys: [...ySet].sort((a, b) => a - b),
    };
}

/**
 * Anchor search followed by an exact integer-lattice scan fallback.
 * Returns the first (bottom-most, then left-most) feasible placement.
 *
 * @return {{x: number, y: number, geometry: Object}|null}
 */
function findPosition(material, paddingByChannel, spec, rotated, placed) {
    const {xs, ys} = candidateAnchors(material, paddingByChannel, spec, rotated, placed);

    // Bottom-left order: smallest y first, then smallest x.
    for (const y of ys) {
        for (const x of xs) {
            const geometry = evaluateCandidate(material, paddingByChannel, spec, rotated, x, y, placed);
            if (geometry) return {x, y, geometry};
        }
    }

    // Fallback: exhaustive scan of every integer base origin.  This is
    // complete for the integer base lattice used by this packer and only
    // runs when the anchor heuristic misses a feasible corner.
    const baseW = rotated ? material.height : material.width;
    const baseH = rotated ? material.width : material.height;
    for (let y = 0; y <= spec.base.height - baseH; y++) {
        for (let x = 0; x <= spec.base.width - baseW; x++) {
            const geometry = evaluateCandidate(material, paddingByChannel, spec, rotated, x, y, placed);
            if (geometry) return {x, y, geometry};
        }
    }

    return null;
}

/**
 * Pack a group of associated fixed-size atlases with one shared UV set.
 *
 * The original one-shot `potpack(boxes)` interface in `index.js` is
 * unchanged; this is the joint entry point for multi-channel materials.
 *
 * Deterministic greedy placement in input order: for each material the
 * unrotated orientation is tried first, then the unified 90 degree turn
 * when `material.rotatable` is true.  No global optimum is attempted.
 * Materials that have no feasible position under the constraints are
 * reported by id in `result.failed`; the other materials are still
 * placed and every returned layout is fully valid.
 *
 * @param {JointAtlasSpec} spec
 * @return {{
 *   ok: boolean,
 *   base: {width: number, height: number},
 *   channels: Array<{id: string, label?: string, scale: number, blockW: number, blockH: number, width: number, height: number}>,
 *   placements: Array<Object>,
 *   failed: Array<string|number>,
 *   failedDetails: Array<{id: string|number, index: number, reason: string}>,
 *   stats: Object
 * }}
 */
export function packJointAtlases(spec) {
    validateSpec(spec);

    const paddingByMaterial = new Map(
        spec.materials.map((m) => [m, resolvePadding(m, spec.channels)]));

    const placed = []; // {id, index, rotated, base, uv, channelGeometry}
    const failedDetails = [];

    spec.materials.forEach((material, index) => {
        const paddingByChannel = paddingByMaterial.get(material);
        const rotations = material.rotatable ? [false, true] : [false];

        let choice = null;
        let usedRotated = false;
        for (const rotated of rotations) {
            const found = findPosition(material, paddingByChannel, spec, rotated, placed);
            if (found) {
                choice = found;
                usedRotated = rotated;
                break;
            }
        }

        const id = material.id === undefined ? index : material.id;

        if (!choice) {
            failedDetails.push({
                id,
                index,
                reason: material.rotatable
                    ? 'no shared base position satisfies every channel page, padding and block-grid constraint (tried 0 and 90 degree rotation)'
                    : 'no shared base position satisfies every channel page, padding and block-grid constraint (rotation not allowed)',
            });
            return;
        }

        const {x, y, geometry} = choice;
        const rotated = usedRotated;
        const baseW = rotated ? material.height : material.width;
        const baseH = rotated ? material.width : material.height;

        const uv = toUV({x, y, w: baseW, h: baseH}, spec.base.width, spec.base.height);

        const channels = {};
        for (const channel of spec.channels) {
            const g = geometry[channel.id];
            const pageW = spec.base.width * channel.scale;
            const pageH = spec.base.height * channel.scale;
            channels[channel.id] = {
                scale: channel.scale,
                block: {w: channel.blockW, h: channel.blockH},
                page: {width: pageW, height: pageH},
                content: g.content,
                padding: g.padding,
                padded: g.padded,
                occupied: g.occupied,
                uv: toUV(g.content, pageW, pageH),
            };
        }

        placed.push({
            id,
            index,
            rotated,
            base: {x, y, w: baseW, h: baseH},
            uv,
            channels,
            // Internal collision geometry keyed by channel id.
            channelGeometry: geometry,
        });
    });

    // Strip internal-only geometry from the public placements (the same
    // data is exposed per channel as `channels[id].occupied`).
    const placements = placed.map((p) => ({
        id: p.id,
        index: p.index,
        rotated: p.rotated,
        base: p.base,
        uv: p.uv,
        channels: p.channels,
    }));

    const failed = failedDetails.map((f) => f.id);

    const channelStats = {};
    for (const channel of spec.channels) {
        const pageW = spec.base.width * channel.scale;
        const pageH = spec.base.height * channel.scale;
        let occupiedArea = 0;
        for (const p of placed) {
            const o = p.channels[channel.id].occupied;
            occupiedArea += o.w * o.h;
        }
        channelStats[channel.id] = {
            width: pageW,
            height: pageH,
            occupiedArea,
            fill: pageW * pageH ? occupiedArea / (pageW * pageH) : 0,
        };
    }

    return {
        ok: failed.length === 0,
        base: {width: spec.base.width, height: spec.base.height},
        channels: spec.channels.map((ch) => ({
            id: ch.id,
            ...(ch.label !== undefined ? {label: ch.label} : {}),
            scale: ch.scale,
            blockW: ch.blockW,
            blockH: ch.blockH,
            width: spec.base.width * ch.scale,
            height: spec.base.height * ch.scale,
        })),
        placements,
        failed,
        failedDetails,
        stats: {channels: channelStats},
    };
}

/**
 * Independent geometric verification of a {@link packJointAtlases}
 * result against its spec.  Recomputes every rect from the spec and
 * checks the shared-base coincidence, unified rotation + padding
 * rotation, grid alignment, page bounds and per-channel non-overlap.
 *
 * @param {JointAtlasSpec} spec
 * @param {ReturnType<typeof packJointAtlases>} result
 * @return {{ok: boolean, checks: Array<{name: string, ok: boolean, detail?: string}>, errors: string[]}}
 */
export function verifyJointLayout(spec, result) {
    const checks = [];
    const errors = [];
    const record = (name, ok, detail) => {
        checks.push({name, ok, ...(detail !== undefined ? {detail} : {})});
        if (!ok) errors.push(`${name}${detail ? `: ${detail}` : ''}`);
    };

    validateSpec(spec);

    const placementById = new Map(result.placements.map((p) => [p.id, p]));
    const inputById = new Map(spec.materials.map((m, i) => [m.id === undefined ? i : m.id, m]));

    // Every input material is either placed or reported failed.
    for (const [id, material] of inputById) {
        const isPlaced = placementById.has(id);
        const isFailed = result.failed.includes(id);
        record(`coverage:${id}`, isPlaced !== isFailed,
            `placed=${isPlaced} failed=${isFailed}`);
        if (!isPlaced && !isFailed) errors.push(`material "${id}" is neither placed nor failed`);
        if (isPlaced && isFailed) errors.push(`material "${id}" is both placed and failed`);
    }
    for (const id of result.failed) {
        if (!inputById.has(id)) errors.push(`failed id "${id}" is not in input materials`);
    }

    // Placements follow input order.
    const orderedIds = result.placements.map((p) => p.id);
    const expectedOrder = spec.materials
        .map((m, i) => (m.id === undefined ? i : m.id))
        .filter((id) => placementById.has(id));
    record('placement-order', JSON.stringify(orderedIds) === JSON.stringify(expectedOrder),
        `got [${orderedIds.join(', ')}] expected [${expectedOrder.join(', ')}]`);

    const uvClose = (a, b) => Math.abs(a - b) <= 1e-12;

    for (const p of result.placements) {
        const material = inputById.get(p.id);
        if (!material) {
            record(`material:${p.id}`, false, 'placement has no matching input material');
            continue;
        }

        // Rotation legality and shared base size.
        const expectedBaseW = p.rotated ? material.height : material.width;
        const expectedBaseH = p.rotated ? material.width : material.height;
        if (p.rotated && !material.rotatable) {
            record(`rotation-allowed:${p.id}`, false, 'material is not rotatable but placement is rotated');
        }
        record(`base-size:${p.id}`,
            p.base.w === expectedBaseW && p.base.h === expectedBaseH,
            `got ${p.base.w}x${p.base.h}, expected ${expectedBaseW}x${expectedBaseH}`);
        record(`base-bounds:${p.id}`,
            p.base.x >= 0 && p.base.y >= 0 &&
            p.base.x + p.base.w <= spec.base.width &&
            p.base.y + p.base.h <= spec.base.height,
            `base rect ${JSON.stringify(p.base)} on ${spec.base.width}x${spec.base.height}`);

        // Common UV matches the base content rect.
        const expectedUV = toUV(p.base, spec.base.width, spec.base.height);
        record(`common-uv:${p.id}`,
            uvClose(p.uv.u0, expectedUV.u0) && uvClose(p.uv.v0, expectedUV.v0) &&
            uvClose(p.uv.u1, expectedUV.u1) && uvClose(p.uv.v1, expectedUV.v1),
            `uv=${JSON.stringify(p.uv)} expected=${JSON.stringify(expectedUV)}`);

        for (const channel of spec.channels) {
            const tag = `${p.id}/${channel.id}`;
            const pc = p.channels[channel.id];
            if (!pc) {
                record(`channel-present:${tag}`, false, 'missing channel result');
                continue;
            }
            const pageW = spec.base.width * channel.scale;
            const pageH = spec.base.height * channel.scale;

            // Content box is exactly the shared base rect scaled.
            const expectedContent = {
                x: p.base.x * channel.scale,
                y: p.base.y * channel.scale,
                w: p.base.w * channel.scale,
                h: p.base.h * channel.scale,
            };
            record(`content-coincides-base:${tag}`,
                rectEq(pc.content, expectedContent),
                `content=${JSON.stringify(pc.content)} expected=${JSON.stringify(expectedContent)}`);

            // Channel-derived UV is identical to the common UV.
            const channelUV = toUV(pc.content, pageW, pageH);
            record(`uv-shared:${tag}`,
                uvClose(pc.uv.u0, p.uv.u0) && uvClose(pc.uv.v0, p.uv.v0) &&
                uvClose(pc.uv.u1, p.uv.u1) && uvClose(pc.uv.v1, p.uv.v1),
                `channel uv=${JSON.stringify(pc.uv)} common=${JSON.stringify(p.uv)}`);

            // Effective padding equals the rotation-aware input padding.
            const inputPadding = Array.isArray(material.padding)
                ? material.padding[spec.channels.indexOf(channel)]
                : material.padding[channel.id];
            const expectedPadding = p.rotated ? rotatePaddingCW(inputPadding) : {
                left: inputPadding.left, right: inputPadding.right,
                top: inputPadding.top, bottom: inputPadding.bottom,
            };
            record(`padding-rotation:${tag}`,
                padEq(pc.padding, expectedPadding),
                `effective=${JSON.stringify(pc.padding)} expected=${JSON.stringify(expectedPadding)}`);

            // Padded rect = content + effective padding.
            const expectedPadded = {
                x: pc.content.x - expectedPadding.left,
                y: pc.content.y - expectedPadding.top,
                w: pc.content.w + expectedPadding.left + expectedPadding.right,
                h: pc.content.h + expectedPadding.top + expectedPadding.bottom,
            };
            record(`padded-box:${tag}`, rectEq(pc.padded, expectedPadded),
                `padded=${JSON.stringify(pc.padded)} expected=${JSON.stringify(expectedPadded)}`);

            // Occupied box is the outward grid snap of the padded box.
            const expectedOccX = Math.floor(expectedPadded.x / channel.blockW) * channel.blockW;
            const expectedOccY = Math.floor(expectedPadded.y / channel.blockH) * channel.blockH;
            const expectedOccRight = Math.ceil((expectedPadded.x + expectedPadded.w) / channel.blockW) * channel.blockW;
            const expectedOccBottom = Math.ceil((expectedPadded.y + expectedPadded.h) / channel.blockH) * channel.blockH;
            const expectedOccupied = {
                x: expectedOccX, y: expectedOccY,
                w: expectedOccRight - expectedOccX,
                h: expectedOccBottom - expectedOccY,
            };
            record(`occupied-grid-snap:${tag}`, rectEq(pc.occupied, expectedOccupied),
                `occupied=${JSON.stringify(pc.occupied)} expected=${JSON.stringify(expectedOccupied)}`);

            // All four occupied edges lie on the compression grid.
            const o = pc.occupied;
            record(`grid-edges:${tag}`,
                o.x % channel.blockW === 0 && (o.x + o.w) % channel.blockW === 0 &&
                o.y % channel.blockH === 0 && (o.y + o.h) % channel.blockH === 0,
                `edges x=${o.x}/${o.x + o.w} mod ${channel.blockW}, y=${o.y}/${o.y + o.h} mod ${channel.blockH}`);

            // Occupied contains padded (requested padding is honoured).
            record(`padding-contained:${tag}`,
                o.x <= pc.padded.x && o.y <= pc.padded.y &&
                o.x + o.w >= pc.padded.x + pc.padded.w &&
                o.y + o.h >= pc.padded.y + pc.padded.h,
                `occupied=${JSON.stringify(o)} padded=${JSON.stringify(pc.padded)}`);

            // Occupied box inside the fixed channel page.
            record(`page-bounds:${tag}`,
                o.x >= 0 && o.y >= 0 && o.x + o.w <= pageW && o.y + o.h <= pageH,
                `occupied=${JSON.stringify(o)} page=${pageW}x${pageH}`);
        }
    }

    // Pairwise non-overlap of occupied boxes on each channel page.
    for (const channel of spec.channels) {
        const boxes = result.placements
            .map((p) => ({id: p.id, o: p.channels[channel.id].occupied}));
        for (let i = 0; i < boxes.length; i++) {
            for (let j = i + 1; j < boxes.length; j++) {
                const a = boxes[i];
                const b = boxes[j];
                const overlap = rectsOverlap(a.o, b.o);
                record(`non-overlap:${channel.id}:${a.id}~${b.id}`, !overlap,
                    overlap ? `${JSON.stringify(a.o)} overlaps ${JSON.stringify(b.o)}` : undefined);
                if (overlap) errors.push(`channel "${channel.id}": occupied boxes of ${a.id} and ${b.id} overlap`);
            }
        }
    }

    return {ok: errors.length === 0, checks, errors};
}

function rectEq(a, b) {
    return a.x === b.x && a.y === b.y && a.w === b.w && a.h === b.h;
}

function padEq(a, b) {
    return a.left === b.left && a.right === b.right && a.top === b.top && a.bottom === b.bottom;
}
