import inherits from 'inherits-browser';

import RuleProvider from '../rules/RuleProvider.js';

/**
 * @typedef {import('../../model/Types.js').Element} Element
 *
 * @typedef {import('../../core/EventBus.js').default} EventBus
 */

/**
 * Modeling rules for collapsed groups.
 *
 * A collapsed group only acts as a visual proxy: it must never become the
 * real source or target of a connection. Reconnecting or creating a
 * connection requires explicitly selecting a concrete node, even when that
 * node is currently hidden inside a collapsed group. The rule rejects the
 * group itself instead of silently falling back to one of its children.
 *
 * @param {EventBus} eventBus
 */
export default function CollapseProxyRules(eventBus) {
  RuleProvider.call(this, eventBus);
}

inherits(CollapseProxyRules, RuleProvider);

CollapseProxyRules.$inject = [ 'eventBus' ];

CollapseProxyRules.prototype.init = function() {

  this.addRule([ 'connection.create', 'connection.reconnect' ], function(context) {

    var source = context.source,
        target = context.target;

    if (isCollapsedGroup(source) || isCollapsedGroup(target)) {
      return false;
    }
  });
};


// helpers //////////////////////

/**
 * @param {Element} element
 *
 * @return {boolean}
 */
function isCollapsedGroup(element) {
  return !!(element && element.collapsed && element.children);
}
