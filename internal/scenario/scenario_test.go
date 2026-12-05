package scenario

import "testing"

// The three mandated scripts must pass end-to-end: every step's button
// feedback and every transmission/overlap interval is asserted by Run.
func TestAllScriptsPass(t *testing.T) {
	for _, sc := range All() {
		t.Run(sc.Name, func(t *testing.T) {
			rep := Run(sc)
			if !rep.Pass {
				for _, msg := range rep.Errors {
					t.Error(msg)
				}
			}
		})
	}
}
