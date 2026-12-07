import {atom} from '../vendor/nanostores/atom/index.js';
export function createDocumentStores(text='Design review', theme='light') {
  return [atom(text), atom(theme)];
}
