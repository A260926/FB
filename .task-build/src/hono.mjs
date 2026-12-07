import { HonoBase } from './hono-base.mjs'
                                              
import { RegExpRouter } from './router/reg-exp-router/index.mjs'
import { SmartRouter } from './router/smart-router/index.mjs'
import { TrieRouter } from './router/trie-router/index.mjs'
                                                                 

/**
 * The Hono class extends the functionality of the HonoBase class.
 * It sets up routing and allows for custom options to be passed.
 *
 * @template E - The environment type.
 * @template S - The schema type.
 * @template BasePath - The base path type.
 */
export class Hono 
                           
                                 
                                
  extends HonoBase                 {
  /**
   * Creates an instance of the Hono class.
   *
   * @param options - Optional configuration options for the Hono instance.
   */
  constructor(options                 = {}) {
    super(options)
    this.router =
      options.router ??
      new SmartRouter({
        routers: [new RegExpRouter(), new TrieRouter()],
      })
  }
}
