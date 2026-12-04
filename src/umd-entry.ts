/**
 * Default-only entry for the UMD/IIFE bundles.
 *
 * `src/index.ts` exposes the named `createHotkeys` ESM export together with
 * the callable default. The UMD/IIFE wrappers need their global/CommonJS
 * export to remain the callable default (existing usage and tests rely on
 * `window.hotkeys` / `module.exports` being a function). The default object
 * already has `createHotkeys` attached as a static property, so UMD/IIFE
 * consumers reach the new factory as `hotkeys.createHotkeys(document)`.
 */
import hotkeys from './index';

export default hotkeys;
