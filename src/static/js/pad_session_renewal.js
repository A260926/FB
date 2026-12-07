'use strict';

/**
 * Client-side counterpart of the server-side SESSION_RENEW handling.
 *
 * An Etherpad instance embedded in another site can keep several group API sessions in the same
 * comma-separated sessionID cookie, and while the cookie is renewed it may temporarily contain
 * both the old and the new session ID. After the embedding site has updated the cookie it calls
 * pad.renewSession(), which re-reads the cookie and asks the server to swap the connection's
 * credentials without leaving and re-joining the pad.
 *
 * This module deliberately contains no editor logic: it only owns the requestId bookkeeping and
 * the Promise returned to the caller so that it can be exercised in isolation (for example under
 * jsdom). Unacknowledged edits are not exported or replayed here; the collab client keeps owning
 * the changeset queue.
 */

const Cookies = require('./pad_utils').Cookies;

/**
 * Builds the SESSION_RENEW helper for one pad connection.
 *
 * @param {() => object} getSocket Returns the pad's socket.io socket, or nullish if disconnected.
 *   A getter is used because the socket is replaced when the client reconnects.
 * @return {{renewSession: Function, handleMessage: Function, failAll: Function, pending: number}}
 */
exports.createSessionRenewal = (getSocket) => {
  let sequence = 0;
  // requestId -> {requestId, resolve, reject} for requests that have not been settled yet.
  const pending = new Map();
  // The most recently started request; only its reply is allowed to settle successfully.
  let current = null;

  /**
   * Re-reads the sessionID cookie and sends a SESSION_RENEW message over the existing connection.
   *
   * Starting a new renewal supersedes any in-flight renewal: the older Promise is rejected
   * explicitly and a late SESSION_RENEW_RESULT for it is ignored when it finally arrives.
   *
   * @return {Promise<object>} Resolves with the granted SESSION_RENEW_RESULT, rejects otherwise.
   */
  const renewSession = () => new Promise((resolve, reject) => {
    const socket = getSocket();
    if (socket == null) {
      reject(new Error('pad.renewSession(): the pad is not connected'));
      return;
    }
    // Re-read the cookie on every call so a cookie updated by the embedding site is picked up
    // without reloading the page or re-joining the pad.
    const sessionID = Cookies.get('sessionID');
    const requestId = `sessionRenewal-${++sequence}-${Date.now()}`;
    if (current != null) {
      pending.delete(current.requestId);
      current.reject(new Error('pad.renewSession(): superseded by a newer renewal request'));
    }
    current = {requestId, resolve, reject};
    pending.set(requestId, current);
    socket.json.send({component: 'pad', type: 'SESSION_RENEW', requestId, sessionID});
  });

  /**
   * Feeds an incoming server message to the renewal state machine.
   *
   * @param {object} msg The decoded socket.io message.
   * @return {boolean} True if the message was a SESSION_RENEW_RESULT (even a stale one, which is
   *     swallowed), false if it belongs to another message handler.
   */
  const handleMessage = (msg) => {
    if (msg == null || msg.type !== 'SESSION_RENEW_RESULT') return false;
    const entry = pending.get(msg.requestId);
    if (entry == null) {
      // Duplicate reply, or a reply for a request that was superseded/disconnected: no second
      // state transition is allowed.
      return true;
    }
    pending.delete(msg.requestId);
    if (current === entry) current = null;
    if (msg.accessStatus === 'grant') {
      entry.resolve(msg);
    } else {
      entry.reject(new Error(`pad.renewSession(): ${msg.reason || 'denied'}`));
    }
    return true;
  };

  /**
   * Rejects every outstanding renewal. A disconnected socket must not resume editing when a late
   * server reply arrives.
   */
  const failAll = (err) => {
    const error = err || new Error('pad.renewSession(): connection lost');
    for (const entry of pending.values()) entry.reject(error);
    pending.clear();
    current = null;
  };

  return {
    renewSession,
    handleMessage,
    failAll,
    get pending() { return pending.size; },
  };
};
