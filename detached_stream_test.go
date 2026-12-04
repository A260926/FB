/*-
 * Copyright 2014 Square Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

package jose

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/ed25519"
	"crypto/elliptic"
	"crypto/hmac"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"encoding/base64"
	"errors"
	"fmt"
	"io"
	"runtime"
	"strings"
	"sync"
	"testing"
)

// streamHMACKey is a 256-bit HMAC key (same value as used by TestSignerB64 so
// the RFC 7797 test vector below lines up with the existing test suite).
var streamHMACKey = []byte{
	0x03, 0x23, 0x35, 0x4b, 0x2b, 0x0f, 0xa5, 0xbc, 0x83, 0x7e, 0x06, 0x65, 0x77, 0x7b, 0xa6, 0x8f,
	0x5a, 0xb3, 0x28, 0xe6, 0xf0, 0x54, 0xc9, 0x28, 0xa9, 0x0f, 0x84, 0xb2, 0xd2, 0x50, 0x2e, 0xbf,
	0xd3, 0xfb, 0x5a, 0x92, 0xd2, 0x06, 0x47, 0xef, 0x96, 0x8a, 0xb4, 0xc3, 0x77, 0x62, 0x3d, 0x22,
	0x3d, 0x2e, 0x21, 0x72, 0x05, 0x2e, 0x4f, 0x08, 0xc0, 0xcd, 0x9a, 0xf5, 0x67, 0xd0, 0x80, 0xa3,
}

var (
	streamRSAKey     *rsa.PrivateKey
	streamRSAKeyOnce sync.Once
	streamECKey      *ecdsa.PrivateKey
	streamECKeyOnce  sync.Once
)

func streamTestRSAKey(t *testing.T) *rsa.PrivateKey {
	t.Helper()
	streamRSAKeyOnce.Do(func() {
		k, err := rsa.GenerateKey(rand.Reader, 2048)
		if err != nil {
			panic(fmt.Sprintf("go-jose test: cannot generate RSA key: %v", err))
		}
		streamRSAKey = k
	})
	return streamRSAKey
}

func streamTestECKey(t *testing.T) *ecdsa.PrivateKey {
	t.Helper()
	streamECKeyOnce.Do(func() {
		k, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
		if err != nil {
			panic(fmt.Sprintf("go-jose test: cannot generate ECDSA key: %v", err))
		}
		streamECKey = k
	})
	return streamECKey
}

// streamTestPayload returns a deterministic pseudo-random payload of the
// given size. The generator emits every byte value, so the result exercises
// arbitrary binary data (including '.', 0x00 and 0xff).
func streamTestPayload(size int) []byte {
	b := make([]byte, size)
	x := uint32(0x9e3779b9)
	for i := range b {
		x ^= x << 13
		x ^= x >> 17
		x ^= x << 5
		b[i] = byte(x)
	}
	return b
}

// countingReader records how many times and how many bytes were read.
type countingReader struct {
	r     io.Reader
	reads int
	n     int64
}

func (c *countingReader) Read(p []byte) (int, error) {
	n, err := c.r.Read(p)
	c.reads++
	c.n += int64(n)
	return n, err
}

// oneByteReader returns at most one byte per Read call.
type oneByteReader struct {
	r io.Reader
}

func (o *oneByteReader) Read(p []byte) (int, error) {
	if len(p) > 1 {
		p = p[:1]
	}
	return o.r.Read(p)
}

// mixedChunkReader returns chunks of varying, cycling sizes.
type mixedChunkReader struct {
	r     io.Reader
	sizes []int
	i     int
}

func (m *mixedChunkReader) Read(p []byte) (int, error) {
	size := m.sizes[m.i%len(m.sizes)]
	m.i++
	if len(p) > size {
		p = p[:size]
	}
	return m.r.Read(p)
}

// eofWithDataReader returns io.EOF together with the final data chunk, as
// some io.Reader implementations do.
type eofWithDataReader struct {
	data  []byte
	chunk int
	pos   int
}

func (e *eofWithDataReader) Read(p []byte) (int, error) {
	if e.pos >= len(e.data) {
		return 0, io.EOF
	}
	n := e.chunk
	if rem := len(e.data) - e.pos; rem < n {
		n = rem
	}
	if len(p) < n {
		n = len(p)
	}
	copy(p, e.data[e.pos:e.pos+n])
	e.pos += n
	if e.pos == len(e.data) {
		return n, io.EOF
	}
	return n, nil
}

// failAfterReader returns err once remaining bytes have been delivered.
type failAfterReader struct {
	r         io.Reader
	remaining int64
	err       error
}

func (f *failAfterReader) Read(p []byte) (int, error) {
	if f.remaining <= 0 {
		return 0, f.err
	}
	if int64(len(p)) > f.remaining {
		p = p[:f.remaining]
	}
	n, err := f.r.Read(p)
	f.remaining -= int64(n)
	return n, err
}

// dataWithErrorReader delivers its data and a non-EOF error in a single Read.
type dataWithErrorReader struct {
	data []byte
	err  error
	done bool
}

func (d *dataWithErrorReader) Read(p []byte) (int, error) {
	if d.done {
		return 0, d.err
	}
	d.done = true
	n := copy(p, d.data)
	return n, d.err
}

// cancelAfterReader cancels the context once remaining bytes were read.
type cancelAfterReader struct {
	r         io.Reader
	remaining int64
	cancel    context.CancelFunc
}

func (c *cancelAfterReader) Read(p []byte) (int, error) {
	if c.remaining <= 0 {
		c.cancel()
		return 0, nil
	}
	if int64(len(p)) > c.remaining {
		p = p[:c.remaining]
	}
	n, err := c.r.Read(p)
	c.remaining -= int64(n)
	if c.remaining <= 0 {
		c.cancel()
	}
	return n, err
}

// streamPayloadReaders builds factories for the reader shapes under test.
func streamPayloadReaders(data []byte) map[string]func() io.Reader {
	return map[string]func() io.Reader{
		"full":    func() io.Reader { return bytes.NewReader(data) },
		"onebyte": func() io.Reader { return &oneByteReader{r: bytes.NewReader(data)} },
		"mixed": func() io.Reader {
			return &mixedChunkReader{r: bytes.NewReader(data), sizes: []int{1, 2, 3, 5, 8, 13, 21, 64, 999, 4096}}
		},
		"eofwithdata": func() io.Reader { return &eofWithDataReader{data: data, chunk: 7} },
	}
}

type detachedStreamAlgSpec struct {
	name          string
	alg           SignatureAlgorithm
	signKey       interface{}
	verifyKey     interface{}
	deterministic bool // signature bytes are reproducible (not true for ECDSA)
}

func detachedStreamAlgs(t *testing.T) []detachedStreamAlgSpec {
	t.Helper()
	rsaKey := streamTestRSAKey(t)
	ecKey := streamTestECKey(t)
	return []detachedStreamAlgSpec{
		{"RS256", RS256, rsaKey, &rsaKey.PublicKey, true},
		{"ES256", ES256, ecKey, &ecKey.PublicKey, false},
		{"HS256", HS256, streamHMACKey, streamHMACKey, true},
	}
}

func detachedStreamSigner(t *testing.T, alg SignatureAlgorithm, key interface{}, b64 bool) Signer {
	t.Helper()
	opts := new(SignerOptions)
	opts.WithType("JWT")
	opts.WithContentType("test/stream")
	if !b64 {
		opts.WithBase64(false)
	}
	signer, err := NewSigner(SigningKey{Algorithm: alg, Key: key}, opts)
	if err != nil {
		t.Fatalf("NewSigner(%s): %v", alg, err)
	}
	return signer
}

// TestDetachedStreamRoundTrip cross-validates the streaming sign/verify entry
// points against the existing byte-slice API for all supported algorithm and
// payload-encoding combinations, over a variety of payload shapes and reader
// behaviors.
func TestDetachedStreamRoundTrip(t *testing.T) {
	ctx := context.Background()

	payloads := map[string][]byte{
		"empty":  {},
		"one":    []byte("a"),
		"two":    []byte("ab"),
		"three":  []byte("abc"),
		"binary": streamTestPayload(4096), // arbitrary binary, includes 0x00, 0xff and '.'
		"dotted": []byte("$.02 ... and more dots ... ..."),
	}

	for _, spec := range detachedStreamAlgs(t) {
		for _, b64 := range []bool{true, false} {
			signer := detachedStreamSigner(t, spec.alg, spec.signKey, b64)
			algs := []SignatureAlgorithm{spec.alg}

			for pname, payload := range payloads {
				for rname, mk := range streamPayloadReaders(payload) {
					name := fmt.Sprintf("%s/b64=%v/%s/%s", spec.name, b64, pname, rname)
					t.Run(name, func(t *testing.T) {
						// Sign with the streaming API.
						detached, err := SignDetachedStream(ctx, signer, mk())
						if err != nil {
							t.Fatalf("SignDetachedStream: %v", err)
						}
						if parts := strings.Split(detached, "."); len(parts) != 3 || parts[1] != "" {
							t.Fatalf("not a detached compact serialization: %q", detached)
						}

						// Verify with the byte-slice API (cross-check).
						obj, err := ParseDetached(detached, payload, algs)
						if err != nil {
							t.Fatalf("ParseDetached: %v", err)
						}
						out, err := obj.Verify(spec.verifyKey)
						if err != nil {
							t.Fatalf("byte-slice Verify of stream signature: %v", err)
						}
						if !bytes.Equal(out, payload) {
							t.Fatalf("payload mismatch: got %d bytes, want %d", len(out), len(payload))
						}

						// Sign with the byte-slice API.
						byteObj, err := signer.Sign(payload)
						if err != nil {
							t.Fatalf("byte-slice Sign: %v", err)
						}
						byteDetached, err := byteObj.DetachedCompactSerialize()
						if err != nil {
							t.Fatalf("DetachedCompactSerialize: %v", err)
						}

						// Verify the byte-slice signature with the streaming API.
						n, err := VerifyDetachedStream(ctx, byteDetached, mk(), spec.verifyKey, algs)
						if err != nil {
							t.Fatalf("VerifyDetachedStream of byte-slice signature: %v", err)
						}
						if n != int64(len(payload)) {
							t.Fatalf("VerifyDetachedStream read %d bytes, want %d", n, len(payload))
						}

						// Verify the streaming signature with the streaming API.
						n, err = VerifyDetachedStream(ctx, detached, mk(), spec.verifyKey, algs)
						if err != nil {
							t.Fatalf("VerifyDetachedStream of stream signature: %v", err)
						}
						if n != int64(len(payload)) {
							t.Fatalf("VerifyDetachedStream read %d bytes, want %d", n, len(payload))
						}

						if spec.deterministic && detached != byteDetached {
							t.Fatalf("deterministic signatures differ:\nstream: %s\nbytes:  %s", detached, byteDetached)
						}
						// ES256 signatures are randomized: byte equality is not
						// required, only cross-verification (done above).
					})
				}
			}
		}
	}
}

// TestDetachedStreamLargePayload streams a 64 MiB payload through both entry
// points and cross-checks against the byte-slice API, proving that inputs of
// that size work and (via TestDetachedStreamMemoryBound) do not have to be
// buffered by the library.
func TestDetachedStreamLargePayload(t *testing.T) {
	ctx := context.Background()
	payload := streamTestPayload(64 << 20)

	for _, spec := range detachedStreamAlgs(t) {
		for _, b64 := range []bool{true, false} {
			signer := detachedStreamSigner(t, spec.alg, spec.signKey, b64)
			algs := []SignatureAlgorithm{spec.alg}
			name := fmt.Sprintf("%s/b64=%v", spec.name, b64)

			t.Run(name, func(t *testing.T) {
				detached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
				if err != nil {
					t.Fatalf("SignDetachedStream: %v", err)
				}

				// Byte-slice API verifies the streaming signature.
				obj, err := ParseDetached(detached, payload, algs)
				if err != nil {
					t.Fatalf("ParseDetached: %v", err)
				}
				if err := obj.DetachedVerify(payload, spec.verifyKey); err != nil {
					t.Fatalf("byte-slice DetachedVerify of stream signature: %v", err)
				}

				// Streaming API verifies the byte-slice signature.
				byteObj, err := signer.Sign(payload)
				if err != nil {
					t.Fatalf("byte-slice Sign: %v", err)
				}
				byteDetached, err := byteObj.DetachedCompactSerialize()
				if err != nil {
					t.Fatalf("DetachedCompactSerialize: %v", err)
				}
				n, err := VerifyDetachedStream(ctx, byteDetached, bytes.NewReader(payload), spec.verifyKey, algs)
				if err != nil {
					t.Fatalf("VerifyDetachedStream of byte-slice signature: %v", err)
				}
				if n != int64(len(payload)) {
					t.Fatalf("VerifyDetachedStream read %d bytes, want %d", n, len(payload))
				}

				// Streaming API verifies its own signature, reading in mixed chunks.
				mixed := &mixedChunkReader{r: bytes.NewReader(payload), sizes: []int{49152, 3, 65536, 1, 2, 1000003}}
				n, err = VerifyDetachedStream(ctx, detached, mixed, spec.verifyKey, algs)
				if err != nil {
					t.Fatalf("VerifyDetachedStream of stream signature: %v", err)
				}
				if n != int64(len(payload)) {
					t.Fatalf("VerifyDetachedStream read %d bytes, want %d", n, len(payload))
				}

				if spec.deterministic && detached != byteDetached {
					t.Fatalf("deterministic signatures differ")
				}
			})
		}
	}

	// One byte at a time over a 1 MiB payload: exercises the base64 remainder
	// carrying path heavily.
	t.Run("HS256/onebyte-1MiB", func(t *testing.T) {
		payload1m := payload[:1<<20]
		signer := detachedStreamSigner(t, HS256, streamHMACKey, true)
		detached, err := SignDetachedStream(ctx, signer, &oneByteReader{r: bytes.NewReader(payload1m)})
		if err != nil {
			t.Fatalf("SignDetachedStream: %v", err)
		}
		n, err := VerifyDetachedStream(ctx, detached, &oneByteReader{r: bytes.NewReader(payload1m)}, streamHMACKey, []SignatureAlgorithm{HS256})
		if err != nil {
			t.Fatalf("VerifyDetachedStream: %v", err)
		}
		if n != int64(len(payload1m)) {
			t.Fatalf("read %d bytes, want %d", n, len(payload1m))
		}
		obj, err := ParseDetached(detached, payload1m, []SignatureAlgorithm{HS256})
		if err != nil {
			t.Fatalf("ParseDetached: %v", err)
		}
		if err := obj.DetachedVerify(payload1m, streamHMACKey); err != nil {
			t.Fatalf("byte-slice DetachedVerify: %v", err)
		}
	})
}

// TestDetachedStreamRFC7797Vector checks interoperability with the RFC 7797
// Appendix A.3 style vector also used by TestSignerB64, in detached form.
func TestDetachedStreamRFC7797Vector(t *testing.T) {
	ctx := context.Background()
	payload := []byte("$.02")

	// The attached compact serialization from TestSignerB64 with the payload
	// part removed (detached form).
	const detached = "eyJhbGciOiJIUzI1NiIsImI2NCI6ZmFsc2UsImNyaXQiOlsiYjY0Il19..A5dxf2s96_n5FLueVuW1Z_vh161FwXZC4YLPff6dmDY"

	n, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256})
	if err != nil {
		t.Fatalf("VerifyDetachedStream of RFC 7797 vector: %v", err)
	}
	if n != int64(len(payload)) {
		t.Fatalf("read %d bytes, want %d", n, len(payload))
	}

	// Streaming sign must reproduce the vector byte-for-byte (HS256 is
	// deterministic), and so must the byte-slice API.
	opts := new(SignerOptions)
	opts.WithBase64(false)
	signer, err := NewSigner(SigningKey{Algorithm: HS256, Key: streamHMACKey}, opts)
	if err != nil {
		t.Fatal(err)
	}
	got, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	if err != nil {
		t.Fatalf("SignDetachedStream: %v", err)
	}
	if got != detached {
		t.Fatalf("stream signature mismatch:\ngot:  %s\nwant: %s", got, detached)
	}
	obj, err := signer.Sign(payload)
	if err != nil {
		t.Fatal(err)
	}
	byteDetached, err := obj.DetachedCompactSerialize()
	if err != nil {
		t.Fatal(err)
	}
	if byteDetached != detached {
		t.Fatalf("byte-slice signature mismatch:\ngot:  %s\nwant: %s", byteDetached, detached)
	}

	// Leading/trailing whitespace around the compact serialization is
	// tolerated, as with ParseDetached.
	if _, err := VerifyDetachedStream(ctx, " \n"+detached+"\n", bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil {
		t.Fatalf("VerifyDetachedStream with whitespace: %v", err)
	}
}

// TestDetachedStreamRawProtectedHeader proves that verification uses the raw,
// received encoding of the protected header as the signing input prefix
// instead of re-serializing it: the header below is valid JSON but not in the
// canonical form go-jose would produce.
func TestDetachedStreamRawProtectedHeader(t *testing.T) {
	ctx := context.Background()
	payload := []byte("payload signed with a non-canonical protected header")

	// Non-canonical: spaces and a key order go-jose would never serialize.
	protectedJSON := `{ "crit":["b64"],  "b64":false,	"alg":"HS256" }`
	prefix := base64.RawURLEncoding.EncodeToString([]byte(protectedJSON)) + "."

	mac := hmac.New(sha256.New, streamHMACKey)
	mac.Write([]byte(prefix))
	mac.Write(payload)
	detached := prefix + "." + base64.RawURLEncoding.EncodeToString(mac.Sum(nil))

	n, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256})
	if err != nil {
		t.Fatalf("VerifyDetachedStream with raw protected header: %v", err)
	}
	if n != int64(len(payload)) {
		t.Fatalf("read %d bytes, want %d", n, len(payload))
	}

	// The byte-slice API agrees.
	obj, err := ParseDetached(detached, payload, []SignatureAlgorithm{HS256})
	if err != nil {
		t.Fatalf("ParseDetached: %v", err)
	}
	if err := obj.DetachedVerify(payload, streamHMACKey); err != nil {
		t.Fatalf("byte-slice DetachedVerify: %v", err)
	}
}

// TestDetachedStreamVerifyRejectsBeforeReadingPayload proves, with a counting
// reader, that all header- and key-related rejections happen before a single
// payload byte is consumed.
func TestDetachedStreamVerifyRejectsBeforeReadingPayload(t *testing.T) {
	ctx := context.Background()
	payload := []byte("payload that must not be read on rejection")

	signer := detachedStreamSigner(t, HS256, streamHMACKey, true)
	validDetached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	if err != nil {
		t.Fatal(err)
	}
	attachedObj, err := signer.Sign(payload)
	if err != nil {
		t.Fatal(err)
	}
	attached, err := attachedObj.CompactSerialize()
	if err != nil {
		t.Fatal(err)
	}

	// A detached EdDSA signature (streaming verification is not supported for
	// EdDSA, and this must be detected before any payload read).
	_, edPriv, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	edSigner, err := NewSigner(SigningKey{Algorithm: EdDSA, Key: edPriv}, nil)
	if err != nil {
		t.Fatal(err)
	}
	edObj, err := edSigner.Sign(payload)
	if err != nil {
		t.Fatal(err)
	}
	edDetached, err := edObj.DetachedCompactSerialize()
	if err != nil {
		t.Fatal(err)
	}

	// A detached signature whose protected header carries an unknown critical
	// extension.
	critProtected := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"HS256","crit":["unknown"],"unknown":true}`))
	critDetached := critProtected + ".." + base64.RawURLEncoding.EncodeToString(make([]byte, 32))

	// A detached signature with a large (~1 MiB) protected header whose
	// algorithm is not allowed.
	bigHeaderSigner, err := NewSigner(SigningKey{Algorithm: HS256, Key: streamHMACKey},
		new(SignerOptions).WithHeader("pad", strings.Repeat("x", 1<<20)))
	if err != nil {
		t.Fatal(err)
	}
	bigHeaderObj, err := bigHeaderSigner.Sign(payload)
	if err != nil {
		t.Fatal(err)
	}
	bigHeaderDetached, err := bigHeaderObj.DetachedCompactSerialize()
	if err != nil {
		t.Fatal(err)
	}

	cancelledCtx, cancel := context.WithCancel(ctx)
	cancel()

	cases := []struct {
		name    string
		ctx     context.Context
		sig     string
		key     interface{}
		algs    []SignatureAlgorithm
		wantErr error // matched with errors.Is, if non-nil
		wantAs  bool  // expect *ErrUnexpectedSignatureAlgorithm
	}{
		{"algorithm-not-allowed", ctx, validDetached, streamHMACKey, []SignatureAlgorithm{RS256}, nil, true},
		{"no-algorithms", ctx, validDetached, streamHMACKey, nil, nil, false},
		{"unknown-critical-header", ctx, critDetached, streamHMACKey, []SignatureAlgorithm{HS256}, ErrUnsupportedCriticalHeader, false},
		{"payload-not-detached", ctx, attached, streamHMACKey, []SignatureAlgorithm{HS256}, nil, false},
		{"malformed-two-parts", ctx, "abc.def", streamHMACKey, []SignatureAlgorithm{HS256}, nil, false},
		{"malformed-four-parts", ctx, "a.b.c.d", streamHMACKey, []SignatureAlgorithm{HS256}, nil, false},
		{"bad-key-type", ctx, validDetached, 12345, []SignatureAlgorithm{HS256}, ErrUnsupportedKeyType, false},
		{"eddsa-not-streamable", ctx, edDetached, edPriv.Public(), []SignatureAlgorithm{EdDSA}, ErrUnsupportedAlgorithm, false},
		{"cancelled-context", cancelledCtx, validDetached, streamHMACKey, []SignatureAlgorithm{HS256}, context.Canceled, false},
		{"oversized-header-rejected", ctx, bigHeaderDetached, streamHMACKey, []SignatureAlgorithm{RS256}, nil, true},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			c := tc.ctx
			if c == nil {
				c = ctx
			}
			cr := &countingReader{r: bytes.NewReader(payload)}
			n, err := VerifyDetachedStream(c, tc.sig, cr, tc.key, tc.algs)
			if err == nil {
				t.Fatalf("expected error, got success (read %d bytes)", n)
			}
			if tc.wantErr != nil && !errors.Is(err, tc.wantErr) {
				t.Fatalf("error %v does not wrap %v", err, tc.wantErr)
			}
			if tc.wantAs {
				var ua *ErrUnexpectedSignatureAlgorithm
				if !errors.As(err, &ua) {
					t.Fatalf("error %v is not ErrUnexpectedSignatureAlgorithm", err)
				}
			}
			if cr.reads != 0 || cr.n != 0 {
				t.Fatalf("payload was read before rejection: %d reads, %d bytes", cr.reads, cr.n)
			}
			if n != 0 {
				t.Fatalf("reported %d bytes read, want 0", n)
			}
		})
	}

	// Positive controls: the same reader must be consumed on success, also
	// for the oversized-header signature when the algorithm is allowed.
	t.Run("valid-signature-reads-payload", func(t *testing.T) {
		cr := &countingReader{r: bytes.NewReader(payload)}
		n, err := VerifyDetachedStream(ctx, validDetached, cr, streamHMACKey, []SignatureAlgorithm{HS256})
		if err != nil {
			t.Fatalf("VerifyDetachedStream: %v", err)
		}
		if cr.reads == 0 || n != int64(len(payload)) {
			t.Fatalf("expected payload to be read: %d reads, %d bytes", cr.reads, n)
		}
	})
	t.Run("oversized-header-accepted", func(t *testing.T) {
		cr := &countingReader{r: bytes.NewReader(payload)}
		n, err := VerifyDetachedStream(ctx, bigHeaderDetached, cr, streamHMACKey, []SignatureAlgorithm{HS256})
		if err != nil {
			t.Fatalf("VerifyDetachedStream: %v", err)
		}
		if n != int64(len(payload)) {
			t.Fatalf("read %d bytes, want %d", n, len(payload))
		}
	})
}

// TestDetachedStreamReadErrors checks that payload read errors are propagated
// traceably (errors.Is) and never reported as signature mismatches.
func TestDetachedStreamReadErrors(t *testing.T) {
	ctx := context.Background()
	errBoom := errors.New("boom read failure")
	payload := streamTestPayload(1 << 20)

	for _, b64 := range []bool{true, false} {
		t.Run(fmt.Sprintf("b64=%v", b64), func(t *testing.T) {
			signer := detachedStreamSigner(t, HS256, streamHMACKey, b64)
			detached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
			if err != nil {
				t.Fatal(err)
			}

			// Sign path: read error surfaces as-is.
			_, err = SignDetachedStream(ctx, signer, &failAfterReader{r: bytes.NewReader(payload), remaining: 1000, err: errBoom})
			if !errors.Is(err, errBoom) {
				t.Fatalf("sign: error %v does not wrap read error", err)
			}
			if errors.Is(err, ErrCryptoFailure) {
				t.Fatalf("sign: read error reported as crypto failure")
			}

			// Verify path: read error surfaces as-is, with the number of
			// bytes read before the failure.
			n, err := VerifyDetachedStream(ctx, detached, &failAfterReader{r: bytes.NewReader(payload), remaining: 1000, err: errBoom}, streamHMACKey, []SignatureAlgorithm{HS256})
			if !errors.Is(err, errBoom) {
				t.Fatalf("verify: error %v does not wrap read error", err)
			}
			if errors.Is(err, ErrCryptoFailure) {
				t.Fatalf("verify: read error reported as crypto failure")
			}
			if n != 1000 {
				t.Fatalf("verify: read %d bytes before error, want 1000", n)
			}

			// Data and error delivered by the same Read: the data is
			// processed first, then the error surfaces.
			n, err = VerifyDetachedStream(ctx, detached, &dataWithErrorReader{data: payload[:500], err: errBoom}, streamHMACKey, []SignatureAlgorithm{HS256})
			if !errors.Is(err, errBoom) {
				t.Fatalf("verify: error %v does not wrap read error", err)
			}
			if n != 500 {
				t.Fatalf("verify: read %d bytes before error, want 500", n)
			}
		})
	}
}

// TestDetachedStreamContextCancellation checks context handling: cancellation
// is observed before and after reads, and is reported traceably.
func TestDetachedStreamContextCancellation(t *testing.T) {
	ctx := context.Background()
	payload := streamTestPayload(1 << 20)
	signer := detachedStreamSigner(t, HS256, streamHMACKey, true)
	detached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	if err != nil {
		t.Fatal(err)
	}

	// Pre-cancelled context: no payload is read, on either entry point.
	t.Run("pre-cancelled", func(t *testing.T) {
		cctx, cancel := context.WithCancel(ctx)
		cancel()

		cr := &countingReader{r: bytes.NewReader(payload)}
		if _, err := SignDetachedStream(cctx, signer, cr); !errors.Is(err, context.Canceled) {
			t.Fatalf("sign: got %v, want context.Canceled", err)
		}
		if cr.reads != 0 {
			t.Fatalf("sign: payload read %d times despite cancellation", cr.reads)
		}

		cr = &countingReader{r: bytes.NewReader(payload)}
		if _, err := VerifyDetachedStream(cctx, detached, cr, streamHMACKey, []SignatureAlgorithm{HS256}); !errors.Is(err, context.Canceled) {
			t.Fatalf("verify: got %v, want context.Canceled", err)
		}
		if cr.reads != 0 {
			t.Fatalf("verify: payload read %d times despite cancellation", cr.reads)
		}
	})

	// Cancellation mid-stream.
	t.Run("mid-stream", func(t *testing.T) {
		vctx, cancel := context.WithCancel(ctx)
		defer cancel()
		n, err := VerifyDetachedStream(vctx, detached, &cancelAfterReader{r: bytes.NewReader(payload), remaining: 512, cancel: cancel}, streamHMACKey, []SignatureAlgorithm{HS256})
		if !errors.Is(err, context.Canceled) {
			t.Fatalf("verify: got %v, want context.Canceled", err)
		}
		if errors.Is(err, ErrCryptoFailure) {
			t.Fatalf("verify: cancellation reported as crypto failure")
		}
		if n != 512 {
			t.Fatalf("verify: read %d bytes before cancellation, want 512", n)
		}

		sctx, cancel2 := context.WithCancel(ctx)
		defer cancel2()
		_, err = SignDetachedStream(sctx, signer, &cancelAfterReader{r: bytes.NewReader(payload), remaining: 512, cancel: cancel2})
		if !errors.Is(err, context.Canceled) {
			t.Fatalf("sign: got %v, want context.Canceled", err)
		}
	})
}

// TestDetachedStreamVerifyFailures covers authentication failures: wrong
// keys, corrupted trailing signatures and tampered payloads must yield
// ErrCryptoFailure (after reading the full payload), not leak resources, and
// never be confused with read errors.
func TestDetachedStreamVerifyFailures(t *testing.T) {
	ctx := context.Background()
	payload := []byte("some payload that is signed and then tampered with")

	wrongHMACKey := make([]byte, 32)
	if _, err := rand.Read(wrongHMACKey); err != nil {
		t.Fatal(err)
	}
	wrongRSAKey, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	wrongECKey, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}

	for _, spec := range detachedStreamAlgs(t) {
		for _, b64 := range []bool{true, false} {
			t.Run(fmt.Sprintf("%s/b64=%v", spec.name, b64), func(t *testing.T) {
				signer := detachedStreamSigner(t, spec.alg, spec.signKey, b64)
				detached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
				if err != nil {
					t.Fatal(err)
				}
				algs := []SignatureAlgorithm{spec.alg}

				// Wrong key of the correct type: the full payload is read
				// before the signature check fails.
				var wrongKey interface{}
				switch spec.alg {
				case RS256:
					wrongKey = &wrongRSAKey.PublicKey
				case ES256:
					wrongKey = &wrongECKey.PublicKey
				default:
					wrongKey = wrongHMACKey
				}
				n, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), wrongKey, algs)
				if !errors.Is(err, ErrCryptoFailure) {
					t.Fatalf("wrong key: got %v, want ErrCryptoFailure", err)
				}
				if n != int64(len(payload)) {
					t.Fatalf("wrong key: read %d bytes, want %d", n, len(payload))
				}

				// Key of a mismatched type must also fail with
				// ErrCryptoFailure, however much of the payload was read.
				if _, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), wrongHMACKey, algs); !errors.Is(err, ErrCryptoFailure) {
					t.Fatalf("mismatched key type: got %v, want ErrCryptoFailure", err)
				}

				// Corrupted trailing signature (flip a base64url character,
				// keeping the encoding itself valid). The first character is
				// flipped because all of its bits are significant; flipping
				// the final character of an unpadded encoding could touch
				// only padding bits and decode to the same bytes.
				parts := strings.Split(detached, ".")
				sigChars := []byte(parts[2])
				if sigChars[0] == 'A' {
					sigChars[0] = 'B'
				} else {
					sigChars[0] = 'A'
				}
				corrupted := parts[0] + "." + parts[1] + "." + string(sigChars)
				n, err = VerifyDetachedStream(ctx, corrupted, bytes.NewReader(payload), spec.verifyKey, algs)
				if !errors.Is(err, ErrCryptoFailure) {
					t.Fatalf("corrupted signature: got %v, want ErrCryptoFailure", err)
				}
				if n != int64(len(payload)) {
					t.Fatalf("corrupted signature: read %d bytes, want %d", n, len(payload))
				}

				// Tampered payload.
				tampered := bytes.Clone(payload)
				tampered[0] ^= 0xff
				n, err = VerifyDetachedStream(ctx, detached, bytes.NewReader(tampered), spec.verifyKey, algs)
				if !errors.Is(err, ErrCryptoFailure) {
					t.Fatalf("tampered payload: got %v, want ErrCryptoFailure", err)
				}
				if n != int64(len(tampered)) {
					t.Fatalf("tampered payload: read %d bytes, want %d", n, len(tampered))
				}

				// Truncated signature encoding.
				truncated := detached[:len(detached)-4]
				if _, err = VerifyDetachedStream(ctx, truncated, bytes.NewReader(payload), spec.verifyKey, algs); err == nil {
					t.Fatalf("truncated signature: expected error")
				}
			})
		}
	}
}

// TestDetachedStreamSignErrors covers error paths of the streaming signer
// that must not touch the payload.
func TestDetachedStreamSignErrors(t *testing.T) {
	ctx := context.Background()
	payload := []byte("payload")

	// Nil payload reader.
	if _, err := SignDetachedStream(ctx, detachedStreamSigner(t, HS256, streamHMACKey, true), nil); err == nil {
		t.Fatalf("nil payload reader: expected error")
	}

	// A Signer not created by NewSigner/NewMultiSigner.
	if _, err := SignDetachedStream(ctx, fakeStreamSigner{}, bytes.NewReader(payload)); err == nil {
		t.Fatalf("foreign signer: expected error")
	}

	// Multi-recipient signers cannot produce a compact serialization.
	multi, err := NewMultiSigner([]SigningKey{
		{Algorithm: HS256, Key: streamHMACKey},
		{Algorithm: HS256, Key: streamHMACKey},
	}, nil)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := SignDetachedStream(ctx, multi, bytes.NewReader(payload)); !errors.Is(err, ErrNotSupported) {
		t.Fatalf("multi-recipient: got %v, want ErrNotSupported", err)
	}

	// EdDSA has no streaming backend; the payload must not be read.
	_, edPriv, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	edSigner, err := NewSigner(SigningKey{Algorithm: EdDSA, Key: edPriv}, nil)
	if err != nil {
		t.Fatal(err)
	}
	cr := &countingReader{r: bytes.NewReader(payload)}
	if _, err := SignDetachedStream(ctx, edSigner, cr); !errors.Is(err, ErrUnsupportedAlgorithm) {
		t.Fatalf("EdDSA: got %v, want ErrUnsupportedAlgorithm", err)
	}
	if cr.reads != 0 {
		t.Fatalf("EdDSA: payload read %d times before rejection", cr.reads)
	}

	// A nil context is treated like context.Background().
	got, err := SignDetachedStream(nil, detachedStreamSigner(t, HS256, streamHMACKey, true), bytes.NewReader(payload)) //nolint:staticcheck // intentional nil context
	if err != nil {
		t.Fatalf("nil context: %v", err)
	}
	if _, err := VerifyDetachedStream(nil, got, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil { //nolint:staticcheck // intentional nil context
		t.Fatalf("nil context verify: %v", err)
	}
}

type fakeStreamSigner struct{}

func (fakeStreamSigner) Sign(payload []byte) (*JSONWebSignature, error) {
	return nil, errors.New("fake signer")
}

func (fakeStreamSigner) Options() SignerOptions { return SignerOptions{} }

// TestDetachedStreamBase64Encoder unit-tests the streaming base64url encoder
// against the standard library encoding, with awkward sizes and chunkings
// that leave 1- and 2-byte remainders after every read.
func TestDetachedStreamBase64Encoder(t *testing.T) {
	sizes := []int{0, 1, 2, 3, 4, 5, 6, 7, 8, 100, 1023, 1024, 1025, streamRawChunk - 1, streamRawChunk, streamRawChunk + 1, 200000}
	chunks := []int{1, 2, 3, 5, 7, 4096, streamRawChunk}

	for _, size := range sizes {
		data := streamTestPayload(size)
		want := base64.RawURLEncoding.EncodeToString(data)
		for _, chunk := range chunks {
			pr := &payloadReader{ctx: context.Background(), r: &mixedChunkReader{r: bytes.NewReader(data), sizes: []int{chunk}}}
			enc := acquireB64Encoder(pr)
			got, err := io.ReadAll(enc)
			releaseB64Encoder(enc)
			if err != nil {
				t.Fatalf("size=%d chunk=%d: %v", size, chunk, err)
			}
			if string(got) != want {
				t.Fatalf("size=%d chunk=%d: encoding mismatch (got %d chars, want %d)", size, chunk, len(got), len(want))
			}
			if pr.n != int64(size) {
				t.Fatalf("size=%d chunk=%d: counted %d payload bytes", size, chunk, pr.n)
			}
		}

		// Underlying reader that returns EOF together with the final chunk.
		pr := &payloadReader{ctx: context.Background(), r: &eofWithDataReader{data: data, chunk: 5}}
		enc := acquireB64Encoder(pr)
		got, err := io.ReadAll(enc)
		releaseB64Encoder(enc)
		if err != nil {
			t.Fatalf("size=%d eofwithdata: %v", size, err)
		}
		if string(got) != want {
			t.Fatalf("size=%d eofwithdata: encoding mismatch", size)
		}
	}
}

// TestDetachedStreamMemoryBound records the extra memory used by the
// streaming entry points for a fixed large (64 MiB) input and asserts that it
// stays bounded by the fixed buffers (i.e. the payload is not buffered).
func TestDetachedStreamMemoryBound(t *testing.T) {
	ctx := context.Background()
	payload := streamTestPayload(64 << 20)
	signer := detachedStreamSigner(t, HS256, streamHMACKey, true)

	detached, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	if err != nil {
		t.Fatal(err)
	}

	// Warm up the encoder pool and other one-time allocations.
	for i := 0; i < 3; i++ {
		if _, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil {
			t.Fatal(err)
		}
		if _, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload)); err != nil {
			t.Fatal(err)
		}
	}

	measure := func(f func()) (totalAlloc uint64, heapDelta int64) {
		runtime.GC()
		var m1, m2 runtime.MemStats
		runtime.ReadMemStats(&m1)
		f()
		runtime.GC()
		runtime.ReadMemStats(&m2)
		return m2.TotalAlloc - m1.TotalAlloc, int64(m2.HeapInuse) - int64(m1.HeapInuse)
	}

	verifyAlloc, verifyHeap := measure(func() {
		if _, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil {
			t.Fatal(err)
		}
	})
	t.Logf("stream verify of 64 MiB payload: extra allocated = %d bytes, heap retained = %d bytes", verifyAlloc, verifyHeap)
	if verifyAlloc > 4<<20 {
		t.Errorf("stream verify of 64 MiB allocated %d extra bytes; payload must not be buffered", verifyAlloc)
	}

	signAlloc, signHeap := measure(func() {
		if _, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload)); err != nil {
			t.Fatal(err)
		}
	})
	t.Logf("stream sign of 64 MiB payload: extra allocated = %d bytes, heap retained = %d bytes", signAlloc, signHeap)
	if signAlloc > 4<<20 {
		t.Errorf("stream sign of 64 MiB allocated %d extra bytes; payload must not be buffered", signAlloc)
	}

	// Steady state: repeated operations must reuse the pooled buffers, so the
	// per-operation allocation stays small and constant.
	const reps = 8
	steadyAlloc, _ := measure(func() {
		for i := 0; i < reps; i++ {
			if _, err := VerifyDetachedStream(ctx, detached, bytes.NewReader(payload), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil {
				t.Fatal(err)
			}
		}
	})
	t.Logf("stream verify steady state: %d bytes per 64 MiB operation", steadyAlloc/reps)
	if perOp := steadyAlloc / reps; perOp > 100<<10 {
		t.Errorf("steady-state allocation of %d bytes per operation; buffers appear not to be reused", perOp)
	}

	// Contrast with the byte-slice API on a smaller input, to document the
	// difference in memory behavior.
	small := payload[:8<<20]
	smallDetached, err := SignDetachedStream(ctx, signer, bytes.NewReader(small))
	if err != nil {
		t.Fatal(err)
	}
	byteAlloc, _ := measure(func() {
		obj, err := ParseDetached(smallDetached, small, []SignatureAlgorithm{HS256})
		if err != nil {
			t.Fatal(err)
		}
		if err := obj.DetachedVerify(small, streamHMACKey); err != nil {
			t.Fatal(err)
		}
	})
	streamSmallAlloc, _ := measure(func() {
		if _, err := VerifyDetachedStream(ctx, smallDetached, bytes.NewReader(small), streamHMACKey, []SignatureAlgorithm{HS256}); err != nil {
			t.Fatal(err)
		}
	})
	t.Logf("8 MiB payload: byte-slice verify allocated = %d bytes, stream verify allocated = %d bytes", byteAlloc, streamSmallAlloc)
	if streamSmallAlloc >= byteAlloc {
		t.Errorf("stream verify (%d bytes) should allocate less than byte-slice verify (%d bytes)", streamSmallAlloc, byteAlloc)
	}
}
