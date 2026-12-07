                                                  
import { checkOptionalParameter } from '../../utils/url.mjs'
import { Node } from './node.mjs'

export class TrieRouter                         {
  name         = 'TrieRouter'
  #node          = new Node()

  add(method        , path        , handler   ) {
    for (const result of checkOptionalParameter(path) || [path]) {
      this.#node.insert(method, result, handler)
    }
  }

  match(method        , path        )            {
    return this.#node.search(method, path)
  }
}
