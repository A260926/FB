package gotestrunner

// ExportWaitSinkQuiesced waits out any in-flight sink call, so a test can
// observe that a retired ticket's callbacks have stopped.
func ExportWaitSinkQuiesced(c *FuzzController) { c.quiesceEmits() }
