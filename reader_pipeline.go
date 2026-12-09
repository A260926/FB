package redcon

import (
	"bytes"
	"strconv"
)

// readCommands reads the next batch of pipeline commands from the reader.
//
// Unlike a simple "parse one command" loop, the parser frames every complete
// command currently available in the buffer. When it encounters a protocol
// error, the valid commands that precede the bad command are returned together
// with the error instead of being discarded. This makes the set of executed
// commands independent of how the underlying byte stream was segmented: every
// legal command before the first protocol error is always delivered first.
//
// The read buffer is compacted after every batch so that consumed bytes do not
// accumulate. A buffer that grew to accommodate an oversized command is released
// back to readerBufSize once the command has been consumed, keeping the
// per-connection resident footprint bounded.
func (rd *Reader) readCommands(leftover *int) ([]Command, error) {
	for {
		b := rd.buf[rd.start:rd.end]
		cmds, pos, perr := parsePipeline(b, rd.rd != nil, &rd.marks)
		if perr != nil {
			// The caller is responsible for executing cmds (the valid prefix)
			// and delivering their replies before reporting perr.
			if leftover != nil {
				*leftover = len(b) - pos
			}
			return cmds, perr
		}
		if len(cmds) > 0 {
			tail := b[pos:]
			rd.compact(tail)
			rd.shrinkOversized(tail)
			if leftover != nil {
				*leftover = rd.end - rd.start
			}
			return cmds, nil
		}
		// No complete command is buffered yet. A reader without an underlying
		// connection (Parse) can only report that the message is incomplete.
		if rd.rd == nil {
			if leftover != nil {
				*leftover = len(b)
			}
			return nil, errIncompleteCommand
		}
		// Bring the pending bytes to the front so the free tail is contiguous,
		// then make room for another read if the buffer is full.
		rd.compact(b)
		if rd.end == len(rd.buf) {
			rd.grow()
		}
		n, err := rd.rd.Read(rd.buf[rd.end:])
		if err != nil {
			return nil, err
		}
		rd.end += n
	}
}

// compact moves the unconsumed tail to the beginning of the buffer and resets
// the bookkeeping indices. tail must be a slice of rd.buf.
func (rd *Reader) compact(tail []byte) {
	if len(tail) == 0 {
		rd.start = 0
		rd.end = 0
		return
	}
	if rd.start != 0 || &tail[0] != &rd.buf[0] {
		copy(rd.buf, tail)
	}
	rd.start = 0
	rd.end = len(tail)
}

// grow doubles the buffer capacity while preserving the pending bytes.
func (rd *Reader) grow() {
	newSize := len(rd.buf) * 2
	if newSize < readerBufSize {
		newSize = readerBufSize
	}
	newbuf := make([]byte, newSize)
	copy(newbuf, rd.buf[:rd.end])
	rd.buf = newbuf
	rd.start = 0
}

// shrinkOversized releases a buffer that grew beyond maxBufferCap to hold a
// single large command, replacing it with a small buffer that contains only
// the still-pending tail.
func (rd *Reader) shrinkOversized(tail []byte) {
	if cap(rd.buf) <= maxBufferCap || len(tail) > readerBufSize {
		return
	}
	newbuf := make([]byte, readerBufSize)
	copy(newbuf, tail)
	rd.buf = newbuf
	rd.start = 0
	rd.end = len(tail)
}

// ReadCommands reads the next pipeline commands.
//
// When a protocol error is encountered after some valid commands, those
// commands are returned along with the non-nil error so that callers can
// account for the complete valid prefix.
func (rd *Reader) ReadCommands() ([]Command, error) {
	if len(rd.cmds) > 0 {
		cmds := rd.cmds
		rd.cmds = nil
		return cmds, nil
	}
	return rd.readCommands(nil)
}

// ReadCommand reads the next command. Commands queued from a previous batch
// (and any valid prefix that arrived together with a protocol error) are
// returned first; the pending error is reported only after the queue drains.
func (rd *Reader) ReadCommand() (Command, error) {
	if len(rd.cmds) > 0 {
		cmd := rd.cmds[0]
		rd.cmds = rd.cmds[1:]
		return cmd, nil
	}
	if rd.pendingErr != nil {
		err := rd.pendingErr
		rd.pendingErr = nil
		return Command{}, err
	}
	cmds, err := rd.readCommands(nil)
	if len(cmds) > 0 {
		rd.cmds = cmds[1:]
		rd.pendingErr = err
		return cmds[0], nil
	}
	return Command{}, err
}

// Parse parses a raw RESP message and returns a command.
func Parse(raw []byte) (Command, error) {
	rd := Reader{buf: raw, end: len(raw)}
	var leftover int
	cmds, err := rd.readCommands(&leftover)
	if err != nil {
		return Command{}, err
	}
	if leftover > 0 {
		return Command{}, errTooMuchData
	}
	return cmds[0], nil
}

// parsePipeline frames every complete command at the front of b.
//
// It returns the parsed commands, the number of bytes consumed from b (the
// start of the first incomplete or invalid command), and the first protocol
// error encountered. On a protocol error the returned commands are exactly
// the legal commands preceding the bad one. A "not enough data" result is
// represented by a nil error with pos pointing at the partial command.
//
// The batch slice is sized to the exact number of framed commands so that
// appending never triggers growth-copy allocation churn.
func parsePipeline(b []byte, copyRaw bool, marks *[]int) ([]Command, int, error) {
	ncmds, _ := countPipelineCommands(b)
	cmds := make([]Command, 0, ncmds)
	pos := 0
	for pos < len(b) {
		start := pos
		var cmd Command
		var n int
		var err error
		if b[pos] == '*' {
			cmd, n, err = parseRESPCommand(b[pos:], copyRaw, marks)
		} else {
			cmd, n, err = parseTelnetCommand(b[pos:])
		}
		if err != nil {
			return cmds, start, err
		}
		if n == 0 {
			// Not enough bytes for the next command yet.
			return cmds, pos, nil
		}
		if len(cmd.Args) > 0 {
			cmds = append(cmds, cmd)
		}
		pos += n
	}
	return cmds, pos, nil
}

// countPipelineCommands performs an allocation-free framing walk and returns
// the number of complete commands that the build pass will emit. It is used to
// size the returned batch exactly so appending never triggers growth-copy
// churn. A protocol error stops the walk and the build pass reproduces it.
func countPipelineCommands(b []byte) (ncmds int, err error) {
	pos := 0
	for pos < len(b) {
		if b[pos] == '*' {
			n, cerr := countRESPCommand(b[pos:])
			if cerr != nil {
				return ncmds, cerr
			}
			if n == 0 {
				return ncmds, nil
			}
			pos += n
			ncmds++
		} else {
			n, nargs, terr := countTelnetLine(b[pos:])
			if terr != nil {
				return ncmds, terr
			}
			if n == 0 {
				return ncmds, nil
			}
			pos += n
			if nargs > 0 {
				ncmds++
			}
		}
	}
	return ncmds, nil
}

// countRESPCommand validates one flat RESP array and returns its total encoded
// length (0 when incomplete) without allocating.
func countRESPCommand(b []byte) (int, error) {
	hdrRel := bytes.IndexByte(b[1:], '\n')
	if hdrRel < 0 {
		return 0, nil
	}
	hdrNL := hdrRel + 1
	if b[hdrNL-1] != '\r' {
		return 0, errInvalidMultiBulkLength
	}
	count, ok := parseInt(b[1 : hdrNL-1])
	if !ok || count <= 0 {
		return 0, errInvalidMultiBulkLength
	}
	pos := hdrNL + 1
	for j := 0; j < count; j++ {
		if pos >= len(b) {
			return 0, nil
		}
		if b[pos] != '$' {
			return 0, &errProtocol{"expected '$', got '" + string(b[pos]) + "'"}
		}
		lenStart := pos + 1
		nl := bytes.IndexByte(b[lenStart:], '\n')
		if nl < 0 {
			return 0, nil
		}
		nl += lenStart
		if b[nl-1] != '\r' {
			return 0, errInvalidBulkLength
		}
		size, ok := parseInt(b[lenStart : nl-1])
		if !ok || size < 0 {
			return 0, errInvalidBulkLength
		}
		dataStart := nl + 1
		lfPos := dataStart + size + 1
		if lfPos >= len(b) {
			return 0, nil
		}
		if b[dataStart+size] != '\r' || b[lfPos] != '\n' {
			return 0, errInvalidBulkLength
		}
		pos = lfPos + 1
	}
	return pos, nil
}

// countTelnetLine reports the length of the next inline line (including its
// newline) and the number of arguments the tokenizer would produce.
func countTelnetLine(b []byte) (n int, nargs int, err error) {
	nl := bytes.IndexByte(b, '\n')
	if nl < 0 {
		return 0, 0, nil
	}
	var line []byte
	if nl > 0 && b[nl-1] == '\r' {
		line = b[:nl-1]
	} else {
		line = b[:nl]
	}
	nargs, err = countTelnetTokens(line)
	return nl + 1, nargs, err
}

// countTelnetTokens is the allocation-free counterpart of tokenizeTelnetLine.
func countTelnetTokens(line []byte) (int, error) {
	nargs := 0
	var quote bool
	var quotech byte
	var escape bool
	for {
		hasToken := false
		i := 0
		for ; i < len(line); i++ {
			c := line[i]
			if !quote {
				if c == ' ' {
					if hasToken {
						nargs++
						hasToken = false
					}
					line = line[i+1:]
					goto nextTokenCount
				}
				if c == '"' || c == '\'' {
					if i != 0 {
						return 0, errUnbalancedQuotes
					}
					quotech = c
					quote = true
					line = line[i+1:]
					goto nextTokenCount
				}
				hasToken = true
			} else {
				if escape {
					escape = false
					hasToken = true
				} else if c == quotech {
					quote = false
					quotech = 0
					nargs++
					line = line[i+1:]
					if len(line) > 0 && line[0] != ' ' {
						return 0, errUnbalancedQuotes
					}
					goto nextTokenCount
				} else if c == '\\' {
					escape = true
					continue
				} else {
					hasToken = true
				}
			}
		}
		if quote {
			return 0, errUnbalancedQuotes
		}
		if hasToken {
			nargs++
		}
		return nargs, nil
	nextTokenCount:
	}
}

// parseRESPCommand frames one flat RESP array of bulk strings starting at b[0]
// ('*'). It returns n=0 when the command is incomplete. The error values and
// message texts match the historical Reader parser exactly.
func parseRESPCommand(b []byte, copyRaw bool, marks *[]int) (Command, int, error) {
	// End of the "*<count>\r\n" header line.
	hdrRel := bytes.IndexByte(b[1:], '\n')
	if hdrRel < 0 {
		return Command{}, 0, nil
	}
	hdrNL := hdrRel + 1 // absolute index of the header '\n' in b
	if b[hdrNL-1] != '\r' {
		return Command{}, 0, errInvalidMultiBulkLength
	}
	count, ok := parseInt(b[1 : hdrNL-1])
	if !ok || count <= 0 {
		return Command{}, 0, errInvalidMultiBulkLength
	}

	*marks = (*marks)[:0]
	pos := hdrNL + 1 // first byte after the array header CRLF
	for j := 0; j < count; j++ {
		if pos >= len(b) {
			return Command{}, 0, nil // truncated before the '$'
		}
		if b[pos] != '$' {
			return Command{}, 0, &errProtocol{"expected '$', got '" +
				string(b[pos]) + "'"}
		}
		lenStart := pos + 1
		nl := bytes.IndexByte(b[lenStart:], '\n')
		if nl < 0 {
			return Command{}, 0, nil // bulk length line not finished
		}
		nl += lenStart // absolute index of the bulk header '\n'
		if b[nl-1] != '\r' {
			return Command{}, 0, errInvalidBulkLength
		}
		size, ok := parseInt(b[lenStart : nl-1])
		if !ok || size < 0 {
			return Command{}, 0, errInvalidBulkLength
		}
		dataStart := nl + 1
		crPos := dataStart + size // index of the trailing '\r'
		lfPos := crPos + 1        // index of the trailing '\n'
		if lfPos >= len(b) {
			return Command{}, 0, nil // bulk payload/terminator not fully present
		}
		if b[crPos] != '\r' || b[lfPos] != '\n' {
			return Command{}, 0, errInvalidBulkLength
		}
		*marks = append(*marks, dataStart, dataStart+size)
		pos = lfPos + 1
	}

	var cmd Command
	if copyRaw {
		// Make a raw copy of the entire command when there's an underlying
		// reader, since the read buffer is reused.
		cmd.Raw = append([]byte(nil), b[:pos]...)
	} else {
		// Just assign the slice (Parse owns the input).
		cmd.Raw = b[:pos]
	}
	cmd.Args = make([][]byte, len(*marks)/2)
	m := *marks
	// Slice up the raw command into the args based on the recorded marks.
	for h := 0; h < len(m); h += 2 {
		cmd.Args[h/2] = cmd.Raw[m[h]:m[h+1]]
	}
	return cmd, pos, nil
}

// parseTelnetCommand frames one telnet-style inline command line starting at
// b[0]. The line terminator may be "\r\n" or a bare "\n"; quote handling and
// escape rules are unchanged from the original reader. It returns n=0 when no
// newline has arrived yet.
func parseTelnetCommand(b []byte) (Command, int, error) {
	nl := bytes.IndexByte(b, '\n')
	if nl < 0 {
		return Command{}, 0, nil
	}
	var line []byte
	if nl > 0 && b[nl-1] == '\r' {
		line = b[:nl-1]
	} else {
		line = b[:nl]
	}
	args, err := tokenizeTelnetLine(line)
	if err != nil {
		return Command{}, 0, err
	}
	n := nl + 1
	if len(args) == 0 {
		// Blank/whitespace-only lines are consumed but produce no command.
		return Command{}, n, nil
	}
	return Command{Raw: encodeTelnetRaw(args), Args: args}, n, nil
}

// encodeTelnetRaw builds the RESP encoding of telnet arguments in a single
// exactly-sized allocation, matching the bytes the historical reader produced
// via its Writer.
func encodeTelnetRaw(args [][]byte) []byte {
	size := 1 + len(strconv.Itoa(len(args))) + 2 // "*<count>\r\n"
	for _, arg := range args {
		size += 1 + len(strconv.Itoa(len(arg))) + 2 + len(arg) + 2 // "$<len>\r\n<arg>\r\n"
	}
	raw := make([]byte, 0, size)
	raw = AppendArray(raw, len(args))
	for _, arg := range args {
		raw = AppendBulk(raw, arg)
	}
	return raw
}

// tokenizeTelnetLine splits a plain-text command line into arguments using the
// original quoting and backslash-escape rules. Every returned argument is an
// independent copy, so it remains valid after the read buffer is reused.
func tokenizeTelnetLine(line []byte) ([][]byte, error) {
	// Size the argument slice exactly so appending does not grow-copy it.
	nargs, err := countTelnetTokens(line)
	if err != nil {
		return nil, err
	}
	args := make([][]byte, 0, nargs)
	var quote bool
	var quotech byte
	var escape bool
	for {
		nline := make([]byte, 0, len(line))
		i := 0
		for ; i < len(line); i++ {
			c := line[i]
			if !quote {
				if c == ' ' {
					if len(nline) > 0 {
						args = append(args, nline)
					}
					line = line[i+1:]
					goto nextToken
				}
				if c == '"' || c == '\'' {
					if i != 0 {
						return nil, errUnbalancedQuotes
					}
					quotech = c
					quote = true
					line = line[i+1:]
					goto nextToken
				}
			} else {
				if escape {
					escape = false
					switch c {
					case 'n':
						c = '\n'
					case 'r':
						c = '\r'
					case 't':
						c = '\t'
					}
				} else if c == quotech {
					quote = false
					quotech = 0
					args = append(args, nline)
					line = line[i+1:]
					if len(line) > 0 && line[0] != ' ' {
						return nil, errUnbalancedQuotes
					}
					goto nextToken
				} else if c == '\\' {
					escape = true
					continue
				}
			}
			nline = append(nline, c)
		}
		if quote {
			return nil, errUnbalancedQuotes
		}
		if len(line) > 0 {
			// The final unquoted token was accumulated in the fresh nline
			// buffer, so hand that copy to the arguments directly.
			args = append(args, nline)
		}
		return args, nil
	nextToken:
	}
}
