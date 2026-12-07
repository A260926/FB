// Offline exact inference for small discrete Bayesian networks.
//
// The implementation deliberately avoids materialising the full joint
// distribution of the network.  It turns each CPT (and each piece of
// evidence) into a factor, then performs variable elimination with an
// explicit multiplication/summation trace.  All arithmetic is done on
// log-values so that very large or very small soft likelihoods cannot
// overflow/underflow the tables.  The public tables are exponentiated only
// at the very end.

const PROB_TOL = 1e-12;
const MAX_VARIABLES = 8;
const MAX_VALUES = 3;

function isObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function product(values) {
  let total = 1;
  for (const value of values) total *= value;
  return total;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

function cycleError(variables) {
  const byId = new Map(variables.map((v) => [v.id, v]));
  const state = new Map(); // 0 = unvisited, 1 = on stack, 2 = done
  let cycle = null;

  const visit = (id, stack) => {
    // Unknown parents are reported separately by validation; skip them here
    // so cycle detection never crashes on malformed input.
    if (!byId.has(id)) return false;
    const mark = state.get(id) || 0;
    if (mark === 1) {
      cycle = stack.slice(stack.indexOf(id)).concat(id);
      return true;
    }
    if (mark === 2) return false;
    state.set(id, 1);
    stack.push(id);
    for (const parent of byId.get(id).parents) {
      if (visit(parent, stack)) return true;
    }
    stack.pop();
    state.set(id, 2);
    return false;
  };

  for (const variable of variables) {
    if (visit(variable.id, [])) {
      return `variables: directed graph contains a cycle (${cycle.join(' -> ')})`;
    }
  }
  return null;
}

function validateVariables(input, errors) {
  if (!Array.isArray(input.variables)) {
    errors.push('variables: must be an array');
    return null;
  }
  if (input.variables.length === 0) {
    errors.push('variables: must contain at least one variable');
    return null;
  }
  if (input.variables.length > MAX_VARIABLES) {
    errors.push(`variables: at most ${MAX_VARIABLES} variables are supported`);
  }

  const variables = [];
  const ids = new Set();

  input.variables.forEach((variable, i) => {
    const where = `variables[${i}]`;
    if (!isObject(variable)) {
      errors.push(`${where}: must be an object`);
      return;
    }
    if (typeof variable.id !== 'string' || variable.id.length === 0) {
      errors.push(`${where}.id: must be a non-empty string`);
      return;
    }
    if (ids.has(variable.id)) {
      errors.push(`${where}.id: duplicate variable id "${variable.id}"`);
      return;
    }
    ids.add(variable.id);

    if (!Array.isArray(variable.values) || variable.values.length === 0) {
      errors.push(`${where}.values: must be a non-empty array of strings`);
      return;
    }
    if (variable.values.length > MAX_VALUES) {
      errors.push(`${where}.values: at most ${MAX_VALUES} discrete values are supported`);
    }
    if (variable.values.some((value) => typeof value !== 'string' || value.length === 0)) {
      errors.push(`${where}.values: every value must be a non-empty string`);
      return;
    }
    const valueSet = new Set(variable.values);
    if (valueSet.size !== variable.values.length) {
      errors.push(`${where}.values: values must be unique`);
    }

    if (!Array.isArray(variable.parents)) {
      errors.push(`${where}.parents: must be an array of variable ids`);
      return;
    }
    if (variable.parents.some((parent) => typeof parent !== 'string')) {
      errors.push(`${where}.parents: every parent must be a variable id string`);
      return;
    }
    if (new Set(variable.parents).size !== variable.parents.length) {
      errors.push(`${where}.parents: parent ids must be unique`);
    }
    if (variable.parents.includes(variable.id)) {
      errors.push(`${where}.parents: a variable cannot be its own parent`);
    }
    variables.push(variable);
  });

  // A second pass is needed because parents may be declared after children.
  const knownIds = new Set(variables.map((v) => v.id));
  variables.forEach((variable, i) => {
    const where = `variables[${i}]`;
    for (const parent of variable.parents) {
      if (!knownIds.has(parent)) {
        errors.push(`${where}.parents: unknown variable "${parent}"`);
      }
    }
    if (!Array.isArray(variable.cpt)) {
      errors.push(`${where}.cpt: must be an array of rows`);
      return;
    }
    let parentCombinations = 1;
    const seen = new Set();
    let badParent = false;
    for (const parent of variable.parents) {
      if (!knownIds.has(parent)) {
        badParent = true;
        break;
      }
      if (seen.has(parent)) {
        badParent = true;
        continue;
      }
      seen.add(parent);
      const parentVariable = variables.find((v) => v.id === parent);
      if (parentVariable && Array.isArray(parentVariable.values)) {
        parentCombinations *= parentVariable.values.length;
      }
    }
    if (badParent) return;

    if (variable.cpt.length !== parentCombinations) {
      errors.push(
        `${where}.cpt: expected ${parentCombinations} row(s) for the parent cartesian product, got ${variable.cpt.length}`,
      );
    }
    variable.cpt.forEach((row, rowIndex) => {
      const rowWhere = `${where}.cpt[${rowIndex}]`;
      if (!Array.isArray(row)) {
        errors.push(`${rowWhere}: must be an array of probabilities`);
        return;
      }
      if (row.length !== variable.values.length) {
        errors.push(`${rowWhere}: expected ${variable.values.length} entries, got ${row.length}`);
      }
      let sum = 0;
      let rowValid = true;
      row.forEach((value, valueIndex) => {
        if (typeof value !== 'number' || !Number.isFinite(value)) {
          errors.push(`${rowWhere}[${valueIndex}]: probability must be a finite number`);
          rowValid = false;
          return;
        }
        if (value < 0) {
          errors.push(`${rowWhere}[${valueIndex}]: probability must be non-negative`);
          rowValid = false;
        }
        sum += value;
      });
      if (rowValid && Math.abs(sum - 1) > PROB_TOL) {
        errors.push(`${rowWhere}: probabilities must sum to 1 (got ${sum})`);
      }
    });
  });

  const cycle = cycleError(variables);
  if (cycle) errors.push(cycle);

  return { variables, byId: new Map(variables.map((v) => [v.id, v])) };
}

function validateQuery(input, infos, errors) {
  if (!Array.isArray(input.query)) {
    errors.push('query: must be an array of variable ids');
    return [];
  }
  if (input.query.length === 0) {
    errors.push('query: at least one query variable is required');
  }
  const query = [];
  const seen = new Set();
  input.query.forEach((id, i) => {
    if (typeof id !== 'string') {
      errors.push(`query[${i}]: must be a variable id string`);
      return;
    }
    if (!infos.byId.has(id)) {
      errors.push(`query[${i}]: unknown variable "${id}"`);
      return;
    }
    if (seen.has(id)) {
      errors.push(`query[${i}]: duplicate query variable "${id}"`);
      return;
    }
    seen.add(id);
    query.push(id);
  });
  return query;
}

function validateEvidence(input, infos, errors) {
  const evidence = input.evidence === undefined ? {} : input.evidence;
  if (!isObject(evidence)) {
    errors.push('evidence: must be an object');
    return { hard: {}, soft: {} };
  }
  const hard = evidence.hard === undefined ? {} : evidence.hard;
  const soft = evidence.soft === undefined ? {} : evidence.soft;
  if (!isObject(hard)) {
    errors.push('evidence.hard: must be an object mapping variable ids to values');
  }
  if (!isObject(soft)) {
    errors.push('evidence.soft: must be an object mapping variable ids to weight arrays');
  }
  const hardOut = {};
  const softOut = {};

  if (isObject(hard)) {
    Object.keys(hard).forEach((id) => {
      const variable = infos.byId.get(id);
      if (!variable) {
        errors.push(`evidence.hard: unknown variable "${id}"`);
        return;
      }
      const value = hard[id];
      if (typeof value !== 'string' || !variable.values.includes(value)) {
        errors.push(
          `evidence.hard["${id}"]: value must be one of ${JSON.stringify(variable.values)}`,
        );
        return;
      }
      hardOut[id] = value;
    });
  }

  if (isObject(soft)) {
    Object.keys(soft).forEach((id) => {
      const variable = infos.byId.get(id);
      if (!variable) {
        errors.push(`evidence.soft: unknown variable "${id}"`);
        return;
      }
      const weights = soft[id];
      if (!Array.isArray(weights)) {
        errors.push(`evidence.soft["${id}"]: must be an array of likelihood weights`);
        return;
      }
      if (weights.length !== variable.values.length) {
        errors.push(
          `evidence.soft["${id}"]: expected ${variable.values.length} weights (one per value), got ${weights.length}`,
        );
      }
      let valid = true;
      weights.forEach((weight, index) => {
        if (typeof weight !== 'number' || !Number.isFinite(weight) || weight < 0) {
          errors.push(
            `evidence.soft["${id}"][${index}]: weight must be a finite non-negative number`,
          );
          valid = false;
        }
      });
      if (valid && weights.length === variable.values.length) {
        softOut[id] = weights.slice();
      }
    });
  }

  return { hard: hardOut, soft: softOut };
}

function validateEliminationOrder(input, infos, query, errors) {
  const order = input.eliminationOrder;
  if (!Array.isArray(order)) {
    errors.push('eliminationOrder: must be an array of non-query variable ids');
    return [];
  }
  const expected = infos.variables
    .map((v) => v.id)
    .filter((id) => !query.includes(id));
  const seen = new Set();
  const clean = [];
  order.forEach((id, i) => {
    if (typeof id !== 'string') {
      errors.push(`eliminationOrder[${i}]: must be a variable id string`);
      return;
    }
    if (!infos.byId.has(id)) {
      errors.push(`eliminationOrder[${i}]: unknown variable "${id}"`);
      return;
    }
    if (query.includes(id)) {
      errors.push(`eliminationOrder[${i}]: query variable "${id}" must not be eliminated`);
      return;
    }
    if (seen.has(id)) {
      errors.push(`eliminationOrder[${i}]: variable "${id}" appears more than once`);
      return;
    }
    seen.add(id);
    clean.push(id);
  });
  if (clean.length !== expected.length || expected.some((id) => !seen.has(id))) {
    errors.push(
      `eliminationOrder: must list exactly each non-query variable once (expected ${JSON.stringify(expected)})`,
    );
  }
  return clean;
}

function validateBudget(input, errors) {
  if (input.maxFactorEntries === undefined) return Infinity;
  const limit = input.maxFactorEntries;
  if (!Number.isInteger(limit) || limit < 1) {
    errors.push('maxFactorEntries: must be a positive integer');
    return Infinity;
  }
  return limit;
}

function parseInput(input) {
  const errors = [];
  if (!isObject(input)) {
    return { errors: ['input: must be an object'], infos: null };
  }
  const infos = validateVariables(input, errors);
  if (!infos) {
    return { errors, infos: null };
  }
  const query = validateQuery(input, infos, errors);
  const evidence = validateEvidence(input, infos, errors);
  const eliminationOrder = validateEliminationOrder(input, infos, query, errors);
  const maxFactorEntries = validateBudget(input, errors);
  return { errors, infos, query, evidence, eliminationOrder, maxFactorEntries };
}

// ---------------------------------------------------------------------------
// Factor machinery (log-domain)
// ---------------------------------------------------------------------------

const NEG_INF = -Infinity;

function logSumExp(logs) {
  let max = NEG_INF;
  for (const value of logs) if (value > max) max = value;
  if (max === NEG_INF) return NEG_INF;
  let sum = 0;
  for (const value of logs) {
    if (value === NEG_INF) continue;
    sum += Math.exp(value - max);
  }
  return max + Math.log(sum);
}

function materializeValues(logs) {
  let max = NEG_INF;
  for (const value of logs) if (value > max) max = value;
  if (max === NEG_INF) {
    return { values: logs.map(() => 0), scaleLog: 0 };
  }
  // Keep the displayed numbers representable.  Typical inference (probabilities
  // and modest soft weights) leaves scaleLog at 0, so the trace values are the
  // actual factor values.  The scale is reported when it is not.
  const offset = max > 300 || max < -300 ? max : 0;
  const values = logs.map((value) =>
    value === NEG_INF ? 0 : Math.exp(value - offset),
  );
  return { values, scaleLog: offset };
}

class Inference {
  constructor(infos, maxFactorEntries) {
    this.infos = infos;
    this.maxFactorEntries = maxFactorEntries;
    this.factors = [];
    this.trace = [];
    this.counter = 0;
    this.budgetHit = null;
  }

  domainSize(id) {
    return this.infos.byId.get(id).values.length;
  }

  scopeSize(scope) {
    return product(scope.map((id) => this.domainSize(id)));
  }

  nextId(prefix) {
    this.counter += 1;
    return `${prefix}${this.counter}`;
  }

  addFactor(scope, logs, meta = {}) {
    const factor = {
      id: meta.id || this.nextId('f'),
      scope: scope.slice(),
      logs,
      kind: meta.kind || 'intermediate',
      variable: meta.variable,
    };
    this.factors.push(factor);
    return factor;
  }

  indexOf(factor, assignment) {
    let index = 0;
    for (const id of factor.scope) {
      index = index * this.domainSize(id) + assignment[id];
    }
    return index;
  }

  assignmentAt(scope, index) {
    const assignment = {};
    for (let i = scope.length - 1; i >= 0; i -= 1) {
      const size = this.domainSize(scope[i]);
      assignment[scope[i]] = index % size;
      index = Math.floor(index / size);
    }
    return assignment;
  }

  logAt(factor, assignment) {
    return factor.logs[this.indexOf(factor, assignment)];
  }

  budgetExceeded(entries, scope) {
    if (entries > this.maxFactorEntries) {
      this.budgetHit = {
        entries,
        limit: this.maxFactorEntries,
        scope: scope.slice(),
      };
      return true;
    }
    return false;
  }

  record(op, inputFactors, scope, logs, extra = {}) {
    const { values, scaleLog } = materializeValues(logs);
    const inputs = inputFactors.map((factor) => factor.id);
    this.trace.push({
      step: this.trace.length + 1,
      op,
      inputs,
      inputScopes: inputFactors.map((factor) => factor.scope.slice()),
      inputFactors: inputFactors.map((factor) => {
        const materialized = materializeValues(factor.logs);
        return {
          id: factor.id,
          kind: factor.kind,
          variable: factor.variable,
          scope: factor.scope.slice(),
          entries: factor.logs.length,
          values: materialized.values,
          scaleLog: materialized.scaleLog,
        };
      }),
      scope: scope.slice(),
      entries: logs.length,
      values,
      scaleLog,
      ...extra,
    });
  }

  multiplyPair(left, right, extra = {}) {
    const union = left.scope.slice();
    for (const id of right.scope) if (!union.includes(id)) union.push(id);
    const entries = this.scopeSize(union);
    if (this.budgetExceeded(entries, union)) return null;
    const logs = new Array(entries);
    for (let index = 0; index < entries; index += 1) {
      const assignment = this.assignmentAt(union, index);
      logs[index] = this.logAt(left, assignment) + this.logAt(right, assignment);
    }
    const factor = this.addFactor(union, logs, { kind: 'product' });
    this.record('multiply', [left, right], union, logs, {
      outputId: factor.id,
      ...extra,
    });
    return factor;
  }

  sumOut(factor, variable) {
    const scope = factor.scope.filter((id) => id !== variable);
    const entries = this.scopeSize(scope);
    if (this.budgetExceeded(entries, scope)) return null;
    const valueSize = this.domainSize(variable);
    const logs = new Array(entries);
    for (let index = 0; index < entries; index += 1) {
      const assignment = this.assignmentAt(scope, index);
      const values = new Array(valueSize);
      for (let value = 0; value < valueSize; value += 1) {
        assignment[variable] = value;
        values[value] = this.logAt(factor, assignment);
      }
      logs[index] = logSumExp(values);
    }
    const out = this.addFactor(scope, logs, { kind: 'sum' });
    this.record('sum', [factor], scope, logs, {
      outputId: out.id,
      variable,
    });
    return out;
  }
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

// The public result always exposes exactly the six contract keys.  Extra
// diagnostic detail (e.g. a human readable reason) is attached as
// non-enumerable properties so `Object.keys(result)` stays stable while the
// UI/HTTP layer can still surface it.
function makeResult(status, fields, extras = {}) {
  const result = {
    status,
    joint: fields.joint ?? null,
    marginals: fields.marginals ?? null,
    evidenceMass: fields.evidenceMass === undefined ? null : fields.evidenceMass,
    trace: fields.trace || [],
    errors: fields.errors || [],
  };
  for (const [key, value] of Object.entries(extras)) {
    if (value === undefined) continue;
    Object.defineProperty(result, key, { value, enumerable: false, writable: false });
  }
  return result;
}

function budgetReason(hit, limit) {
  return `a new factor over [${hit.scope.join(', ')}] would need ${hit.entries} entries, exceeding maxFactorEntries=${limit}`;
}

/**
 * Run exact variable elimination for a discrete Bayesian network.
 *
 * @returns {{
 *   status: 'ok'|'budget'|'inconsistent'|'invalid',
 *   joint: number[]|null,
 *   marginals: Record<string, number[]>|null,
 *   evidenceMass: number|null,
 *   trace: Array<object>,
 *   errors: string[]
 * }}
 */
export function inferNetwork(input) {
  const parsed = parseInput(input);
  if (parsed.errors.length > 0 || !parsed.infos) {
    return makeResult('invalid', { errors: parsed.errors });
  }
  const { infos, query, evidence, eliminationOrder, maxFactorEntries } = parsed;

  const engine = new Inference(infos, maxFactorEntries);

  // 1. CPT factors.  Scope order is parents followed by the variable, which
  //    matches the required cartesian-product row order exactly.
  for (const variable of infos.variables) {
    const scope = variable.parents.concat(variable.id);
    const logs = variable.cpt.flatMap((row) =>
      row.map((probability) => (probability > 0 ? Math.log(probability) : NEG_INF)),
    );
    engine.addFactor(scope, logs, {
      id: `cpt:${variable.id}`,
      kind: 'cpt',
      variable: variable.id,
    });
  }

  // 2. Evidence factors.  A hard observation fixes the variable; a soft
  //    likelihood is multiplied in without being renormalised.  When both
  //    exist the hard value is kept and only that value's weight is used.
  const evidenceIds = Object.keys(evidence.hard)
    .concat(Object.keys(evidence.soft).filter((id) => !(id in evidence.hard)))
    .sort();
  for (const id of evidenceIds) {
    const variable = infos.byId.get(id);
    const hard = id in evidence.hard ? evidence.hard[id] : undefined;
    const soft = evidence.soft[id];
    const weights = variable.values.map((value, index) => {
      if (hard !== undefined) return value === hard ? (soft ? soft[index] : 1) : 0;
      return soft ? soft[index] : 0;
    });
    const logs = weights.map((weight) =>
      weight > 0 ? Math.log(weight) : NEG_INF,
    );
    engine.addFactor([id], logs, {
      id: `evidence:${id}`,
      kind: 'evidence',
      variable: id,
    });
  }

  // 3. Variable elimination.  Active factors are consumed/replaced; factor
  //    objects remain in engine.factors so trace input ids stay resolvable.
  let active = engine.factors.slice();

  const consume = (list) => {
    for (const factor of list) {
      const index = active.indexOf(factor);
      if (index >= 0) active.splice(index, 1);
    }
  };

  for (const variable of eliminationOrder) {
    const relevant = active.filter((factor) => factor.scope.includes(variable));
    if (relevant.length === 0) continue; // unreachable for validated inputs
    consume(relevant);

    let accumulated = relevant[0];
    for (let i = 1; i < relevant.length; i += 1) {
      const productFactor = engine.multiplyPair(accumulated, relevant[i]);
      if (!productFactor) break;
      accumulated = productFactor;
    }
    if (engine.budgetHit) break;

    const summed = engine.sumOut(accumulated, variable);
    if (!summed) break;
    active.push(summed);
  }
  if (engine.budgetHit) {
    return makeResult(
      'budget',
      { trace: engine.trace },
      { reason: budgetReason(engine.budgetHit, engine.maxFactorEntries) },
    );
  }

  // 4. Merge the remaining factors (all of whose scopes are query subsets).
  active.sort((a, b) => a.scope.length - b.scope.length);
  while (active.length > 1) {
    const left = active.shift();
    const right = active.shift();
    const productFactor = engine.multiplyPair(left, right, { final: true });
    if (!productFactor) {
      return makeResult(
        'budget',
        { trace: engine.trace },
        { reason: budgetReason(engine.budgetHit, engine.maxFactorEntries) },
      );
    }
    active.push(productFactor);
  }
  const finalFactor = active[0];

  // 5. Reorder the final table to the caller's query order (last query
  //    variable changes fastest).
  let jointLogs;
  if (finalFactor.scope.length === query.length && finalFactor.scope.every((id, i) => id === query[i])) {
    jointLogs = finalFactor.logs;
  } else {
    const entries = engine.scopeSize(query);
    if (engine.budgetExceeded(entries, query)) {
      return makeResult(
        'budget',
        { trace: engine.trace },
        {
          reason: `the joint table over [${query.join(', ')}] would need ${entries} entries, exceeding maxFactorEntries=${engine.maxFactorEntries}`,
        },
      );
    }
    jointLogs = new Array(entries);
    for (let index = 0; index < entries; index += 1) {
      const assignment = engine.assignmentAt(query, index);
      jointLogs[index] = engine.logAt(finalFactor, assignment);
    }
  }

  // 6. Evidence mass and normalisation.  Summing over the eliminated
  //    variables preserves the total mass, so this is the original joint
  //    distribution multiplied by every evidence weight.
  const logMass = logSumExp(jointLogs);
  if (logMass === NEG_INF) {
    return makeResult(
      'inconsistent',
      { evidenceMass: 0, trace: engine.trace },
      { reason: 'the evidence has zero probability under the model' },
    );
  }

  const joint = jointLogs.map((log) => Math.exp(log - logMass));
  const marginals = {};
  for (const id of query) {
    const size = engine.domainSize(id);
    marginals[id] = new Array(size).fill(0);
  }
  for (let index = 0; index < joint.length; index += 1) {
    const assignment = engine.assignmentAt(query, index);
    for (const id of query) {
      marginals[id][assignment[id]] += joint[index];
    }
  }

  const evidenceMass = Math.min(Math.exp(logMass), Number.MAX_VALUE);

  return makeResult('ok', { joint, marginals, evidenceMass, trace: engine.trace }, { logEvidenceMass: logMass });
}

// Exposed for the HTTP layer: a model can be saved only when its variable
// definitions are well formed.  Query/evidence/order are checked by
// inferNetwork when a query is actually run.
export function validateNetwork(input) {
  const errors = [];
  if (!isObject(input)) return ['network: must be an object'];
  validateVariables(input, errors);
  return errors;
}

export { PROB_TOL, MAX_VARIABLES, MAX_VALUES };
