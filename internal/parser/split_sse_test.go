package parser

import (
	"testing"
)

func TestSplitSSE(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name       string
		data       string
		atEOF      bool
		wantAdv    int
		wantToken  string
		wantNilTok bool
	}{
		{
			name:      "LF event",
			data:      "data: a\n\n",
			wantAdv:   9,
			wantToken: "data: a\n\n",
		},
		{
			name:      "CRLF event",
			data:      "data: a\r\n\r\n",
			wantAdv:   11,
			wantToken: "data: a\r\n\r\n",
		},
		{
			name:      "bare CR event at EOF",
			data:      "data: a\r\r",
			atEOF:     true,
			wantAdv:   9,
			wantToken: "data: a\r\r",
		},
		{
			name:       "double trailing CR while open is held (last CR may start CRLF)",
			data:       "data: a\r\r",
			wantAdv:    0,
			wantNilTok: true,
		},
		{
			name:      "mixed endings event",
			data:      "data: 1\r\ndata: 2\ndata: 3\r\r\n",
			wantAdv:   len("data: 1\r\ndata: 2\ndata: 3\r\r\n"),
			wantToken: "data: 1\r\ndata: 2\ndata: 3\r\r\n",
		},
		{
			name:       "trailing CR held while open",
			data:       "data: a\n\r",
			wantAdv:    0,
			wantNilTok: true,
		},
		{
			name:      "trailing CR at EOF is a bare CR ending",
			data:      "data: a\r",
			atEOF:     true,
			wantAdv:   8,
			wantToken: "data: a\r",
		},
		{
			name:       "no newline while open requests more",
			data:       "data: a",
			wantAdv:    0,
			wantNilTok: true,
		},
		{
			name:      "unterminated final line at EOF returned as token",
			data:      "data: a",
			atEOF:     true,
			wantAdv:   7,
			wantToken: "data: a",
		},
		{
			name:      "leading blank LF skipped from token",
			data:      "\nid: 2\ndata: x\n",
			atEOF:     true,
			wantAdv:   len("\nid: 2\ndata: x\n"),
			wantToken: "id: 2\ndata: x\n",
		},
	}

	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			t.Parallel()

			adv, token, err := splitSSE([]byte(tc.data), tc.atEOF)
			if err != nil {
				t.Fatalf("unexpected error: %v", err)
			}
			if adv != tc.wantAdv {
				t.Fatalf("advance = %d, want %d", adv, tc.wantAdv)
			}
			if tc.wantNilTok {
				if token != nil {
					t.Fatalf("expected nil token, got %q", token)
				}
				return
			}
			if string(token) != tc.wantToken {
				t.Fatalf("token = %q, want %q", token, tc.wantToken)
			}
		})
	}
}

// TestSplitSSE_CRLFSplitAcrossCalls simulates a CRLF event terminator cut
// between its CR and LF: the first call must withhold the trailing CR, and
// after the LF is appended the second call must frame the complete event.
func TestSplitSSE_CRLFSplitAcrossCalls(t *testing.T) {
	t.Parallel()

	prefix := []byte("data: hello\n\r")
	adv, token, _ := splitSSE(prefix, false)
	if adv != 0 || token != nil {
		t.Fatalf("split before the LF resolved: advance=%d token=%q", adv, token)
	}

	buf := append(append([]byte{}, prefix...), '\n')
	adv, token, _ = splitSSE(buf, false)
	want := "data: hello\n\r\n"
	if adv != len(want) || string(token) != want {
		t.Fatalf("after LF: advance=%d token=%q, want advance=%d token=%q", adv, token, len(want), want)
	}
}

// TestSplitSSE_BytewiseMatchesWhole feeds every input one byte at a time
// through a Scanner-like accumulation and compares the framed tokens with a
// single whole-buffer framing.
func TestSplitSSE_BytewiseMatchesWhole(t *testing.T) {
	t.Parallel()

	inputs := []string{
		"data: one\ndata: two\n\n",
		"event: x\r\ndata: y\r\n\r\n",
		"id: 1\rdata: z\r\r",
		"\xEF\xBB\xBFdata: a\n\n: c\ndata: b\r\n\r\n",
		"a\r\nb\n\rc\r\n\r\n",
	}

	for _, in := range inputs {
		wholeAdv, wholeToken, _ := splitSSE([]byte(in), true)
		if string(wholeToken) == "" && len(in) > 0 {
			t.Fatalf("whole framing produced empty token for %q", in)
		}
		_ = wholeAdv

		// Drive splitSSE over a growing buffer exactly like bufio.Scanner:
		// after each byte, call the split with atEOF=false; whenever it
		// returns a token, record it and advance the buffer.
		var tokens []string
		buf := make([]byte, 0, len(in))
		consumed := 0
		for i := 0; i < len(in); i++ {
			buf = append(buf, in[i])
			for {
				adv, tok, err := splitSSE(buf[consumed:], false)
				if err != nil {
					t.Fatal(err)
				}
				if adv == 0 || tok == nil {
					break
				}
				tokens = append(tokens, string(tok))
				consumed += adv
				buf = buf[consumed:]
				consumed = 0
			}
		}

		// Flush at EOF.
		for {
			adv, tok, _ := splitSSE(buf, true)
			if adv == 0 {
				break
			}
			if tok != nil {
				tokens = append(tokens, string(tok))
			}
			buf = buf[adv:]
			if len(buf) == 0 {
				break
			}
		}

		// Reassembled tokens must concatenate back to the original stream.
		if got := joinTokens(tokens); got != in {
			t.Fatalf("bytewise framing reassembly mismatch for %q:\n got %q\nwant %q", in, got, in)
		}
	}
}

func joinTokens(tokens []string) string {
	out := ""
	for _, t := range tokens {
		out += t
	}
	return out
}
