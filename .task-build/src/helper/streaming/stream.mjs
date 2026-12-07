                                            
import { StreamingApi } from '../../utils/stream.mjs'

const contextStash                                   = new WeakMap                         ()

export const stream = (
  c         ,
  cb                                         ,
  onError                                                           
)           => {
  const { readable, writable } = new TransformStream()
  // Every runtime honors the request signal, not just old Bun builds.
  const stream = new StreamingApi(writable, readable, c.req.raw.signal)

  // in bun, `c` is destroyed when the request is returned, so hold it until the end of streaming
  contextStash.set(stream.responseReadable, c)
  ;(async () => {
    try {
      await cb(stream)
    } catch (e) {
      if (stream.aborted) {
        // Cancellation is not a business error: skip onError and any logging.
      } else if (e === undefined) {
        // If reading is canceled without a reason value (e.g. by StreamingApi)
        // then the .pipeTo() promise will reject with undefined.
        // In this case, do nothing because the stream is already closed.
      } else if (e instanceof Error && onError) {
        await onError(e, stream)
      } else {
        console.error(e)
      }
    } finally {
      // Idempotent after an abort: it keeps the aborted terminal state.
      stream.close()
    }
  })()

  return c.newResponse(stream.responseReadable)
}
