package imapclient

import (
	netmail "net/mail"
	"reflect"
	"testing"
	"time"

	"github.com/emersion/go-message/mail"
)

// TestParseDateEquivalent checks that parseDate returns the same results as
// net/mail.ParseDate.
func TestParseDateEquivalent(t *testing.T) {
	dates := []string{
		// Common shapes (fast path)
		"Fri, 29 Nov 2024 23:59:59 +0000",
		"Mon, 7 Feb 1994 21:52:25 -0800",
		"Thu, 05 Dec 2024 07:15:02 -0500",
		"Tue, 3 Dec 2024 09:01:44 +0100",
		"Wed, 4 Dec 2024 10:00:00 +0800 (CST)",
		"Wed, 04 Dec 2024 10:00:00 +0800 (CST)",
		"Wed, 4 Dec 2024 10:00:00 +0800",
		"4 Dec 2024 10:00:00 +0800",
		"04 Dec 2024 10:00:00 +0800",
		"31 Dec 2024 10:00:00 +0800",
		"Wed, 4 Dec 2024 10:00:00 -0000",
		"Wed, 4 Dec 2024 10:00:00 +1400",
		"Wed, 4 Dec 2024 10:00:00 +0800 ",
		"Wed, 4 Dec 2024 10:00:00 +0800  (CST)  ",
		"Wed, 4 Dec 2024 10:00:00 +0800 (CST) (PST)",
		"Wed, 4 Dec 2024 10:00:00 +0800 (a(b)c)",
		"Wed, 4 Dec 2024 10:00:00 +0800 (a\\)b)",
		"Wed, 4 Dec 2024 10:00:00 +0800\t(CST)",
		"wed, 4 dec 2024 10:00:00 +0800",
		"WED, 4 DEC 2024 10:00:00 +0800",
		"1 Jan 2001 00:00:00 +0000",
		"Mon, 1 Jan 2001 00:00:00 +0000",
		// Unusual shapes (fallback)
		"4 Dec 2024 10:00:00 UT",
		"4 Dec 2024 10:00:00 GMT",
		"4 Dec 2024 10:00:00 Z",
		"4 Dec 2024 10:00:00 PST",
		"Wed, 4 Dec 24 10:00:00 +0800",
		"Wed, 4 Dec 2024 10:00 +0800",
		"Wed,  4 Dec 2024 10:00:00 +0800",
		"Wed, 4  Dec 2024 10:00:00 +0800",
		"Wed, 4 Dec 2024  10:00:00 +0800",
		"Wed, 4 Dec 2024 10:00:00  +0800",
		"Thursday, 4 Dec 2024 10:00:00 +0800",
		"Wed, 4 Dec 2024 10:00:00 +0800 xyz",
		"Wed, 4 Dec 2024 10:00:00 +0800 (unclosed",
		"Wed, 4 Dec 2024 (x) 10:00:00 +0800",
		"(x) Wed, 4 Dec 2024 10:00:00 +0800",
		"Xyz, 4 Dec 2024 10:00:00 +0800",
		"Wed, 4 Xyz 2024 10:00:00 +0800",
		"Wed, 32 Dec 2024 10:00:00 +0800",
		"Wed, 4 Dec 20241 10:00:00 +0800",
		"Wed, 4 Dec 202 10:00:00 +0800",
		"Wed, 4 Dec 2024 100:00:00 +0800",
		"Wed, 4 Dec 2024 10:00:00 +080",
		"Wed, 4 Dec 2024 10:00:00 +08000",
		"Wed, 4 Dec 2024 10:00:00 +08:00",
		"Fri, 29 Nov 2024 23:59:60 +0000",
		"",
		"garbage",
		"NIL",
		"4",
		"Wed,",
		"Wed, 4",
	}
	for _, d := range dates {
		want, wantErr := netmail.ParseDate(d)
		got, gotErr := parseDate(d)
		if (gotErr == nil) != (wantErr == nil) {
			t.Errorf("parseDate(%q) err = %v, want %v", d, gotErr, wantErr)
			continue
		}
		if gotErr != nil {
			continue
		}
		if !got.Equal(want) {
			t.Errorf("parseDate(%q) = %v, want %v", d, got, want)
		}
		gotOff, wantOff := zoneOffsets(got), zoneOffsets(want)
		if gotOff != wantOff {
			t.Errorf("parseDate(%q) zone offset = %v, want %v", d, gotOff, wantOff)
		}
		if got.Location().String() != want.Location().String() {
			t.Errorf("parseDate(%q) location = %q, want %q", d, got.Location(), want.Location())
		}
	}
}

func zoneOffsets(t time.Time) int {
	_, off := t.Zone()
	return off
}

// TestParseMsgIDEquivalent checks that parseMsgID and parseMsgIDList return
// the same results as go-message's header parser.
func TestParseMsgIDEquivalent(t *testing.T) {
	ids := []string{
		"<a0@x>",
		"<m1.1207@mx.example>",
		" <a@b> ",
		"\t<a@b>\t",
		"<a@b> <c@d>",
		"<a@b><c@d>",
		"<a@b>  <c@d>   <e@f>",
		"<a.b.c@d.e.f>",
		"<a!#$%&'*+-/=?^_`{|}~z@b>",
		"<a@[1.2.3.4]>",
		"(comment) <a@b>",
		"<a@b> (comment)",
		"<a@b> junk",
		"<@b>",
		"<a@>",
		"<>",
		"<a@b@c>",
		"<a>b@c>",
		"a@b",
		"<a@b",
		"a@b>",
		"<ünïcödé@b>",
		"<a b@c>",
		"",
		" ",
		"NIL",
		"<a@b>\r\n",
		"<verylongidwithmanysegments.thatkeepsgoing.andgoing@host.subdomain.example.org>",
	}
	for _, s := range ids {
		var h mail.Header
		h.Set("Message-Id", s)
		want, wantErr := h.MessageID()
		got, gotErr := parseMsgID(s)
		if (gotErr == nil) != (wantErr == nil) {
			t.Errorf("parseMsgID(%q) err = %v, want %v", s, gotErr, wantErr)
		} else if got != want {
			t.Errorf("parseMsgID(%q) = %q, want %q", s, got, want)
		}

		h.Set("In-Reply-To", s)
		wantList, wantListErr := h.MsgIDList("In-Reply-To")
		gotList, gotListErr := parseMsgIDList(s)
		if (gotListErr == nil) != (wantListErr == nil) {
			t.Errorf("parseMsgIDList(%q) err = %v, want %v", s, gotListErr, wantListErr)
		} else if !reflect.DeepEqual(gotList, wantList) {
			t.Errorf("parseMsgIDList(%q) = %q, want %q", s, gotList, wantList)
		}
	}
}
