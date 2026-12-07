//go:build darwin || linux

package broker

import (
	"syscall"
	"unsafe"
)

// terminalForeground queries the controlling terminal's actual foreground
// process group via TIOCGPGRP, rather than trusting application flags.
func terminalForeground(fd int) (int, error) {
	var group int32
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TIOCGPGRP), uintptr(unsafe.Pointer(&group)))
	if errno != 0 {
		return 0, errno
	}
	return int(group), nil
}

// terminalSetForeground hands the terminal to the given process group with
// TIOCSPGRP. The caller is the session leader that owns the controlling
// terminal; no SIGTTOU is generated for this ioctl itself.
func terminalSetForeground(fd int, pgid int) error {
	group := int32(pgid)
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), uintptr(syscall.TIOCSPGRP), uintptr(unsafe.Pointer(&group)))
	if errno != 0 {
		return errno
	}
	return nil
}

// foreground queries the broker's controlling terminal on fd 0 (the PTY
// slave attached to os.Stdin).
func foreground() (int, error) {
	return terminalForeground(0)
}
