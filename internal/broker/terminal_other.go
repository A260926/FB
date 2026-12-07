//go:build !darwin && !linux

package broker

import "errors"

var errNoJobControlTerminal = errors.New("job-control terminal ioctls are only supported on darwin/linux")

func terminalForeground(fd int) (int, error)       { return 0, errNoJobControlTerminal }
func terminalSetForeground(fd int, pgid int) error { return errNoJobControlTerminal }
func foreground() (int, error)                     { return 0, errNoJobControlTerminal }
