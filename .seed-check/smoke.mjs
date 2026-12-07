import assert from 'node:assert/strict';
import { createBrowser } from './browser.mjs';
const dom = createBrowser();
const { Router } = await import('./router.bundle.mjs');
const outlet = document.querySelector('#outlet');
const router = new Router(outlet);
try {
  await router.setRoutes([
    { path: '/doc/:id', component: 'x-doc', children: [
      { path: '/edit', component: 'x-edit' }, { path: '/history', component: 'x-history' }
    ] },
    { path: '/home', component: 'x-home' }
  ], true);
  await router.render('/doc/7/edit');
  const parent = outlet.firstElementChild;
  assert.equal(parent.localName, 'x-doc');
  assert.equal(parent.firstElementChild.localName, 'x-edit');
  parent.draft = 'existing upstream instance';
  await router.render('/doc/7/history');
  assert.equal(outlet.firstElementChild, parent);
  assert.equal(parent.draft, 'existing upstream instance');
  assert.equal(parent.firstElementChild.localName, 'x-history');
  assert.equal(parent.location.pathname, '/doc/7/history');
  console.log('UPSTREAM_NESTED_PARENT_REUSE_OK');
  await router.render('/home');
  assert.equal(outlet.firstElementChild.localName, 'x-home');
  assert.equal(outlet.querySelector('x-doc'), null);
  console.log('UPSTREAM_LEAVE_REPLACES_DOCUMENT_OK');
  await router.setRoutes([
    { name: 'space', path: '/spaces/:id', component: 'x-space', children: [
      { name: 'doc', path: '/docs/:id', component: 'x-doc' }
    ] }
  ], true);
  await router.render('/spaces/alpha/docs/guide');
  assert.equal(router.location.params.id, 'guide');
  assert.equal(router.urlForName('doc', { id: 'same' }), '/spaces/same/docs/same');
  console.log('UPSTREAM_FLAT_SHADOWING_OK');
} finally {
  router.unsubscribe();
  Router.setTriggers();
  dom.window.close();
}
