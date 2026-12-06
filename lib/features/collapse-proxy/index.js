/**
 * Display proxies for connections that cross collapsed group boundaries.
 *
 * The module keeps the canonical model (real source / target references and
 * waypoints) untouched and derives a purely visual representation where
 * external connections end at the boundary of the outermost visible
 * collapsed group.
 */

import CollapseProxy from './CollapseProxy.js';
import CollapseProxyRules from './CollapseProxyRules.js';
import CollapseProxyOutline from './CollapseProxyOutline.js';

/**
 * @type { import('didi').ModuleDeclaration }
 */
export default {
  __init__: [
    'collapseProxy',
    'collapseProxyRules',
    'collapseProxyOutline'
  ],
  collapseProxy: [ 'type', CollapseProxy ],
  collapseProxyRules: [ 'type', CollapseProxyRules ],
  collapseProxyOutline: [ 'type', CollapseProxyOutline ]
};
