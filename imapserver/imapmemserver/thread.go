package imapmemserver

import (
	"bufio"
	"bytes"
	"io"
	"mime"
	"net/mail"
	"sort"
	"strings"
	"time"
	"unicode"

	"github.com/emersion/go-imap/v2"
	"github.com/emersion/go-imap/v2/imapserver"
	"github.com/emersion/go-message/textproto"
)

// Thread implements the THREAD command using the REFERENCES algorithm.
//
// See RFC 5256 sections 2.1, 2.2, 3 and 5.
func (mbox *MailboxView) Thread(w *imapserver.ThreadWriter, numKind imapserver.NumKind, criteria *imap.SearchCriteria, options *imap.ThreadOptions) error {
	if options != nil && options.Algorithm != imap.ThreadReferences {
		return &imap.Error{
			Type: imap.StatusResponseTypeBad,
			Code: imap.ResponseCodeClientBug,
			Text: "Unsupported THREAD algorithm",
		}
	}

	mbox.mutex.Lock()

	mbox.staticSearchCriteria(criteria)

	var matched []*threadMessage
	for i, msg := range mbox.l {
		seqNum := mbox.tracker.EncodeSeqNum(uint32(i) + 1)
		if numKind == imapserver.NumKindSeq && seqNum == 0 {
			// The message has been expunged from the client's point of view.
			continue
		}
		if !msg.search(seqNum, criteria) {
			continue
		}
		matched = append(matched, newThreadMessage(msg, uint32(i), seqNum))
	}

	root := buildThreadTree(matched)

	var threads []imapserver.ThreadData
	for _, n := range root.children {
		threads = append(threads, encodeThreadNode(n, numKind))
	}

	mbox.mutex.Unlock()

	return w.WriteThread(threads)
}

// threadMessage holds the immutable message data needed for threading.
type threadMessage struct {
	order  uint32 // zero-based position in the mailbox
	seqNum uint32 // sequence number in the current session
	uid    imap.UID

	msgID      string
	references []string
	date       time.Time
	subject    string
	isReplyFwd bool
}

func newThreadMessage(msg *message, order, seqNum uint32) *threadMessage {
	tm := &threadMessage{
		order:  order,
		seqNum: seqNum,
		uid:    msg.uid,
	}

	header := readMessageHeader(msg.buf)

	if id := parseMsgIDValues(headerValues(header, "Message-Id")); len(id) > 0 {
		tm.msgID = id[0]
	}

	tm.references = parseMsgIDValues(headerValues(header, "References"))
	if len(tm.references) == 0 {
		if inReplyTo := parseMsgIDValues(headerValues(header, "In-Reply-To")); len(inReplyTo) > 0 {
			tm.references = inReplyTo[:1]
		}
	}

	tm.subject, tm.isReplyFwd = baseSubject(headerValues(header, "Subject"))

	// RFC 5256 section 2.2: normalize a parsable Date to UTC, and fall back to
	// INTERNALDATE when it is missing or invalid.
	tm.date = msg.t.UTC()
	if t, err := parseSentDate(headerValues(header, "Date")); err == nil && !t.IsZero() {
		tm.date = t.UTC()
	}

	return tm
}

func readMessageHeader(buf []byte) textproto.Header {
	br := bufio.NewReader(bytes.NewReader(buf))
	header, _ := textproto.ReadHeader(br)
	return header
}

// headerValues joins all values of a header field. FieldsByKey preserves the
// original field order.
func headerValues(header textproto.Header, key string) string {
	var values []string
	fields := header.FieldsByKey(key)
	for fields.Next() {
		values = append(values, fields.Value())
	}
	return strings.Join(values, " ")
}

func parseSentDate(v string) (time.Time, error) {
	if v == "" {
		return time.Time{}, nil
	}
	return mail.ParseDate(v)
}

// threadNode is a node in the threading tree. Dummy nodes represent message
// IDs referenced by a searched message but absent from the searched set.
type threadNode struct {
	dummy bool

	msgID   string
	uid     imap.UID
	seqNum  uint32
	order   uint32
	date    time.Time
	subject string
	isReply bool

	parent   *threadNode
	children []*threadNode
}

func (n *threadNode) isDummy() bool { return n.dummy }

// buildThreadTree runs RFC 5256 steps 1 through 6 and returns the dummy root.
func buildThreadTree(messages []*threadMessage) *threadNode {
	root := &threadNode{dummy: true}

	allNodes := make([]*threadNode, 0, len(messages))
	nodes := make([]*threadNode, 0, len(messages))
	for _, tm := range messages {
		n := &threadNode{
			uid:     tm.uid,
			seqNum:  tm.seqNum,
			order:   tm.order,
			date:    tm.date,
			subject: tm.subject,
			isReply: tm.isReplyFwd,
			msgID:   tm.msgID,
		}
		nodes = append(nodes, n)
		allNodes = append(allNodes, n)
	}

	// Step (1.A): build the Message-ID table. Only the first (lowest sequence
	// number) message with a given Message-ID owns that ID.
	idTable := make(map[string]*threadNode, len(nodes))
	dummyOrder := uint32(len(messages))
	for i, n := range nodes {
		if messages[i].msgID == "" {
			continue
		}
		if _, ok := idTable[messages[i].msgID]; ok {
			// Duplicate Message-ID: the subsequent message keeps its own
			// node but does not own the ID.
			continue
		}
		idTable[messages[i].msgID] = n
	}

	newDummy := func(id string) *threadNode {
		n := &threadNode{dummy: true, msgID: id, order: dummyOrder}
		dummyOrder++
		idTable[id] = n
		allNodes = append(allNodes, n)
		return n
	}
	resolve := func(id string) *threadNode {
		if n := idTable[id]; n != nil {
			return n
		}
		return newDummy(id)
	}

	// Steps (1.A) and (1.B).
	for i, tm := range messages {
		n := nodes[i]

		var prev *threadNode
		for _, ref := range tm.references {
			refNode := resolve(ref)
			if prev != nil && prev != refNode {
				linkParentChild(prev, refNode)
			}
			prev = refNode
		}

		// A truncated References header may have given the message a wrong
		// parent: break that link first.
		if n.parent != nil {
			detachNode(n)
		}
		if prev != nil {
			linkParentChild(prev, n)
		}
	}

	// Step (2): gather all parentless messages (real and dummy) under root.
	for _, n := range allNodes {
		if n.parent == nil {
			n.parent = root
			root.children = append(root.children, n)
		}
	}

	// Step (3): prune dummy messages.
	root.children = pruneThreadNodes(root, root.children, true)
	for _, c := range root.children {
		c.parent = root
	}

	// Step (4): sort top-level siblings by sent date. Dummy messages sort
	// using their (sorted) first child.
	for _, n := range root.children {
		if n.dummy {
			sortThreadTree(n)
		}
	}
	sortThreadNodes(root.children)

	// Step (5): merge threads with the same base subject.
	mergeSubjectThreads(root)

	// Step (6): recursively sort all sets of siblings.
	sortThreadTree(root)

	return root
}

func linkParentChild(parent, child *threadNode) bool {
	if child.parent != nil {
		return false
	}
	// Refuse to introduce a loop.
	for p := parent; p != nil; p = p.parent {
		if p == child {
			return false
		}
	}
	child.parent = parent
	parent.children = append(parent.children, child)
	return true
}

func detachNode(n *threadNode) {
	if n.parent == nil {
		return
	}
	parent := n.parent
	for i, c := range parent.children {
		if c == n {
			parent.children = append(parent.children[:i], parent.children[i+1:]...)
			break
		}
	}
	n.parent = nil
}

// pruneThreadNodes implements step (3) for one level of the tree.
func pruneThreadNodes(parent *threadNode, nodes []*threadNode, atRoot bool) []*threadNode {
	var out []*threadNode
	for _, n := range nodes {
		if !n.dummy {
			n.children = pruneThreadNodes(n, n.children, false)
			out = append(out, n)
			continue
		}

		n.children = pruneThreadNodes(n, n.children, false)
		if len(n.children) == 0 {
			continue
		}
		if atRoot && len(n.children) > 1 {
			// Keep the dummy so that its children remain a single thread
			// instead of becoming separate top-level threads.
			out = append(out, n)
			continue
		}
		// Promote children to the current level.
		for _, c := range n.children {
			c.parent = parent
		}
		out = append(out, n.children...)
	}
	return out
}

// sortThreadTree recursively sorts every set of siblings.
func sortThreadTree(n *threadNode) {
	for _, c := range n.children {
		sortThreadTree(c)
	}
	sortThreadNodes(n.children)
}

func sortThreadNodes(nodes []*threadNode) {
	sort.SliceStable(nodes, func(i, j int) bool {
		ti, oi := threadSortKey(nodes[i])
		tj, oj := threadSortKey(nodes[j])
		if ti.Equal(tj) {
			return oi < oj
		}
		return ti.Before(tj)
	})
}

func threadSortKey(n *threadNode) (time.Time, uint32) {
	if !n.dummy {
		return n.date, n.order
	}
	if len(n.children) > 0 {
		return threadSortKey(n.children[0])
	}
	return time.Time{}, n.order
}

func threadSubject(n *threadNode) string {
	if !n.dummy {
		return n.subject
	}
	if len(n.children) > 0 {
		return threadSubject(n.children[0])
	}
	return ""
}

func threadIsReply(n *threadNode) bool {
	return !n.dummy && n.isReply
}

// mergeSubjectThreads implements step (5).
func mergeSubjectThreads(root *threadNode) {
	subjectTable := make(map[string]*threadNode)

	// (5.B) Populate the subject table.
	for _, n := range root.children {
		subject := threadSubject(n)
		if subject == "" {
			continue
		}
		key := caseFold(subject)
		existing := subjectTable[key]
		if existing == nil {
			subjectTable[key] = n
			continue
		}
		if !existing.dummy && (n.dummy || (threadIsReply(existing) && !threadIsReply(n))) {
			subjectTable[key] = n
		}
	}

	// (5.C) Merge threads sharing a base subject.
	snapshot := append([]*threadNode(nil), root.children...)
	for _, n := range snapshot {
		if n.parent != root {
			// Already merged into another thread.
			continue
		}
		subject := threadSubject(n)
		if subject == "" {
			continue
		}
		key := caseFold(subject)
		existing := subjectTable[key]
		if existing == nil || existing == n {
			continue
		}

		switch {
		case n.dummy && existing.dummy:
			for _, c := range n.children {
				c.parent = existing
				existing.children = append(existing.children, c)
			}
			n.children = nil
			detachNode(n)
		case existing.dummy && !n.dummy:
			detachNode(n)
			n.parent = existing
			existing.children = append(existing.children, n)
		case threadIsReply(n) && !threadIsReply(existing):
			detachNode(n)
			n.parent = existing
			existing.children = append(existing.children, n)
		default:
			dummy := &threadNode{dummy: true, order: n.order}
			detachNode(existing)
			detachNode(n)
			existing.parent = dummy
			dummy.children = append(dummy.children, existing)
			n.parent = dummy
			dummy.children = append(dummy.children, n)
			root.children = append(root.children, dummy)
			subjectTable[key] = dummy
		}
	}
}

// encodeThreadNode converts a node into the wire representation. A real
// message with a single child is folded into the parent's chain; multiple
// children become nested sub-threads. A dummy node never contributes a number.
func encodeThreadNode(n *threadNode, numKind imapserver.NumKind) imapserver.ThreadData {
	var data imapserver.ThreadData
	cur := n
	for {
		if cur.dummy {
			for _, c := range cur.children {
				data.SubThreads = append(data.SubThreads, encodeThreadNode(c, numKind))
			}
			return data
		}
		data.Chain = append(data.Chain, threadNodeNum(cur, numKind))
		if len(cur.children) == 0 {
			return data
		}
		if len(cur.children) == 1 {
			cur = cur.children[0]
			continue
		}
		for _, c := range cur.children {
			data.SubThreads = append(data.SubThreads, encodeThreadNode(c, numKind))
		}
		return data
	}
}

func threadNodeNum(n *threadNode, numKind imapserver.NumKind) uint32 {
	if numKind == imapserver.NumKindUID {
		return uint32(n.uid)
	}
	return n.seqNum
}

// caseFold returns a canonical form of s under Unicode simple case folding. It
// is used as a map key for locale-independent, case-insensitive comparison.
func caseFold(s string) string {
	var b strings.Builder
	b.Grow(len(s))
	for _, r := range s {
		b.WriteRune(simpleFoldMin(r))
	}
	return b.String()
}

func simpleFoldMin(r rune) rune {
	min := r
	for f := unicode.SimpleFold(r); f != r; f = unicode.SimpleFold(f) {
		if f < min {
			min = f
		}
	}
	return min
}

// baseSubject implements RFC 5256 section 2.1. It returns the base subject and
// whether the original subject was a reply or forward.
func baseSubject(raw string) (string, bool) {
	s := normalizeSubject(raw)
	removed := false

	// Steps (2) through (6), repeating while the subject changes.
	for {
		var fwdTrailer bool
		s, fwdTrailer = stripSubjectTrailers(s)
		removed = removed || fwdTrailer

		// Steps (3), (4) and (5).
		for {
			if stripped, ok, refwd := stripSubjectLeader(s); ok {
				s = stripped
				removed = removed || refwd
				continue
			}
			if stripped, ok := stripSubjectBlob(s); ok {
				s = stripped
				continue
			}
			break
		}

		// Step (6): unwrap "[fwd: ...]" and restart from step (2).
		if stripped, ok := stripSubjectFwdWrapper(s); ok {
			s = stripped
			removed = true
			continue
		}
		break
	}

	return s, removed
}

func normalizeSubject(s string) string {
	// Convert RFC 2047 encoded-words to UTF-8.
	wd := &mime.WordDecoder{CharsetReader: func(charset string, input io.Reader) (io.Reader, error) {
		// Unknown charsets are passed through; encoded-word decoding is
		// best-effort for subject threading.
		return input, nil
	}}
	if decoded, err := wd.DecodeHeader(s); err == nil {
		s = decoded
	}

	// Convert tabs and continuations to space, then collapse runs of spaces.
	var b strings.Builder
	b.Grow(len(s))
	prevSpace := false
	for _, r := range s {
		switch r {
		case '\t', '\r', '\n':
			r = ' '
		}
		if r == ' ' {
			if prevSpace {
				continue
			}
			prevSpace = true
		} else {
			prevSpace = false
		}
		b.WriteRune(r)
	}
	return b.String()
}

func stripSubjectTrailers(s string) (string, bool) {
	removedFwd := false
	for {
		trimmed := strings.TrimRight(s, " \t")
		if trimmed != s {
			s = trimmed
			continue
		}
		if hasSuffixFold(s, "(fwd)") {
			s = s[:len(s)-len("(fwd)")]
			removedFwd = true
			continue
		}
		break
	}
	return s, removedFwd
}

// stripSubjectLeader removes a leading subj-leader.
func stripSubjectLeader(s string) (string, bool, bool) {
	pos := 0
	for {
		next, ok := parseSubjectBlob(s, pos)
		if !ok {
			break
		}
		pos = next
	}

	if end, ok := parseSubjectRefwd(s, pos); ok {
		return s[end:], true, true
	}

	// A single WSP is a subj-leader too.
	if len(s) > 0 && (s[0] == ' ' || s[0] == '\t') {
		return s[1:], true, false
	}
	return s, false, false
}

// parseSubjectRefwd matches subj-refwd at pos.
func parseSubjectRefwd(s string, pos int) (int, bool) {
	var keyword string
	switch {
	case hasPrefixFold(s[pos:], "fwd"):
		keyword = "fwd"
	case hasPrefixFold(s[pos:], "fw"):
		keyword = "fw"
	case hasPrefixFold(s[pos:], "re"):
		keyword = "re"
	default:
		return 0, false
	}
	i := pos + len(keyword)
	i = skipWSP(s, i)
	if i < len(s) && s[i] == '[' {
		next, ok := parseSubjectBlob(s, i)
		if !ok {
			return 0, false
		}
		i = skipWSP(s, next)
	}
	if i < len(s) && s[i] == ':' {
		return i + 1, true
	}
	return 0, false
}

// stripSubjectBlob removes a leading subj-blob when a non-empty subj-base
// remains.
func stripSubjectBlob(s string) (string, bool) {
	if len(s) == 0 || s[0] != '[' {
		return s, false
	}
	end, ok := parseSubjectBlob(s, 0)
	if !ok {
		return s, false
	}
	rest := s[end:]
	if len(strings.TrimLeft(rest, " \t")) == 0 {
		return s, false
	}
	return rest, true
}

// parseSubjectBlob parses "[" *BLOBCHAR "]" *WSP at pos.
func parseSubjectBlob(s string, pos int) (int, bool) {
	if pos >= len(s) || s[pos] != '[' {
		return 0, false
	}
	i := pos + 1
	for i < len(s) && s[i] != ']' && s[i] != '[' {
		i++
	}
	if i >= len(s) || s[i] != ']' {
		return 0, false
	}
	i++
	return skipWSP(s, i), true
}

func skipWSP(s string, i int) int {
	for i < len(s) && (s[i] == ' ' || s[i] == '\t') {
		i++
	}
	return i
}

// stripSubjectFwdWrapper handles the "[fwd: subject ]" wrapper.
func stripSubjectFwdWrapper(s string) (string, bool) {
	const hdr = "[fwd:"
	if !hasPrefixFold(s, hdr) || !strings.HasSuffix(s, "]") {
		return s, false
	}
	return s[len(hdr) : len(s)-1], true
}

func hasPrefixFold(s, prefix string) bool {
	return len(s) >= len(prefix) && strings.EqualFold(s[:len(prefix)], prefix)
}

func hasSuffixFold(s, suffix string) bool {
	return len(s) >= len(suffix) && strings.EqualFold(s[len(s)-len(suffix):], suffix)
}

// parseMsgIDValues extracts and normalizes all msg-ids found in a header value.
func parseMsgIDValues(s string) []string {
	var ids []string
	i := 0
	for i < len(s) {
		j := strings.IndexByte(s[i:], '<')
		if j < 0 {
			break
		}
		start := i + j
		id, end, ok := parseMsgID(s, start)
		if ok {
			ids = append(ids, id)
			i = end
		} else {
			i = start + 1
		}
	}
	return ids
}

// parseMsgID parses a single msg-id starting at the '<' at index lt. Quoted
// local parts and quoted-pairs are normalized away.
func parseMsgID(s string, lt int) (string, int, bool) {
	i := skipCFWS(s, lt+1)

	var local string
	if i < len(s) && s[i] == '"' {
		var ok bool
		local, i, ok = parseQuotedString(s, i)
		if !ok {
			return "", 0, false
		}
	} else {
		var ok bool
		local, i, ok = parseMsgIDAtom(s, i)
		if !ok {
			return "", 0, false
		}
	}

	i = skipCFWS(s, i)
	if i >= len(s) || s[i] != '@' {
		return "", 0, false
	}
	i = skipCFWS(s, i+1)

	var domain string
	if i < len(s) && s[i] == '[' {
		var ok bool
		domain, i, ok = parseNoFoldLiteral(s, i)
		if !ok {
			return "", 0, false
		}
	} else {
		var ok bool
		domain, i, ok = parseMsgIDAtom(s, i)
		if !ok {
			return "", 0, false
		}
	}

	i = skipCFWS(s, i)
	if i >= len(s) || s[i] != '>' {
		return "", 0, false
	}

	return local + "@" + domain, i + 1, true
}

func parseMsgIDAtom(s string, i int) (string, int, bool) {
	start := i
	for i < len(s) && isMsgIDAtomChar(s[i]) {
		i++
	}
	if i == start {
		return "", 0, false
	}
	return s[start:i], i, true
}

func isMsgIDAtomChar(ch byte) bool {
	switch ch {
	case '(', ')', '<', '>', '[', ']', ':', ';', '@', '\\', ',', '"', ' ', '\t':
		return false
	}
	return ch >= 0x21 && ch <= 0x7e
}

func parseQuotedString(s string, i int) (string, int, bool) {
	i++ // opening quote
	var b strings.Builder
	for i < len(s) {
		switch s[i] {
		case '"':
			return b.String(), i + 1, true
		case '\\':
			if i+1 >= len(s) {
				return "", 0, false
			}
			b.WriteByte(s[i+1])
			i += 2
		default:
			b.WriteByte(s[i])
			i++
		}
	}
	return "", 0, false
}

func parseNoFoldLiteral(s string, i int) (string, int, bool) {
	start := i
	i++ // opening '['
	for i < len(s) && s[i] != ']' && s[i] != '[' && s[i] != '\\' {
		i++
	}
	if i >= len(s) || s[i] != ']' {
		return "", 0, false
	}
	return s[start : i+1], i + 1, true
}

// skipCFWS skips whitespace and RFC 5322 comments.
func skipCFWS(s string, i int) int {
	for i < len(s) {
		switch s[i] {
		case ' ', '\t':
			i++
		case '(':
			depth := 1
			i++
			for i < len(s) && depth > 0 {
				switch s[i] {
				case '\\':
					i += 2
					continue
				case '(':
					depth++
				case ')':
					depth--
				}
				i++
			}
		default:
			return i
		}
	}
	return i
}
