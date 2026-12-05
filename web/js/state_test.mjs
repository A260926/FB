import assert from 'node:assert/strict';
import {
  emptyScenario, addCheckpoint, removeCheckpoint, addEdge, removeEdge,
  setDirections, addForbiddenPair, removeForbiddenPair, setTeams, upsertLock,
  clearLock, findLock, addLeg, removeLeg, LIMITS,
} from './state.js';

const c = emptyScenario();
assert.equal(c.course.teams, 2);
assert.equal(c.course.legs.length, 2);
assert.equal(c.course.edges.length, 4);
assert.ok(c.course.edges.every((e) => e.directions.length === 1));

const cp = addCheckpoint(c.course, 500, 400);
assert.match(cp, /^C\d+$/);
assert.ok(c.course.checkpoints.some((x) => x.id === cp));

const edge = addEdge(c.course, 'S', 'A');
assert.ok(edge);

setTeams(c.course, 9);
assert.equal(c.course.teams, LIMITS.teams);

for (let i = 0; i < 3; i++) addLeg(c.course);
assert.equal(c.course.legs.length, LIMITS.legs);
addLeg(c.course);
assert.equal(c.course.legs.length, LIMITS.legs);
removeLeg(c.course);
assert.equal(c.course.legs.length, 3);

assert.ok(addForbiddenPair(c.course, 'E1', 'E2'));
assert.equal(addForbiddenPair(c.course, 'E1', 'E2'), false);
assert.equal(addForbiddenPair(c.course, 'E1', 'E1'), false);

const locks = upsertLock([], { team: 1, leg: 1, routeId: 'L1:E1f>E2f' });
assert.equal(locks.length, 1);
const locks2 = upsertLock(locks, { team: 1, leg: 1, routeId: 'L1:E1f' });
assert.equal(locks2.length, 1);
assert.equal(findLock(locks2, 1, 1).routeId, 'L1:E1f');
assert.equal(clearLock(locks2, 1, 1).length, 0);

setDirections(c.course, 'E1', 'both');
assert.deepEqual(c.course.edges.find((e) => e.id === 'E1').directions, ['forward', 'reverse']);
setDirections(c.course, 'E1', 'none');
assert.deepEqual(c.course.edges.find((e) => e.id === 'E1').directions, []);
removeEdge(c.course, 'E1');
assert.ok(!c.course.edges.some((e) => e.id === 'E1'));
assert.ok(!(c.course.forbiddenPairs || []).some((p) => p.before === 'E1'));

removeCheckpoint(c.course, cp);
assert.ok(!c.course.checkpoints.some((x) => x.id === cp));
assert.ok(!c.course.edges.some((e) => e.from === cp || e.to === cp));

console.log('STATE_TESTS_OK');
