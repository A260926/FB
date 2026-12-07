import {ChangeSet} from './deps.mjs';
export class ReviewStore {
  constructor(doc) {
    doc.check();
    this._state = Object.freeze({revision:0, baseDoc:doc, doc, changes:ChangeSet.create(doc)});
  }
  snapshot() { return this._state; }
  apply(transform, author) {
    const current = this._state;
    if (!transform.before.eq(current.doc)) throw new Error('transform is not based on the working document');
    if (!transform.docChanged) return current;
    transform.doc.check();
    const changes = current.changes.addSteps(transform.doc, transform.mapping.maps, author);
    this._state = Object.freeze({revision:current.revision+1, baseDoc:current.baseDoc, doc:transform.doc, changes});
    return this._state;
  }
}
