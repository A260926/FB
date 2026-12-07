'use strict';

/**
 * End-to-end checks for HTTP API session continuity: a joined connection must be able to exchange
 * its session credentials with SESSION_RENEW without leaving/re-joining the pad, while keeping the
 * same author and the same ordering guarantees as the initial session cookie parsing.
 */

const assert = require('assert').strict;
const common = require('../common');
const db = require('../../../node/db/DB');
const sinon = require('sinon');
const padManager = require('../../../node/db/PadManager');
const groupManager = require('../../../node/db/GroupManager');
const authorManager = require('../../../node/db/AuthorManager');
const sessionManager = require('../../../node/db/SessionManager');
const readOnlyManager = require('../../../node/db/ReadOnlyManager');
const padMessageHandler = require('../../../node/handler/PadMessageHandler');
const {padutils} = require('../../../static/js/pad_utils');

const nowSec = () => Math.floor(Date.now() / 1000);
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

describe(__filename, function () {
  this.timeout(60000);
  let agent;
  let groupID;
  let padId;
  let pad;
  let stubs = [];

  before(async function () {
    agent = await common.init();
  });

  beforeEach(async function () {
    ({groupID} = await groupManager.createGroup());
    await authorManager.createAuthor('unused author');
    const padName = common.randomString(8);
    ({padID: padId} = await groupManager.createGroupPad(groupID, padName));
    pad = await padManager.getPad(padId);
    // Reset to the canonical empty pad so the single-character test changesets have a known base.
    await pad.setText('\n');
    stubs = [];
  });

  afterEach(async function () {
    for (const stub of stubs) stub.restore();
    stubs = [];
    if (await padManager.doesPadExist(padId)) {
      const p = await padManager.getPad(padId);
      await p.remove();
    }
  });

  const createAuthor = async (name) => (await authorManager.createAuthor(name)).authorID;
  const createSession = async (authorID, validUntil) => {
    const {sessionID} = await sessionManager.createSession(groupID, authorID, validUntil);
    return sessionID;
  };
  const farFuture = () => nowSec() + 3600;

  // Rewrites the session record so that it is expired at the server's current whole second. The
  // whole-second clock makes real waiting awkward and slow; mutating the record is deterministic.
  const expireSession = async (sessionID, authorID) => {
    await db.set(`session:${sessionID}`, {groupID, authorID, validUntil: nowSec()});
  };

  // The browser keeps the sessionID cookie and sends its value inside CLIENT_READY/SESSION_RENEW;
  // the node.js socket.io client cannot store cookies, so the same value is passed explicitly.
  const connect = async () => await common.connect(null);

  const handshake = async (socket, sessionCookie) => {
    const token = padutils.generateAuthorToken();
    socket.send({
      component: 'pad',
      type: 'CLIENT_READY',
      padId,
      sessionID: sessionCookie,
      token,
    });
    return await common.waitForSocketEvent(socket, 'message');
  };

  const renew = (socket, sessionCookie, requestId) => new Promise((resolve, reject) => {
    const onMsg = (msg) => {
      if (msg.type === 'SESSION_RENEW_RESULT' && msg.requestId === requestId) {
        socket.off('message', onMsg);
        resolve(msg);
      }
    };
    socket.on('message', onMsg);
    socket.send({component: 'pad', type: 'SESSION_RENEW', requestId, sessionID: sessionCookie},
        (err) => {
          if (err != null) {
            socket.off('message', onMsg);
            reject(new Error(err.message));
          }
        });
  });

  // Fire-and-forget variant: the server acknowledgement for a blocked renewal only arrives once
  // the blocking database read is released, so tests that interleave two renewals must not wait on
  // the first acknowledgement.
  const sendRenew = (socket, sessionCookie, requestId) => {
    socket.send({component: 'pad', type: 'SESSION_RENEW', requestId, sessionID: sessionCookie});
  };

  const nextRenewResult = (socket) => new Promise((resolve) => {
    const onMsg = (msg) => {
      if (msg.type === 'SESSION_RENEW_RESULT') {
        socket.off('message', onMsg);
        resolve(msg);
      }
    };
    socket.on('message', onMsg);
  });

  // Submits one typed character and resolves with the new revision. A denied write rejects (the
  // server either sends {accessStatus: 'deny'} or {disconnect: 'rejected'} and errors the ack).
  const edit = (socket, baseRev, text = 'a') => new Promise((resolve, reject) => {
    // The empty pad contains just "\n" (oldLen 1); inserting one character gives delta 1.
    const changeset = `Z:1>1+1$${text}`;
    const onMsg = (msg) => {
      if (msg.accessStatus) {
        socket.off('message', onMsg);
        reject(new Error(`access denied: ${msg.accessStatus}`));
      } else if (msg.disconnect) {
        socket.off('message', onMsg);
        reject(new Error(`connection rejected: ${msg.disconnect}`));
      } else if (msg.type === 'COLLABROOM' && msg.data.type === 'ACCEPT_COMMIT') {
        socket.off('message', onMsg);
        resolve(msg.data.newRev);
      }
    };
    socket.on('message', onMsg);
    common.sendUserChanges(socket, {baseRev, changeset}).catch((err) => {
      socket.off('message', onMsg);
      reject(err);
    });
  });

  describe('ordered candidate selection', function () {
    it('parses quoted, comma-separated cookies with repeated IDs in first-position order',
        async function () {
          const a1 = await createAuthor('a1');
          const s1 = await createSession(a1, farFuture());
          assert.deepEqual(sessionManager.parseSessionCookie(`"${s1},${s1},s.missing"`),
              [s1, 's.missing']);
          assert.deepEqual(sessionManager.parseSessionCookie(''), []);
          assert.deepEqual(sessionManager.parseSessionCookie(null), []);
        });

    it('picks the author by cookie order even when an earlier DB read is slow', async function () {
      const a1 = await createAuthor('first author');
      const a2 = await createAuthor('second author');
      // Cookie order: a slow a1 session, a fast a2 session, another a1 session.
      const slow = await createSession(a1, farFuture());
      const fastOther = await createSession(a2, farFuture());
      const laterSame = await createSession(a1, farFuture());

      const finishOrder = [];
      let releaseSlow;
      const gate = new Promise((resolve) => { releaseSlow = resolve; });
      const realGet = db.get.bind(db);
      stubs.push(sinon.stub(db, 'get').callsFake(async (key) => {
        if (key === `session:${slow}`) {
          const v = await gate.then(() => realGet(key));
          finishOrder.push(slow);
          return v;
        }
        if (key === `session:${fastOther}`) finishOrder.push(fastOther);
        return realGet(key);
      }));

      const socket = await connect();
      const ready = handshake(socket, [slow, fastOther, laterSame].join(','));
      // Give the fast read a chance to finish first.
      await sleep(20);
      releaseSlow();
      try {
        const clientVarsMsg = await ready;
        assert.equal(clientVarsMsg.type, 'CLIENT_VARS');
        // The other author's lookup genuinely finished first...
        assert.equal(finishOrder[0], fastOther);
        // ...but cookie order, not completion order, decides the author.
        assert.equal(clientVarsMsg.data.userId, a1);
      } finally {
        socket.close();
      }
    });

    it('treats validUntil equal to the current second as expired and ignores other groups',
        async function () {
          const a1 = await createAuthor('expiring author');
          const expired = await createSession(a1, nowSec() + 1);
          await expireSession(expired, a1); // validUntil is now exactly the current second.
          const {groupID: otherGroup} = await groupManager.createGroup();
          const foreign = (await sessionManager.createSession(
              otherGroup, a1, farFuture())).sessionID;
          const valid = await createSession(a1, farFuture());
          assert.equal(await sessionManager.findAuthorID(groupID, [expired, foreign].join(',')),
              undefined);
          assert.equal(
              await sessionManager.findAuthorID(groupID, [expired, foreign, valid].join(',')),
              a1);
        });
  });

  describe('same-author session renewal', function () {
    it('renews with a new same-author session and a later edit keeps the original author',
        async function () {
          const a1 = await createAuthor('renewing author');
          const a2 = await createAuthor('renewal stranger');
          const oldSession = await createSession(a1, farFuture());
          const otherAuthorSession = await createSession(a2, farFuture());
          const newSession = await createSession(a1, farFuture());

          const socket = await connect();
          // A second client (different author) listens for room broadcasts.
          const observer = await connect();
          try {
            const {data: clientVars} = await handshake(socket, oldSession);
            assert.equal(clientVars.userId, a1);
            const observerVars = await handshake(observer, otherAuthorSession);
            assert.equal(observerVars.type, 'CLIENT_VARS');

            await expireSession(oldSession, a1);
            // The old session is expired; a write must be refused.
            await assert.rejects(edit(socket, clientVars.collab_client_vars.rev),
                /access denied|connection rejected/);

            const roomMessages = [];
            const collector = (msg) => roomMessages.push(msg);
            observer.on('message', collector);
            // Another author appears first in the renewed cookie; it must be skipped in favor of
            // the same-author session later in the cookie.
            const result = await renew(
                socket, [otherAuthorSession, newSession].join(','), 'req-renew-1');
            observer.off('message', collector);
            assert.equal(result.accessStatus, 'grant');
            assert.equal(result.sessionID, newSession);
            // Renewal must not look like a (re)join: no USER_NEWINFO is broadcast.
            assert.equal(
                roomMessages.filter((m) => m.type === 'COLLABROOM' &&
                  m.data.type === 'USER_NEWINFO').length,
                0);
            // The connection's effective credential is exactly the selected same-author session.
            const serverSession = padMessageHandler.sessioninfos[socket.id];
            assert.equal(serverSession.auth.sessionID, newSession);
            assert.equal(serverSession.author, a1);

            const newRev = await edit(socket, clientVars.collab_client_vars.rev);
            assert.equal(newRev, pad.getHeadRevisionNumber());
            assert.equal(await pad.getRevisionAuthor(newRev), a1);
          } finally {
            socket.close();
            observer.close();
          }
        });

    it('accepts the quoted cookie format on renewal', async function () {
      const a1 = await createAuthor('quoted cookie author');
      const newSession = await createSession(a1, farFuture());
      const socket = await connect();
      try {
        const {data: clientVars} = await handshake(socket, newSession);
        assert.equal(clientVars.userId, a1);
        const result = await renew(socket, `"${newSession}"`, 'req-renew-quoted');
        assert.equal(result.accessStatus, 'grant');
        assert.equal(result.sessionID, newSession);
      } finally {
        socket.close();
      }
    });
  });

  describe('renewal failures and races', function () {
    it('fails when only other-author sessions remain, without changing credentials or author',
        async function () {
          const a1 = await createAuthor('original author');
          const a2 = await createAuthor('only other author');
          const oldSession = await createSession(a1, farFuture());
          const otherAuthorSession = await createSession(a2, farFuture());

          const socket = await connect();
          try {
            const {data: clientVars} = await handshake(socket, oldSession);
            const serverSession = padMessageHandler.sessioninfos[socket.id];
            assert.equal(serverSession.author, a1);
            await expireSession(oldSession, a1);

            const result = await renew(socket, otherAuthorSession, 'req-only-other');
            assert.equal(result.accessStatus, 'deny');
            // Credentials and author are untouched by the failed renewal.
            assert.equal(serverSession.auth.sessionID, oldSession);
            assert.equal(serverSession.author, a1);

            // The expired original session still provides no authorization: writes stay denied.
            await assert.rejects(edit(socket, clientVars.collab_client_vars.rev),
                /access denied|connection rejected/);
          } finally {
            socket.close();
          }
        });

    it('distinguishes a database read failure from a missing/expired session', async function () {
      const a1 = await createAuthor('db error author');
      const goodSession = await createSession(a1, farFuture());
      const brokenID = 's.brokenRead';
      const realGet = db.get.bind(db);
      stubs.push(sinon.stub(db, 'get').callsFake(async (key) => {
        if (key === `session:${brokenID}`) throw new Error('injected database read failure');
        return realGet(key);
      }));

      // Manager level: a missing session and a read error are different candidate statuses.
      const candidates = await sessionManager.getSessionCandidates(groupID,
          [brokenID, 's.doesNotExist', goodSession].join(','));
      assert.equal(candidates[0].status, 'error');
      assert.equal(candidates[1].status, 'missing');
      assert.equal(candidates[2].status, 'valid');
      await assert.rejects(
          sessionManager.findRenewalSessionID(groupID, [brokenID, goodSession].join(','), a1),
          /injected database read failure/);

      const socket = await connect();
      try {
        await handshake(socket, goodSession);
        const serverSession = padMessageHandler.sessioninfos[socket.id];
        const before = serverSession.auth.sessionID;
        const result = await renew(socket, [brokenID, goodSession].join(','), 'req-db-error');
        assert.equal(result.accessStatus, 'deny');
        assert.equal(result.reason, 'error');
        assert.equal(serverSession.auth.sessionID, before);
      } finally {
        socket.close();
      }
    });

    it('a newer renewal supersedes an older one and late results do not change credentials',
        async function () {
          const a1 = await createAuthor('racing author');
          const firstChoice = await createSession(a1, farFuture());
          const secondChoice = await createSession(a1, farFuture());
          const socket = await connect();
          try {
            await handshake(socket, firstChoice);
            const serverSession = padMessageHandler.sessioninfos[socket.id];

            let releaseFirst;
            const gate = new Promise((resolve) => { releaseFirst = resolve; });
            const realGet = db.get.bind(db);
            stubs.push(sinon.stub(db, 'get').callsFake(async (key) => {
              if (key === `session:${firstChoice}`) return gate.then(() => realGet(key));
              return realGet(key);
            }));

            const results = [];
            socket.on('message', (msg) => {
              if (msg.type === 'SESSION_RENEW_RESULT') results.push(msg);
            });

            // R1 starts first and blocks on the slow read; R2 starts immediately afterwards.
            sendRenew(socket, firstChoice, 'req-race-1');
            sendRenew(socket, secondChoice, 'req-race-2');
            const r2 = await nextRenewResult(socket);
            assert.equal(r2.requestId, 'req-race-2');
            assert.equal(r2.accessStatus, 'grant');
            assert.equal(r2.sessionID, secondChoice);

            // Unblock the stale first request; its late result must be dropped.
            releaseFirst();
            await sleep(50);
            assert.equal(results.length, 1);
            assert.equal(results[0].requestId, 'req-race-2');
            assert.equal(serverSession.auth.sessionID, secondChoice);
          } finally {
            socket.close();
          }
        });

    it('a result arriving after disconnect cannot restore editing state', async function () {
      const a1 = await createAuthor('disconnecting author');
      const slowSession = await createSession(a1, farFuture());
      const socket = await connect();
      await handshake(socket, slowSession);
      const socketId = socket.id;
      try {
        let release;
        const gate = new Promise((resolve) => { release = resolve; });
        const realGet = db.get.bind(db);
        stubs.push(sinon.stub(db, 'get').callsFake(async (key) => {
          if (key === `session:${slowSession}`) return gate.then(() => realGet(key));
          return realGet(key);
        }));

        sendRenew(socket, slowSession, 'req-disconnect');
        socket.close();
        release();
        await sleep(50);
        assert.equal(Object.prototype.hasOwnProperty.call(
            padMessageHandler.sessioninfos, socketId), false);
      } finally {
        socket.close();
      }
    });

    it('still supports ordinary token logins on public pads with correct authorship',
        async function () {
          const publicPadId = common.randomString(10);
          const publicPad = await padManager.getPad(publicPadId, '\n');
          await publicPad.setText('\n');
          const res = await agent.get(`/p/${publicPadId}`).expect(200);
          const socket = await common.connect(res);
          try {
            const clientVars = await common.handshake(socket, publicPadId);
            assert.equal(clientVars.type, 'CLIENT_VARS');
            const newRev = await edit(socket, clientVars.data.collab_client_vars.rev);
            assert.equal(await publicPad.getRevisionAuthor(newRev), clientVars.data.userId);
          } finally {
            socket.close();
            await publicPad.remove();
          }
        });

    it('still grants read-only access through a read-only link and refuses writes',
        async function () {
          const publicPadId = common.randomString(10);
          const publicPad = await padManager.getPad(publicPadId, '\n');
          await publicPad.setText('\n');
          const readOnlyId = await readOnlyManager.getReadOnlyId(publicPadId);
          const res = await agent.get(`/p/${readOnlyId}`).expect(200);
          const socket = await common.connect(res);
          try {
            const clientVars = await common.handshake(socket, readOnlyId);
            assert.equal(clientVars.type, 'CLIENT_VARS');
            assert.equal(clientVars.data.readonly, true);
            // A write over the read-only link must keep failing exactly as before this feature.
            await assert.rejects(
                edit(socket, clientVars.data.collab_client_vars.rev),
                /read-only|access denied|connection rejected/);
          } finally {
            socket.close();
            await publicPad.remove();
          }
        });
  });
});
