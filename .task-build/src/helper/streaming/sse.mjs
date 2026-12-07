                                            
import { HtmlEscapedCallbackPhase, resolveCallback } from '../../utils/html.mjs'
import { StreamingApi } from '../../utils/stream.mjs'

                             
                                
                
             
                
 

export class SSEStreamingApi extends StreamingApi {
  constructor(writable                , readable                , signal              ) {
    super(writable, readable, signal)
  }

  async writeSSE(message            ) {
    const data = await resolveCallback(message.data, HtmlEscapedCallbackPhase.Stringify, false, {})
    const dataLines = (data          )
      .split(/\r\n|\r|\n/)
      .map((line) => {
        return `data: ${line}`
      })
      .join('\n')

    for (const key of ['event', 'id', 'retry']         ) {
      const value = message[key]
      if (value && /[\r\n]/.test(String(value))) {
        throw new Error(`${key} must not contain "\\r" or "\\n"`)
      }
    }

    const sseData =
      [
        message.event && `event: ${message.event}`,
        dataLines,
        message.id !== undefined && `id: ${message.id}`,
        message.retry !== undefined && `retry: ${message.retry}`,
      ]
        .filter(Boolean)
        .join('\n') + '\n\n'

    await this.write(sseData)
  }
}

const run = async (
  stream                 ,
  cb                                            ,
  onError                                                              
)                => {
  try {
    await cb(stream)
  } catch (e) {
    if (stream.aborted) {
      // Cancellation is not a business error: do not call onError and do not
      // emit an extra SSE error event on a stream that is already torn down.
    } else if (e instanceof Error && onError) {
      await onError(e, stream)

      await stream.writeSSE({
        event: 'error',
        data: e.message,
      })
    } else {
      console.error(e)
    }
  } finally {
    stream.close()
  }
}

const contextStash                                   = new WeakMap                         ()

export const streamSSE = (
  c         ,
  cb                                            ,
  onError                                                              
)           => {
  const { readable, writable } = new TransformStream()
  // Every runtime honors the request signal, not just old Bun builds.
  const stream = new SSEStreamingApi(writable, readable, c.req.raw.signal)

  // in bun, `c` is destroyed when the request is returned, so hold it until the end of streaming
  contextStash.set(stream.responseReadable, c)

  c.header('Transfer-Encoding', 'chunked')
  c.header('Content-Type', 'text/event-stream')
  c.header('Cache-Control', 'no-cache')
  c.header('Connection', 'keep-alive')

  run(stream, cb, onError)

  return c.newResponse(stream.responseReadable)
}
