                                                                 
import { METHOD_NAME_ALL } from '../../router.mjs'

                                                 
                                                    
                                                                 
                                                             

export const emptyParam           = []
export function match                        (         method        , path        )            {
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  const matchers                = (this       ).buildAllMatchers()

  const match = ((method, path) => {
    const matcher = (matchers[method] || matchers[METHOD_NAME_ALL])              

    const staticMatch = matcher[2][path]
    if (staticMatch) {
      return staticMatch
    }

    const match = path.match(matcher[0])
    if (!match) {
      return [[], emptyParam]
    }

    const index = match.indexOf('', 1)
    return [matcher[1][index], match]
  })                      

  this.match = match
  return match(method, path)
}
