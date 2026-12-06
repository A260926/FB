'use strict';


import { refresh_radio_groups, destroy_radio_state } from './radio_manager';


const instances = new WeakMap();


/**
 * wrap <form>s, window or document, that get treated with the global
 * hyperform()
 */
export default function Wrapper(form, settings) {

  /* do not allow more than one instance per form. Otherwise we'd end
   * up with double event handlers, polyfills re-applied, ... */
  var existing = instances.get(form);
  if (existing) {
    existing.settings = settings;
    return existing;
  }

  this.form = form;
  this.settings = settings;
  this.observer = null;

  instances.set(form, this);
}


Wrapper.prototype = {

  /**
   * re-reconcile already displayed radio-group warnings after a batch
   * of DOM modifications (members removed/added/renamed, form or
   * form-attribute ownership changed, groups split or merged).
   *
   * Does not fire validation events and does not change checked state.
   * No-op after destroy().
   */
  refresh() {
    refresh_radio_groups(this);
    return this;
  },

  destroy() {
    instances.delete(this.form);
    /* remove radio warnings and the ARIA tokens owned by this wrapper */
    destroy_radio_state(this);
    if (this._destruct) {
      this._destruct();
    }
  },
};


/**
 * try to get the appropriate wrapper for a specific element by looking up
 * its parent chain
 *
 * @return Wrapper | undefined
 */
export function get_wrapper(element) {
  var wrapped;

  if (element.form) {
    /* try a shortcut with the element's <form> */
    wrapped = instances.get(element.form);
  }

  /* walk up the parent nodes until document (including) */
  while (! wrapped && element) {
    wrapped = instances.get(element);
    element = element.parentNode;
  }

  if (! wrapped) {
    /* try the global instance, if exists. This may also be undefined. */
    wrapped = instances.get(window);
  }

  return wrapped;
}
