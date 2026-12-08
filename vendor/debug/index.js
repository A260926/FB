// Minimal stand-in for the `debug` package: logging is disabled.
export default function createDebug() {
  const log = function () {}
  log.enabled = false
  return log
}
