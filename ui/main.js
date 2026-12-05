import { WorkbenchSession } from '../src/session.js';
import { WorkbenchApp } from './app.js';

function boot() {
  const root = document.body;
  const session = new WorkbenchSession('saddleNode');
  // eslint-disable-next-line no-new
  new WorkbenchApp(root, session);
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', boot, { once: true });
} else {
  boot();
}
