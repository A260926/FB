package websocket

import (
	"errors"
)

// ErrBadStatus means that the server answered the opening handshake from
// Dial with a status other than 101 Switching Protocols. Test for it with
// errors.Is. For backward compatibility, the error from Dial does not
// unwrap to it, so its innermost error is still the status text.
var ErrBadStatus = errors.New("websocket: bad status")

// ErrMessageTooBig is returned when a message exceeds the read limit.
var ErrMessageTooBig = errors.New("websocket: message too big")

// ErrDiscardLimit is returned by Conn.Discard when maxBytes decompressed
// bytes have been discarded but the current message has not ended. The
// connection is closed with StatusMessageTooBig so the unread fragments
// cannot be parsed as the next message.
var ErrDiscardLimit = errors.New("websocket: discard byte limit exceeded")

// ErrCloseReasonTruncated indicates that Close shortened the reason to fit
// 123 bytes.
var ErrCloseReasonTruncated = errors.New("websocket: close reason truncated")
