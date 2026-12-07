// Synthetic rotation planner.
//
// All numbers come from the supplied fixture table. Nothing here models
// weather, sensors, agronomy or economics: it is a small exact constraint
// solver over the public synthetic state-transition table.
//
// Public scope: at most 2 plots, 3 seasons, 4 crops (a fallow crop may be
// present). Every resource and yield is a non-negative integer; nitrogenDelta
// may be negative.

const MAX_PLOTS = 2;
const MAX_SEASONS = 3;
const MAX_CROPS = 4;

/** Plan a rotation exactly. Never throws for malformed input. */
export function planRotation(input) {
  let value;
  try {
    value = validateInput(input);
  } catch (err) {
    // Defensive: validation must not throw, but never let a malformed input
    // escape as an exception.
    return makeResult('invalid', null, 0, 0, [`invalid input: ${err?.message ?? String(err)}`]);
  }
  if (!value.ok) return makeResult('invalid', null, 0, 0, value.errors);

  const model = value.model;
  if (model.seasons === 0 || model.plots.length === 0) {
    // Vacuously feasible: no plot-season cell has to be planted.
    return makeResult('ok', [], 0, 0, []);
  }

  const best = search(model);
  if (best) {
    return makeResult('ok', best.plan, best.totalYield, best.totalWater, []);
  }
  return makeResult('infeasible', null, 0, 0, diagnoseInfeasible(model));
}

// ---------------------------------------------------------------------------
// Result helpers
// ---------------------------------------------------------------------------

function makeResult(status, plan, totalYield, totalWater, errors) {
  return {
    status,
    plan,
    totalYield,
    totalWater,
    errors,
  };
}

// ---------------------------------------------------------------------------
// Validation / normalisation
// ---------------------------------------------------------------------------

class ValidationBag {
  constructor() {
    this.errors = [];
  }
  add(message) {
    this.errors.push(message);
  }
}

function isPlainObject(v) {
  return typeof v === 'object' && v !== null && !Array.isArray(v);
}

function isNonNegInt(v) {
  return typeof v === 'number' && Number.isInteger(v) && v >= 0;
}

function isInt(v) {
  return typeof v === 'number' && Number.isInteger(v);
}

function nonEmptyString(v) {
  return typeof v === 'string' && v.length > 0;
}

function validateInput(raw) {
  const bag = new ValidationBag();
  if (!isPlainObject(raw)) {
    return { ok: false, errors: ['invalid input: expected a JSON object'] };
  }

  const seasons = raw.seasons;
  if (!isInt(seasons) || seasons < 0 || seasons > MAX_SEASONS) {
    bag.add(`seasons must be an integer from 0 to ${MAX_SEASONS}`);
  }

  const nitrogenCap = raw.nitrogenCap;
  if (!isNonNegInt(nitrogenCap)) {
    bag.add('nitrogenCap must be a non-negative integer');
  }

  const cropsRaw = raw.crops;
  if (!Array.isArray(cropsRaw)) {
    bag.add(`crops must be an array of at most ${MAX_CROPS} crops`);
  } else if (cropsRaw.length > MAX_CROPS) {
    bag.add(`crops must contain at most ${MAX_CROPS} crops`);
  }

  const plotsRaw = raw.plots;
  if (!Array.isArray(plotsRaw)) {
    bag.add(`plots must be an array of at most ${MAX_PLOTS} plots`);
  } else if (plotsRaw.length > MAX_PLOTS) {
    bag.add(`plots must contain at most ${MAX_PLOTS} plots`);
  }

  const crops = [];
  if (Array.isArray(cropsRaw)) {
    const seen = new Set();
    cropsRaw.forEach((c, index) => {
      if (!isPlainObject(c)) {
        bag.add(`crops[${index}] must be an object`);
        return;
      }
      if (!nonEmptyString(c.id)) {
        bag.add(`crops[${index}].id must be a non-empty string`);
      } else if (seen.has(c.id)) {
        bag.add(`crop id "${c.id}" is duplicated`);
      } else {
        seen.add(c.id);
      }
      if (c.family !== null && !nonEmptyString(c.family)) {
        bag.add(`crop "${c.id ?? index}" family must be null or a non-empty string`);
      }
      if (!isNonNegInt(c.minNitrogen)) {
        bag.add(`crop "${c.id ?? index}" minNitrogen must be a non-negative integer`);
      }
      if (!isInt(c.nitrogenDelta)) {
        bag.add(`crop "${c.id ?? index}" nitrogenDelta must be an integer`);
      }
      if (!isNonNegInt(c.water)) {
        bag.add(`crop "${c.id ?? index}" water must be a non-negative integer`);
      }
      if (!isNonNegInt(c.yield)) {
        bag.add(`crop "${c.id ?? index}" yield must be a non-negative integer`);
      }
      if (
        nonEmptyString(c.id) &&
        (c.family === null || nonEmptyString(c.family)) &&
        isNonNegInt(c.minNitrogen) &&
        isInt(c.nitrogenDelta) &&
        isNonNegInt(c.water) &&
        isNonNegInt(c.yield)
      ) {
        crops.push({
          id: c.id,
          family: c.family,
          minNitrogen: c.minNitrogen,
          nitrogenDelta: c.nitrogenDelta,
          water: c.water,
          yield: c.yield,
        });
      }
    });
  }

  const plots = [];
  if (Array.isArray(plotsRaw)) {
    const seen = new Set();
    plotsRaw.forEach((p, index) => {
      if (!isPlainObject(p)) {
        bag.add(`plots[${index}] must be an object`);
        return;
      }
      if (!nonEmptyString(p.id)) {
        bag.add(`plots[${index}].id must be a non-empty string`);
      } else if (seen.has(p.id)) {
        bag.add(`plot id "${p.id}" is duplicated`);
      } else {
        seen.add(p.id);
      }
      if (!isNonNegInt(p.nitrogen)) {
        bag.add(`plot "${p.id ?? index}" nitrogen must be a non-negative integer`);
      }
      const history = p.previousFamilies === undefined ? [] : p.previousFamilies;
      let historyOk = Array.isArray(history);
      if (!historyOk) {
        bag.add(`plot "${p.id ?? index}" previousFamilies must be an array`);
      } else {
        history.forEach((f, i) => {
          if (f !== null && typeof f !== 'string') {
            historyOk = false;
            bag.add(
              `plot "${p.id ?? index}" previousFamilies[${i}] must be null or a family string`,
            );
          }
        });
      }
      if (
        nonEmptyString(p.id) &&
        isNonNegInt(p.nitrogen) &&
        historyOk
      ) {
        plots.push({
          id: p.id,
          nitrogen: p.nitrogen,
          previousFamilies: history.slice(),
        });
      }
    });
  }

  let familyRest = {};
  const familyRestRaw = raw.familyRest === undefined ? {} : raw.familyRest;
  if (!isPlainObject(familyRestRaw)) {
    bag.add('familyRest must be an object mapping family names to season counts');
  } else {
    for (const [family, rest] of Object.entries(familyRestRaw)) {
      if (!isNonNegInt(rest)) {
        bag.add(`familyRest["${family}"] must be a non-negative integer`);
      }
    }
    familyRest = { ...familyRestRaw };
  }

  let waterBudget = [];
  const budgetRaw = raw.waterBudget;
  if (!Array.isArray(budgetRaw)) {
    bag.add('waterBudget must be an array with one entry per season');
  } else {
    if (isInt(seasons) && seasons >= 0 && budgetRaw.length !== seasons) {
      bag.add(
        `waterBudget must have ${seasons} entries (one per season), got ${budgetRaw.length}`,
      );
    }
    budgetRaw.forEach((w, i) => {
      if (!isNonNegInt(w)) {
        bag.add(`waterBudget[${i}] must be a non-negative integer`);
      }
    });
    waterBudget = budgetRaw.slice();
  }

  // Fixed selections are an independent constraint. Structural problems
  // (unknown plot/season/crop, conflicting duplicates) make the input invalid;
  // a structurally valid fixed set may still make the plan infeasible.
  const fixed = new Map();
  const fixedRaw = raw.fixed === undefined ? [] : raw.fixed;
  if (!Array.isArray(fixedRaw)) {
    bag.add('fixed must be an array');
  } else {
    const plotIds = new Set(plots.map((p) => p.id));
    const cropIds = new Set(crops.map((c) => c.id));
    fixedRaw.forEach((f, index) => {
      if (!isPlainObject(f)) {
        bag.add(`fixed[${index}] must be an object`);
        return;
      }
      const { plotId, season, cropId } = f;
      if (!nonEmptyString(plotId) || !plotIds.has(plotId)) {
        bag.add(`fixed[${index}].plotId must name an existing plot`);
        return;
      }
      if (!isInt(season) || (isInt(seasons) && (season < 0 || season >= seasons))) {
        bag.add(`fixed[${index}].season must be an integer from 0 to ${(isInt(seasons) ? seasons - 1 : '?')}`);
        return;
      }
      if (!nonEmptyString(cropId) || !cropIds.has(cropId)) {
        bag.add(`fixed[${index}].cropId must name an existing crop`);
        return;
      }
      const key = cellKey(plotId, season);
      if (fixed.has(key) && fixed.get(key) !== cropId) {
        bag.add(
          `fixed conflicts for plot "${plotId}" season ${season}: "${fixed.get(key)}" and "${cropId}"`,
        );
        return;
      }
      fixed.set(key, cropId);
    });
  }

  if (bag.errors.length > 0) {
    return {
      ok: false,
      errors: bag.errors.map((e) => `invalid input: ${e}`),
    };
  }

  // A crops/plots array that failed per-item validation leaves bag errors, so
  // reaching here means the normalised arrays are complete.
  const plotsSorted = plots.slice().sort((a, b) => compareCodePoints(a.id, b.id));
  const cropsSorted = crops.slice().sort((a, b) => compareCodePoints(a.id, b.id));

  return {
    ok: true,
    model: {
      seasons,
      nitrogenCap,
      plots: plotsSorted,
      crops: cropsSorted,
      cropById: new Map(cropsSorted.map((c) => [c.id, c])),
      familyRest,
      waterBudget,
      fixed,
      maxRest: maxFamilyRest(familyRest),
    },
  };
}

function maxFamilyRest(familyRest) {
  let max = 0;
  for (const value of Object.values(familyRest)) {
    if (Number.isInteger(value) && value > max) max = value;
  }
  return max;
}

function cellKey(plotId, season) {
  return `${plotId}\u0000${season}`;
}

// Unicode code point order (not UTF-16 code unit order).
export function compareCodePoints(a, b) {
  const aa = Array.from(a);
  const bb = Array.from(b);
  const n = Math.min(aa.length, bb.length);
  for (let i = 0; i < n; i++) {
    const ca = aa[i].codePointAt(0);
    const cb = bb[i].codePointAt(0);
    if (ca !== cb) return ca - cb;
  }
  return aa.length - bb.length;
}

function compareSequences(a, b) {
  const n = Math.min(a.length, b.length);
  for (let i = 0; i < n; i++) {
    const c = compareCodePoints(a[i], b[i]);
    if (c !== 0) return c;
  }
  return a.length - b.length;
}

// ---------------------------------------------------------------------------
// Rotation rules shared by the optimiser and the diagnostics pass
// ---------------------------------------------------------------------------

function trimHistory(history, maxRest) {
  if (maxRest <= 0) return [];
  return history.slice(Math.max(0, history.length - maxRest));
}

function historyWithCrop(history, family, maxRest) {
  const next = history.concat([family]);
  return trimHistory(next, maxRest);
}

function restBlocked(history, family, familyRest) {
  if (family === null) return false;
  const rest = familyRest[family] ?? 0;
  if (rest <= 0) return false;
  const from = Math.max(0, history.length - rest);
  for (let i = from; i < history.length; i++) {
    if (history[i] === family) return true;
  }
  return false;
}

/** Return null when the crop is legal in this state, otherwise a reason code. */
function hardReason(nitrogenBefore, history, crop, model) {
  if (nitrogenBefore < crop.minNitrogen) {
    return {
      code: 'minNitrogen',
      message: `氮不足：起始 ${nitrogenBefore} < 最低需求 ${crop.minNitrogen}（作物 ${crop.id}）`,
    };
  }
  if (nitrogenBefore + crop.nitrogenDelta < 0) {
    return {
      code: 'negative',
      message: `作物 ${crop.id} 会使氮状态变为 ${nitrogenBefore + crop.nitrogenDelta}（小于 0），不合法`,
    };
  }
  if (restBlocked(history, crop.family, model.familyRest)) {
    const r = model.familyRest[crop.family] ?? 0;
    return {
      code: 'familyRest',
      message: `家族 ${crop.family} 处于 ${r} 季休作期内（作物 ${crop.id}）`,
    };
  }
  return null;
}

function afterNitrogen(nitrogenBefore, crop, cap) {
  return Math.min(cap, nitrogenBefore + crop.nitrogenDelta);
}

function initialHistory(plot, maxRest) {
  return trimHistory(plot.previousFamilies.slice(), maxRest);
}

// ---------------------------------------------------------------------------
// Exact search
// ---------------------------------------------------------------------------

function search(model) {
  const { seasons, nitrogenCap, plots, crops, waterBudget, fixed, maxRest } = model;
  const plotCount = plots.length;
  const nitrogen = plots.map((p) => p.nitrogen);
  const history = plots.map((p) => initialHistory(p, maxRest));
  const waterUsed = new Array(seasons).fill(0);
  const cells = new Array(seasons * plotCount);
  let best = null;

  function evaluate() {
    let totalYield = 0;
    let totalWater = 0;
    const sequence = new Array(cells.length);
    for (let s = 0; s < seasons; s++) {
      for (let p = 0; p < plotCount; p++) {
        const cell = cells[s * plotCount + p];
        const crop = model.cropById.get(cell.cropId);
        totalYield += crop.yield;
        totalWater += crop.water;
        sequence[s * plotCount + p] = cell.cropId;
      }
    }
    if (
      best === null ||
      totalYield > best.totalYield ||
      (totalYield === best.totalYield && totalWater < best.totalWater) ||
      (totalYield === best.totalYield &&
        totalWater === best.totalWater &&
        compareSequences(sequence, best.sequence) < 0)
    ) {
      best = {
        totalYield,
        totalWater,
        sequence,
        plan: cells.map((cell) => ({ ...cell })),
      };
    }
  }

  function place(season, plotIndex) {
    if (season === seasons) {
      evaluate();
      return;
    }
    if (plotIndex === plotCount) {
      place(season + 1, 0);
      return;
    }

    const plot = plots[plotIndex];
    const fixedCropId = fixed.get(cellKey(plot.id, season));
    const candidates = fixedCropId
      ? [model.cropById.get(fixedCropId)]
      : crops;

    for (const crop of candidates) {
      if (crop === undefined) continue; // structurally impossible; validated away
      const before = nitrogen[plotIndex];
      if (hardReason(before, history[plotIndex], crop, model) !== null) continue;
      if (waterUsed[season] + crop.water > waterBudget[season]) continue;

      const previousN = before;
      const previousHistory = history[plotIndex];
      const after = afterNitrogen(before, crop, nitrogenCap);

      nitrogen[plotIndex] = after;
      history[plotIndex] = historyWithCrop(previousHistory, crop.family, maxRest);
      waterUsed[season] += crop.water;
      cells[season * plotCount + plotIndex] = {
        plotId: plot.id,
        season,
        cropId: crop.id,
        nitrogenBefore: before,
        nitrogenAfter: after,
      };

      place(season, plotIndex + 1);

      cells[season * plotCount + plotIndex] = undefined;
      waterUsed[season] -= crop.water;
      history[plotIndex] = previousHistory;
      nitrogen[plotIndex] = previousN;
    }
  }

  place(0, 0);
  return best;
}

// ---------------------------------------------------------------------------
// Infeasibility diagnostics
//
// We walk the exact reachable start-of-season states. The first season at
// which no full season assignment can be completed is the affected season; at
// that frontier we report the concrete blockers (nitrogen floor, negative
// balance, family rest, shared water, or a conflicting fixed crop).
// ---------------------------------------------------------------------------

function diagnoseInfeasible(model) {
  const errors = [];
  const seen = new Set();
  const add = (message) => {
    if (!seen.has(message)) {
      seen.add(message);
      errors.push(message);
    }
  };

  let frontier = [
    {
      n: model.plots.map((p) => p.nitrogen),
      h: model.plots.map((p) => initialHistory(p, model.maxRest)),
    },
  ];

  for (let season = 0; season < model.seasons; season++) {
    const nextStates = new Map();

    for (const state of frontier) {
      const waterMinByPlot = [];
      let emptyPlot = false;

      for (let p = 0; p < model.plots.length; p++) {
        const plot = model.plots[p];
        const fixedCropId = model.fixed.get(cellKey(plot.id, season));
        const hardValid = [];
        let specificFixedReason = false;
        if (fixedCropId) {
          const crop = model.cropById.get(fixedCropId);
          if (crop && hardReason(state.n[p], state.h[p], crop, model) === null) {
            hardValid.push(crop);
          } else if (crop) {
            const reason = hardReason(state.n[p], state.h[p], crop, model);
            specificFixedReason = true;
            add(
              `season ${season} plot ${plot.id}: fixed 作物 ${crop.id} 不可行（${reason.message}）`,
            );
          } else {
            specificFixedReason = true;
            add(`season ${season} plot ${plot.id}: fixed 作物 ${fixedCropId} 不存在`);
          }
        } else {
          for (const crop of model.crops) {
            if (hardReason(state.n[p], state.h[p], crop, model) === null) {
              hardValid.push(crop);
            }
          }
        }

        if (hardValid.length === 0) {
          emptyPlot = true;
          if (!specificFixedReason) explainEmptyPlot(model, state, p, season, add);
        } else {
          let min = Infinity;
          for (const crop of hardValid) {
            if (crop.water < min) min = crop.water;
          }
          waterMinByPlot.push(min);
        }
      }

      if (emptyPlot) {
        continue;
      }

      // Every plot has a legal crop; choosing each plot's least-water crop
      // gives the season minimum. If that already exceeds the shared budget,
      // no combination can fit.
      const minWater = waterMinByPlot.reduce((a, b) => a + b, 0);
      if (minWater > model.waterBudget[season]) {
        const contributions = model.plots
          .map((plot, p) => `${plot.id}=${waterMinByPlot[p]}`)
          .join(', ');
        const fixedNote = model.plots.some((plot) =>
          model.fixed.has(cellKey(plot.id, season)),
        )
          ? '（含 fixed 选择）'
          : '';
        add(
          `season ${season}: 共享水源不足：最少需要 ${minWater}，本季 waterBudget=${model.waterBudget[season]}（各地块最少 ${contributions}）${fixedNote}`,
        );
        continue;
      }

      // The season is feasible for this state; expand every combination so
      // later seasons are checked against every reachable state.
      enumerateCombinations(model, state, season, (nextState, waterSum) => {
        if (waterSum <= model.waterBudget[season]) {
          const key = stateKey(nextState);
          if (!nextStates.has(key)) nextStates.set(key, nextState);
        }
      });
    }

    if (nextStates.size === 0) {
      // Distinguish "blocked this season" from "frontier vanished".
      return finishDiagnosis(errors, season);
    }
    frontier = [...nextStates.values()];
  }

  // Defensive: the exhaustive search should have found a plan if the frontier
  // survives all seasons.
  if (errors.length === 0) {
    errors.push('no legal plan satisfies all constraints');
  }
  return errors;
}

function finishDiagnosis(errors, season) {
  if (errors.length === 0) {
    errors.push(`season ${season}: no legal plan satisfies all constraints`);
  } else {
    errors.push(`season ${season}: 该季没有可完成的合法分配，导致整体无解`);
  }
  return errors;
}

function explainEmptyPlot(model, state, plotIndex, season, add) {
  const plot = model.plots[plotIndex];
  const before = state.n[plotIndex];
  const hist = state.h[plotIndex];

  if (model.crops.length === 0) {
    add(`season ${season} plot ${plot.id}: 作物表为空，没有可选作物`);
    return;
  }

  const reasons = [];
  for (const crop of model.crops) {
    const reason = hardReason(before, hist, crop, model);
    if (reason) reasons.push(reason.message);
  }
  if (reasons.length === 0) {
    add(`season ${season} plot ${plot.id}: 没有合法作物（未知原因）`);
    return;
  }
  // Trim to a few concrete blockers; the requirement asks for honest reasons,
  // not a minimal conflict core.
  const distinct = [...new Set(reasons)].slice(0, 3);
  add(`season ${season} plot ${plot.id}: 没有可选作物：${distinct.join('；')}`);
}

function enumerateCombinations(model, state, season, visit) {
  const plotCount = model.plots.length;
  const nextN = state.n.slice();
  const nextH = state.h.map((h) => h.slice());

  function walk(p, waterSum) {
    if (p === plotCount) {
      visit({ n: nextN.slice(), h: nextH.map((h) => h.slice()) }, waterSum);
      return;
    }
    const plot = model.plots[p];
    const fixedCropId = model.fixed.get(cellKey(plot.id, season));
    const candidates = fixedCropId
      ? [model.cropById.get(fixedCropId)]
      : model.crops;
    for (const crop of candidates) {
      if (!crop) continue;
      if (hardReason(state.n[p], state.h[p], crop, model) !== null) continue;
      // Note: water is a season total, not per-plot, so only prune once all
      // plots are chosen.
      nextN[p] = afterNitrogen(state.n[p], crop, model.nitrogenCap);
      nextH[p] = historyWithCrop(state.h[p], crop.family, model.maxRest);
      walk(p + 1, waterSum + crop.water);
      nextN[p] = state.n[p];
      nextH[p] = state.h[p].slice();
    }
  }

  walk(0, 0);
}

function stateKey(state) {
  // Histories are short and values are small; JSON is adequate here.
  return JSON.stringify(state.n) + '|' + JSON.stringify(state.h);
}
