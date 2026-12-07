                                            
import { TEXT_PLAIN } from '../../context.mjs'
                                                      
import { stream } from './index.mjs'

export const streamText = (
  c         ,
  cb                                         ,
  onError                                                           
)           => {
  c.header('Content-Type', TEXT_PLAIN)
  c.header('X-Content-Type-Options', 'nosniff')
  c.header('Transfer-Encoding', 'chunked')
  return stream(c, cb, onError)
}
