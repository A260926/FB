//go:build darwin || linux

package broker

import (
	"syscall"
	"unsafe"
)

// foreground queries the controlling terminal, rather than an application flag.
func foreground() (int, error) {
	var group int32
	_, _, errno := syscall.Syscall(syscall.SYS_IOCTL, 0, syscall.TIOCGPGRP, uintptr(unsafe.Pointer(&group)))
	if errno != 0 {
		return 0, errno
	}
	return int(group), nil
}
