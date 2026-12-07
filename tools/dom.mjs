import {Window} from 'happy-dom';
import fs from 'node:fs';
export function environment(html) {
  const window = new Window({url:'http://localhost/'});
  window.document.body.innerHTML = html;
  for (const name of ['rangy-core','rangy-classapplier','rangy-highlighter','rangy-selectionsaverestore']) window.eval(fs.readFileSync('.task-build/'+name+'.js','utf8'));
  window.rangy.init();
  if (!window.rangy.supported || !window.rangy.modules.Highlighter.supported) throw new Error('Rangy initialization failed');
  return {window, document:window.document, rangy:window.rangy};
}
