'use strict';
/**
 * The Session Manager provides functions to manage session in the database,
 * it only provides session management for sessions created by the API
 */

/*
 * 2011 Peter 'Pita' Martischka (Primary Technology Ltd)
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS-IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

const CustomError = require('../utils/customError');
const randomString = require('../utils/randomstring');
const db = require('./DB');
const groupManager = require('./GroupManager');
const authorManager = require('./AuthorManager');

/**
 * Parses the sessionID cookie into an ordered list of unique session IDs.
 *
 * The accepted cookie format is unchanged: the value may be wrapped in double quotes (see the
 * note below) and the session IDs are separated by commas. Duplicate IDs are kept only once, at
 * the position of their first occurrence, so the order of the candidates is deterministic.
 *
 * Sometimes, RFC 6265-compliant web servers may send back a cookie whose value is enclosed in
 * double quotes, such as:
 *
 *   Set-Cookie: sessionCookie="s.37cf5299fbf981e14121fba3a588c02b,
 *   s.2b21517bf50729d8130ab85736a11346"; Version=1; Path=/; Domain=localhost; Discard
 *
 * The double quotes at the start and the end of the header value are just delimiters, so they
 * are stripped here rather than treated as part of a session ID. Fixes #3819.
 *
 * @param {String} sessionCookie The raw sessionID cookie value.
 * @return {String[]} The session IDs in cookie order, without duplicates.
 */
exports.parseSessionCookie = (sessionCookie) => {
  if (!sessionCookie) return [];
  const seen = new Set();
  const sessionIDs = [];
  for (const id of sessionCookie.replace(/^"|"$/g, '').split(',')) {
    // A malformed cookie may contain empty entries; ignore them. Repeated IDs are only considered
    // at the position where they first appear.
    if (id === '' || seen.has(id)) continue;
    seen.add(id);
    sessionIDs.push(id);
  }
  return sessionIDs;
};

/**
 * Looks up every session ID found in the cookie in parallel and returns the lookup results in the
 * same order as the IDs appear in the cookie -- never in the order in which the database requests
 * happen to finish.
 *
 * Each returned entry describes one candidate:
 *   - {sessionID, status: 'valid', info}: The session exists, is bound to `groupID`, and has not
 *     expired.
 *   - {sessionID, status: 'invalid', info}: The session exists but is expired or bound to another
 *     group.
 *   - {sessionID, status: 'missing'}: No session with that ID exists.
 *   - {sessionID, status: 'error', error}: The database read failed. A missing session and a read
 *     failure are intentionally different statuses so callers can fail instead of treating the
 *     candidate as merely expired.
 *
 * Expiry is judged against the server's current whole second: a session whose `validUntil` equals
 * the current second has already expired.
 *
 * @param {String} groupID The group the sessions must be bound to.
 * @param {String} sessionCookie The raw sessionID cookie value.
 * @return {Promise<Array>} Candidates ordered like the IDs in the cookie.
 */
exports.getSessionCandidates = async (groupID, sessionCookie) => {
  const sessionIDs = exports.parseSessionCookie(sessionCookie);
  const now = Math.floor(Date.now() / 1000);
  return await Promise.all(sessionIDs.map(async (sessionID) => {
    try {
      const info = await exports.getSessionInfo(sessionID);
      const valid = info.groupID === groupID && now < info.validUntil;
      return {sessionID, status: valid ? 'valid' : 'invalid', info};
    } catch (err) {
      if (err.message === 'sessionID does not exist') {
        console.debug(`SessionManager: no session exists with ID ${sessionID}`);
        return {sessionID, status: 'missing'};
      }
      return {sessionID, status: 'error', error: err};
    }
  }));
};

/**
 * Finds the first valid session candidate bound to the given group.
 *
 * A failed database read is not treated like an expired session: if any candidate lookup failed,
 * the error for the first such candidate (in cookie order) is thrown so the caller can report an
 * explicit failure instead of silently skipping it.
 *
 * @param {Array} candidates Output of getSessionCandidates().
 * @return {Object|null} The first valid candidate, or null if there is none.
 */
const firstValidCandidate = (candidates) => {
  for (const candidate of candidates) {
    if (candidate.status === 'error') throw candidate.error;
  }
  for (const candidate of candidates) {
    if (candidate.status === 'valid') return candidate;
  }
  return null;
};

/**
 * Finds the author ID for a session with matching ID and group.
 *
 * @param groupID identifies the group the session is bound to.
 * @param sessionCookie contains a comma-separated list of IDs identifying the sessions to search.
 * @return If there is a session that is not expired, has an ID matching one of the session IDs in
 *     sessionCookie, and is bound to a group with the given ID, then this returns the author ID
 *     bound to the session. Otherwise, returns undefined.
 */
exports.findAuthorID = async (groupID, sessionCookie) => {
  if (!sessionCookie) return undefined;
  const candidates = await exports.getSessionCandidates(groupID, sessionCookie);
  const candidate = firstValidCandidate(candidates);
  return candidate == null ? undefined : candidate.info.authorID;
};

/**
 * Finds a still-valid session for an already joined connection.
 *
 * Unlike findAuthorID(), which is used when first joining a pad and may pick any author, this only
 * accepts sessions bound to the connection's existing author. Candidates belonging to another
 * author are skipped, so renewing credentials can never reattribute the user's existing changes
 * to somebody else. The first still-valid same-author candidate in cookie order wins. A database
 * read failure on any candidate makes the whole renewal fail rather than being skipped.
 *
 * @param {String} groupID The group the pad belongs to.
 * @param {String} sessionCookie The renewed, raw sessionID cookie value.
 * @param {String} authorID The connection's existing author ID.
 * @return {Promise<String|undefined>} The selected session ID, or undefined if none is valid.
 */
exports.findRenewalSessionID = async (groupID, sessionCookie, authorID) => {
  const candidates = await exports.getSessionCandidates(groupID, sessionCookie);
  for (const candidate of candidates) {
    if (candidate.status === 'error') throw candidate.error;
  }
  for (const candidate of candidates) {
    if (candidate.status === 'valid' && candidate.info.authorID === authorID) {
      return candidate.sessionID;
    }
  }
  return undefined;
};

/**
 * Checks if a session exists
 * @param {String} sessionID The id of the session
 * @return {Promise<boolean>} Resolves to true if the session exists
 */
exports.doesSessionExist = async (sessionID) => {
  // check if the database entry of this session exists
  const session = await db.get(`session:${sessionID}`);
  return (session != null);
};

/**
 * Creates a new session between an author and a group
 * @param {String} groupID The id of the group
 * @param {String} authorID The id of the author
 * @param {Number} validUntil The unix timestamp when the session should expire
 * @return {Promise<{sessionID: string}>} the id of the new session
 */
exports.createSession = async (groupID, authorID, validUntil) => {
  // check if the group exists
  const groupExists = await groupManager.doesGroupExist(groupID);
  if (!groupExists) {
    throw new CustomError('groupID does not exist', 'apierror');
  }

  // check if the author exists
  const authorExists = await authorManager.doesAuthorExist(authorID);
  if (!authorExists) {
    throw new CustomError('authorID does not exist', 'apierror');
  }

  // try to parse validUntil if it's not a number
  if (typeof validUntil !== 'number') {
    validUntil = parseInt(validUntil);
  }

  // check it's a valid number
  if (isNaN(validUntil)) {
    throw new CustomError('validUntil is not a number', 'apierror');
  }

  // ensure this is not a negative number
  if (validUntil < 0) {
    throw new CustomError('validUntil is a negative number', 'apierror');
  }

  // ensure this is not a float value
  if (!isInt(validUntil)) {
    throw new CustomError('validUntil is a float value', 'apierror');
  }

  // check if validUntil is in the future
  if (validUntil < Math.floor(Date.now() / 1000)) {
    throw new CustomError('validUntil is in the past', 'apierror');
  }

  // generate sessionID
  const sessionID = `s.${randomString(16)}`;

  // set the session into the database
  await db.set(`session:${sessionID}`, {groupID, authorID, validUntil});

  // Add the session ID to the group2sessions and author2sessions records after creating the session
  // so that the state is consistent.
  await Promise.all([
    // UeberDB's setSub() method atomically reads the record, updates the appropriate (sub)object
    // property, and writes the result.
    db.setSub(`group2sessions:${groupID}`, ['sessionIDs', sessionID], 1),
    db.setSub(`author2sessions:${authorID}`, ['sessionIDs', sessionID], 1),
  ]);

  return {sessionID};
};

/**
 * Returns the sessioninfos for a session
 * @param {String} sessionID The id of the session
 * @return {Promise<Object>} the sessioninfos
 */
exports.getSessionInfo = async (sessionID) => {
  // check if the database entry of this session exists
  const session = await db.get(`session:${sessionID}`);

  if (session == null) {
    // session does not exist
    throw new CustomError('sessionID does not exist', 'apierror');
  }

  // everything is fine, return the sessioninfos
  return session;
};

/**
 * Deletes a session
 * @param {String} sessionID The id of the session
 * @return {Promise<void>} Resolves when the session is deleted
 */
exports.deleteSession = async (sessionID) => {
  // ensure that the session exists
  const session = await db.get(`session:${sessionID}`);
  if (session == null) {
    throw new CustomError('sessionID does not exist', 'apierror');
  }

  // everything is fine, use the sessioninfos
  const groupID = session.groupID;
  const authorID = session.authorID;

  await Promise.all([
    // UeberDB's setSub() method atomically reads the record, updates the appropriate (sub)object
    // property, and writes the result. Setting a property to `undefined` deletes that property
    // (JSON.stringify() ignores such properties).
    db.setSub(`group2sessions:${groupID}`, ['sessionIDs', sessionID], undefined),
    db.setSub(`author2sessions:${authorID}`, ['sessionIDs', sessionID], undefined),
  ]);

  // Delete the session record after updating group2sessions and author2sessions so that the state
  // is consistent.
  await db.remove(`session:${sessionID}`);
};

/**
 * Returns an array of all sessions of a group
 * @param {String} groupID The id of the group
 * @return {Promise<Object>} The sessioninfos of all sessions of this group
 */
exports.listSessionsOfGroup = async (groupID) => {
  // check that the group exists
  const exists = await groupManager.doesGroupExist(groupID);
  if (!exists) {
    throw new CustomError('groupID does not exist', 'apierror');
  }

  const sessions = await listSessionsWithDBKey(`group2sessions:${groupID}`);
  return sessions;
};

/**
 * Returns an array of all sessions of an author
 * @param {String} authorID The id of the author
 * @return {Promise<Object>} The sessioninfos of all sessions of this author
 */
exports.listSessionsOfAuthor = async (authorID) => {
  // check that the author exists
  const exists = await authorManager.doesAuthorExist(authorID);
  if (!exists) {
    throw new CustomError('authorID does not exist', 'apierror');
  }

  return await listSessionsWithDBKey(`author2sessions:${authorID}`);
};

// this function is basically the code listSessionsOfAuthor and listSessionsOfGroup has in common
// required to return null rather than an empty object if there are none
/**
 * Returns an array of all sessions of a group
 * @param {String} dbkey The db key to use to get the sessions
 * @return {Promise<*>}
 */
const listSessionsWithDBKey = async (dbkey) => {
  // get the group2sessions entry
  const sessionObject = await db.get(dbkey);
  const sessions = sessionObject ? sessionObject.sessionIDs : null;

  // iterate through the sessions and get the sessioninfos
  for (const sessionID of Object.keys(sessions || {})) {
    try {
      sessions[sessionID] = await exports.getSessionInfo(sessionID);
    } catch (err) {
      if (err.name === 'apierror') {
        console.warn(`Found bad session ${sessionID} in ${dbkey}`);
        sessions[sessionID] = null;
      } else {
        throw err;
      }
    }
  }

  return sessions;
};

/**
 * checks if a number is an int
 * @param {number|string} value
 * @return {boolean} If the value is an integer
 */
const isInt = (value) => (parseFloat(value) === parseInt(value)) && !isNaN(value);
