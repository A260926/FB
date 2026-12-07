//go:build !windows

package termbox

import (
	"golang.org/x/sys/unix"
	"os"
)

// Compatibility adapter for a controlling PTY already inherited on stdio.
// Default Init still opens /dev/tty. This does not alter cell rendering.
func inheritedTTY() (*os.File, int, error) {
	output, err := unix.Dup(1)
	if err != nil {
		return nil, 0, err
	}
	input, err := unix.Dup(0)
	if err != nil {
		unix.Close(output)
		return nil, 0, err
	}
	return os.NewFile(uintptr(output), "inherited-tty-output"), input, nil
}
