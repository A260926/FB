'use strict';


/**
 * Reconciliation of radio-group warnings after the page has rewritten
 * the DOM (options reordered, removed, renamed, moved to another form,
 * groups split or merged, ...).
 *
 * Hyperform used to park a radio group's warning node and its ARIA
 * references on the first member present at report time. When that
 * anchor disappears or the membership changes, the warning could be
 * orphaned and ARIA tokens could point at a stale id.
 *
 * Every Wrapper owns a RadioState (keyed by the wrapper itself). The
 * state remembers the last reconciled group topology, so "already
 * presented" status can be inherited across structural changes by
 * member overlap:
 *
 *   - a split lets every current part that still contains old members
 *     inherit the presented state;
 *   - a merge inherits it as soon as one of the merged parts was
 *     presented;
 *   - a brand-new group without a lineage never shows an error early.
 *
 * ARIA wiring is token based: the warning's generated id is added as a
 * token to `aria-describedby` and `aria-errormessage`. Only the ids
 * owned by this wrapper are ever removed, so business tokens, tokens
 * appended by the page and references owned by another wrapper survive.
 */

import Renderer, { warningCache } from './renderer';
import { get_wrapper } from './wrapper';
import generate_id from '../tools/generate_id';
import is_validation_candidate from '../tools/is_validation_candidate';
import { message_store } from './message_store';


const states = new WeakMap();
const form_keys = new WeakMap();
/* raw message last rendered into a warning node (the message as handed
 * to Renderer.setMessage, before any custom renderer transformation) */
const warning_messages = new WeakMap();
let form_key_counter = 0;

const ARIA_DESCRIBEDBY = 'aria-describedby';
const ARIA_ERRORMESSAGE = 'aria-errormessage';


function form_key(form) {
  if (! form) {
    return '#no-form';
  }
  let key = form_keys.get(form);
  if (! key) {
    key = 'hf-form-' + (form_key_counter++);
    form_keys.set(form, key);
  }
  return key;
}


/**
 * the per-wrapper bookkeeping for radio groups
 */
export function radio_state(wrapper) {
  let state = states.get(wrapper);
  if (! state) {
    state = {
      destroyed: false,
      /* one record per group of the last reconciled topology */
      records: [],
      /* every element this wrapper has ever attached one of its
       * warning ids to (needed to clean tokens from members that
       * left the group or were removed from the document) */
      touched: new Set(),
      /* every radio warning node this wrapper created */
      warnings: new Set(),
      /* every warning id this wrapper created */
      owned_ids: new Set(),
      /* last anchor element a warning node was attached to */
      warning_anchors: new Map(),
    };
    states.set(wrapper, state);
  }
  return state;
}


/* used by the report path when no wrapper can be resolved; refresh()
 * is only ever called on a real wrapper */
const orphan_state = {
  destroyed: false,
  records: [],
  touched: new Set(),
  warnings: new Set(),
  owned_ids: new Set(),
  warning_anchors: new Map(),
};


/* ------------------------------------------------------------------ */
/* ARIA token helpers                                                  */
/* ------------------------------------------------------------------ */

function aria_tokens(element, attribute) {
  const raw = element.getAttribute && element.getAttribute(attribute);
  if (raw == null) {
    return [];
  }
  return raw.split(/\s+/).filter(Boolean);
}


function add_aria_token(element, attribute, token) {
  if (! element || ! element.getAttribute) {
    return;
  }
  const tokens = aria_tokens(element, attribute);
  if (tokens.indexOf(token) !== -1) {
    return;
  }
  tokens.push(token);
  element.setAttribute(attribute, tokens.join(' '));
}


function remove_aria_token(element, attribute, token) {
  if (! element || ! element.getAttribute) {
    return;
  }
  const tokens = aria_tokens(element, attribute);
  const next = tokens.filter(t => t !== token);
  if (next.length === tokens.length) {
    return;
  }
  if (next.length === 0) {
    /* an empty token list means the attribute was solely ours */
    element.removeAttribute(attribute);
  } else {
    element.setAttribute(attribute, next.join(' '));
  }
}


function remove_id_tokens_everywhere(state, warning_id) {
  for (const element of state.touched) {
    remove_aria_token(element, ARIA_DESCRIBEDBY, warning_id);
    remove_aria_token(element, ARIA_ERRORMESSAGE, warning_id);
  }
}


function add_group_aria(state, warning_id, members) {
  for (const element of members) {
    state.touched.add(element);
    add_aria_token(element, ARIA_DESCRIBEDBY, warning_id);
    add_aria_token(element, ARIA_ERRORMESSAGE, warning_id);
  }
}


/* ------------------------------------------------------------------ */
/* group discovery                                                     */
/* ------------------------------------------------------------------ */

function is_radio(element) {
  return !! element && element.nodeType === 1 && element.type === 'radio';
}


/**
 * collect the current radio groups inside the wrapper's managed scope.
 *
 * Group membership is the current form owner plus the current name.
 * The form owner honors the `form` content attribute, so radios placed
 * outside their <form> but associated via form="..." are included.
 * Members are returned in document order (querySelectorAll order),
 * which matches the order of `form.elements`.
 */
export function collect_radio_groups(wrapper) {
  const root = wrapper && wrapper.form;
  let radios = [];

  if (root === window || (root && root.nodeType === 9)) {
    radios = Array.prototype.slice.call(document.querySelectorAll('input'))
      .filter(is_radio);
  } else if (root instanceof window.HTMLFormElement) {
    radios = Array.prototype.slice.call(document.querySelectorAll('input'))
      .filter(element => is_radio(element) && element.form === root);
  } else if (root && typeof root.querySelectorAll === 'function') {
    radios = Array.prototype.slice.call(root.querySelectorAll('input'))
      .filter(is_radio);
  }

  const by_key = new Map();
  for (const element of radios) {
    const key = form_key(element.form) + '\u0000' + (element.name || '');
    let group = by_key.get(key);
    if (! group) {
      group = {
        key,
        form: element.form || null,
        name: element.name || '',
        members: [],
      };
      by_key.set(key, group);
    }
    group.members.push(element);
  }

  const groups = Array.from(by_key.values());
  for (const group of groups) {
    /* the prompt anchors next to the first member that can actually
     * participate in constraint validation; disabled members and
     * members barred by a disabled fieldset are skipped */
    group.anchor = group.members.find(member => is_validation_candidate(member)) || null;
    /* message_store keys radio messages on the raw first group member,
     * exactly like tools/get_radiogroup.js does */
    group.message_key = group.members[0];
  }
  return groups;
}


/**
 * Radio groups only fail constraint validation through the required
 * attribute: at least one required member and no checked member. This
 * mirrors validators/required.js and the renderer's radio assumption.
 */
function group_is_still_missing(group) {
  if (! group.members.some(member => member.hasAttribute('required'))) {
    return false;
  }
  return ! group.members.some(member => member.checked);
}


function members_overlap(previous_members, current_members) {
  for (const element of current_members) {
    if (previous_members.has(element)) {
      return true;
    }
  }
  return false;
}


/* ------------------------------------------------------------------ */
/* warning node lifecycle                                              */
/* ------------------------------------------------------------------ */

function create_warning(wrapper) {
  const warning = document.createElement('div');
  const classes = wrapper && wrapper.settings && wrapper.settings.classes;
  warning.className = (classes && classes.warning) || 'hf-warning';
  warning.id = generate_id();
  warning.setAttribute('aria-live', 'polite');
  return warning;
}


function retire_warning(state, warning, anchor) {
  if (! warning) {
    return;
  }
  const warning_id = warning.id;
  if (warning_id) {
    /* only ever remove the tokens this wrapper owns */
    remove_id_tokens_everywhere(state, warning_id);
  }
  if (warning.parentNode) {
    /* go through the Renderer extension entry so custom detachWarning
     * implementations keep working */
    Renderer.detachWarning(warning, anchor || state.warning_anchors.get(warning) || null);
  }
  state.warnings.delete(warning);
  state.owned_ids.delete(warning_id);
  state.warning_anchors.delete(warning);
}


function make_record(group, warning, shown, message = '') {
  return {
    key: group.key,
    form: group.form,
    name: group.name,
    members: new Set(group.members),
    anchor: group.anchor,
    warning,
    warning_id: warning ? warning.id : null,
    shown,
    /* the raw message this lineage last rendered; survives message
     * store overwrites caused by later group members' validity runs */
    message,
  };
}


/**
 * bring one current group to its desired presentation state
 *
 * `decision.show` tells whether the group's prompt must be visible.
 * `sources` are the previous topology records overlapping the group;
 * their warning nodes are reused (keeping the generated id stable) or
 * retired as surplus (split/merge). `taken` tracks warning nodes already
 * adopted by another group of the same reconciliation pass.
 */
function apply_group(state, wrapper, group, decision) {
  const show = !! decision.show;
  const message = decision.message || '';
  const sources = decision.sources || [];
  const taken = decision.taken || new Set();

  if (! show) {
    for (const source of sources) {
      if (source.warning && ! taken.has(source.warning)) {
        retire_warning(state, source.warning, source.anchor);
      }
    }
    return make_record(group, null, false);
  }

  /* reuse a warning carried by one of the lineage sources so the
   * generated id (and every ARIA token) stays stable */
  let warning = null;
  for (const source of sources) {
    if (source.warning && ! taken.has(source.warning)) {
      warning = source.warning;
      taken.add(warning);
      break;
    }
  }

  /* split/merge leftovers: source warnings not adopted by this group
   * and not claimed by another group of the pass are removed */
  for (const source of sources) {
    if (source.warning && source.warning !== warning && ! taken.has(source.warning)) {
      retire_warning(state, source.warning, source.anchor);
    }
  }

  if (! warning) {
    warning = create_warning(wrapper);
    state.warnings.add(warning);
    state.owned_ids.add(warning.id);
  }

  const warning_id = warning.id;

  /* drop our id from every element we touched first; the id is then
   * re-added to the current members. This makes repeated refreshes
   * idempotent and cleans members that left the group. */
  remove_id_tokens_everywhere(state, warning_id);

  const anchor = group.anchor || group.members[0];
  state.warning_anchors.set(warning, anchor);

  /* the raw message is the one handed to the Renderer (before a custom
   * setMessage may transform it). Prefer the explicit decision, then the
   * message carried by the adopted lineage record / warning node. */
  let raw_message = typeof message === 'string'
    ? message
    : (message && message.toString()) || '';
  if (! raw_message) {
    const adopted_source = sources.find(source => source.warning === warning);
    if (adopted_source && adopted_source.message) {
      raw_message = adopted_source.message;
    } else if (warning_messages.get(warning)) {
      raw_message = warning_messages.get(warning);
    }
  }
  if (! raw_message) {
    raw_message = warning.textContent || '';
  }
  warning_messages.set(warning, raw_message);

  /* content and placement keep flowing through the Renderer extension
   * entries (setMessage / attachWarning) and the message store */
  Renderer.setMessage(warning, raw_message, anchor);
  Renderer.attachWarning(warning, anchor);

  add_group_aria(state, warning_id, group.members);

  /* keep Renderer.getWarning()/setCustomValidity() working for any
   * member of the group */
  for (const member of group.members) {
    warningCache.set(member, warning);
  }

  return make_record(group, warning, true, raw_message);
}


function resolve_message(group, sources, carried_warning) {
  /* the lineage's last rendered raw message is authoritative: a
   * form-wide report visits every member and later members' validity
   * checks can overwrite the shared radio message-store key with the
   * default message even when a custom message was reported first */
  for (const source of sources) {
    if (source.message) {
      return source.message;
    }
  }
  if (carried_warning && warning_messages.get(carried_warning)) {
    return warning_messages.get(carried_warning);
  }
  const direct = message_store.get(group.message_key).toString();
  if (direct) {
    return direct;
  }
  /* the message may be stored under an old lineage member (e.g. the
   * original first member that has since been removed) */
  for (const source of sources) {
    for (const member of source.members) {
      const stored = message_store.get(member).toString();
      if (stored) {
        return stored;
      }
    }
  }
  /* preserve whatever the current (possibly custom-rendered) warning
   * already shows */
  if (carried_warning && carried_warning.textContent) {
    return carried_warning.textContent;
  }
  return '';
}


/* ------------------------------------------------------------------ */
/* public entry points                                                 */
/* ------------------------------------------------------------------ */


/**
 * wrapper.refresh(): re-reconcile all radio groups in this wrapper's
 * scope after a batch of DOM modifications.
 *
 * No events are dispatched and checked state is never touched.
 */
export function refresh_radio_groups(wrapper) {
  if (! wrapper) {
    return;
  }
  const state = radio_state(wrapper);
  if (state.destroyed) {
    return;
  }

  const groups = collect_radio_groups(wrapper);
  const old_records = state.records.slice();
  const taken = new Set();
  const consumed = new Set();
  const next_records = [];

  for (const group of groups) {
    const sources = old_records.filter(record =>
      members_overlap(record.members, group.members)
    );
    for (const source of sources) {
      consumed.add(source);
    }

    /* inheritance by member continuity: split parts containing old
     * members and merged groups with any presented part inherit the
     * already-displayed state */
    const inherited_shown = sources.some(record => record.shown);
    const show = inherited_shown && group_is_still_missing(group) && !! group.anchor;

    let message = '';
    if (show) {
      const carried = sources.map(record => record.warning).find(Boolean) || null;
      message = resolve_message(group, sources, carried);
    }

    const record = apply_group(state, wrapper, group, {
      show,
      message,
      sources,
      taken,
    });
    next_records.push(record);
  }

  /* old lineages with no successor at all: the whole group was removed
   * or moved out of this wrapper's scope */
  for (const record of old_records) {
    if (! consumed.has(record) && record.warning) {
      retire_warning(state, record.warning, record.anchor);
    }
  }

  state.records = next_records;
}


/**
 * the radio branch of the default Renderer.showWarning()
 *
 * Keeps the original report conventions (form-wide validation renders
 * the group through its first document-order member only) while routing
 * the warning and ARIA wiring through the shared group state.
 */
export function report_radio_warning(element, whole_form_validated = false) {
  const wrapper = get_wrapper(element);
  const state = wrapper ? radio_state(wrapper) : orphan_state;
  const groups = collect_radio_groups(wrapper || { form: element.form || null });
  const group = groups.find(candidate => candidate.members.indexOf(element) !== -1);
  if (! group) {
    return;
  }

  /* During form-wide validation every radio is visited; only the
   * group's anchor (the first member that can participate in
   * constraint validation) renders the group warning, matching the
   * original "first group member renders" convention while never
   * parking the prompt on a disabled member. */
  if (whole_form_validated && group.anchor !== element) {
    /* subsequent radio buttons of the same group do not render */
    return;
  }

  const message = message_store.get(group.message_key).toString();
  const show = !! message;

  const sources = state.records.filter(record =>
    members_overlap(record.members, group.members) || record.key === group.key
  );
  const taken = new Set();
  const record = apply_group(state, wrapper || { settings: {} }, group, {
    show,
    message,
    sources,
    taken,
  });

  if (wrapper) {
    const source_set = new Set(sources);
    state.records = state.records.filter(existing => ! source_set.has(existing))
      .concat(record);
  }
}


/**
 * wrapper.destroy(): remove every radio prompt and every ARIA token
 * owned by this wrapper. Afterwards refresh() is a no-op.
 *
 * The state stays registered (marked destroyed) so a refresh() call on
 * the destroyed wrapper cannot lazily create a fresh reconciliation.
 * A later hyperform() on the same form creates a brand new Wrapper
 * with its own state.
 */
export function destroy_radio_state(wrapper) {
  if (! wrapper) {
    return;
  }
  const state = states.get(wrapper);
  if (! state) {
    return;
  }
  state.destroyed = true;

  for (const warning of Array.from(state.warnings)) {
    if (warning.parentNode) {
      Renderer.detachWarning(warning, state.warning_anchors.get(warning) || null);
    }
  }
  for (const warning_id of Array.from(state.owned_ids)) {
    remove_id_tokens_everywhere(state, warning_id);
  }

  state.warnings.clear();
  state.owned_ids.clear();
  state.warning_anchors.clear();
  state.records = [];
}
