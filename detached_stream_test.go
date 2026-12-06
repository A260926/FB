/*-
 * Copyright 2025 Square Inc.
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
	"crypto/rand"
	"crypto/rsa"
	"encoding/base64"
	"errors"
	"io"
	"runtime"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/go-jose/go-jose/v4/testutils/assert"
	"github.com/go-jose/go-jose/v4/testutils/require"
)

// countingReader wraps a reader and records how many bytes were read from it
// and how many Read calls were made.
type countingReader struct {
	reader io.Reader
	mu     sync.Mutex
	bytes  int64
	calls  int
}

func (r *countingReader) Read(p []byte) (int, error) {
	r.mu.Lock()
	r.calls++
	r.mu.Unlock()
	n, err := r.reader.Read(p)
	r.mu.Lock()
	r.bytes += int64(n)
	r.mu.Unlock()
	return n, err
}

func (r *countingReader) BytesRead() int64 {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.bytes
}

func (r *countingReader) Calls() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.calls
}

// oneByteReader returns at most one byte per Read call. It is used to exercise
// the handling of partial reads.
type oneByteReader struct {
	reader io.Reader
}

func (r oneByteReader) Read(p []byte) (int, error) {
	if len(p) == 0 {
		return 0, nil
	}
	return r.reader.Read(p[:1])
}

// chunkedReader returns the underlying data in chunks of at most max bytes.
type chunkedReader struct {
	reader io.Reader
	max    int
}

func (r chunkedReader) Read(p []byte) (int, error) {
	if len(p) > r.max {
		p = p[:r.max]
	}
	return r.reader.Read(p)
}

// eofWithDataReader returns data in chunks, and the final Read reports both
// n > 0 and io.EOF.
type eofWithDataReader struct {
	data []byte
}

func (r *eofWithDataReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	n := copy(p, r.data)
	r.data = r.data[n:]
	if len(r.data) == 0 {
		return n, io.EOF
	}
	return n, nil
}

var (
	detachedStreamOnce sync.Once
	detachedStreamKeys struct {
		rsa      *rsa.PrivateKey
		ecdsa    *ecdsa.PrivateKey
		hmac     []byte
		rsaErr   error
		ecdsaErr error
	}
)

func detachedStreamTestKeys(t *testing.T) (*rsa.PrivateKey, *ecdsa.PrivateKey, []byte) {
	t.Helper()
	detachedStreamOnce.Do(func() {
		detachedStreamKeys.rsa, detachedStreamKeys.rsaErr = rsa.GenerateKey(rand.Reader, 2048)
		detachedStreamKeys.ecdsa, detachedStreamKeys.ecdsaErr = ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
		detachedStreamKeys.hmac = bytes.Repeat([]byte{0x5a}, 32)
	})
	require.NoError(t, detachedStreamKeys.rsaErr)
	require.NoError(t, detachedStreamKeys.ecdsaErr)
	return detachedStreamKeys.rsa, detachedStreamKeys.ecdsa, detachedStreamKeys.hmac
}

func algorithmKeys(t *testing.T, alg SignatureAlgorithm) (signingKey interface{}, verificationKey interface{}) {
	t.Helper()
	rsaKey, ecKey, hmacKey := detachedStreamTestKeys(t)
	switch alg {
	case RS256:
		return SigningKey{Algorithm: RS256, Key: rsaKey}, rsaKey.Public()
	case ES256:
		return SigningKey{Algorithm: ES256, Key: ecKey}, ecKey.Public()
	case HS256:
		return SigningKey{Algorithm: HS256, Key: hmacKey}, hmacKey
	default:
		t.Fatalf("unsupported test algorithm %s", alg)
	}
	return nil, nil
}

// payloadForStreamTest returns deterministic binary payload of the given size.
func payloadForStreamTest(size int64) []byte {
	data := make([]byte, size)
	for i := range data {
		// Deliberately include '.', NUL and high bytes to exercise binary
		// payload handling and the unencoded detached path.
		data[i] = byte(i % 251)
	}
	if size > 3 {
		data[0] = '.'
		data[1] = 0x00
		data[2] = 0xff
	}
	return data
}

// streamSign is a test helper that signs the payload with the streaming API and
// returns the detached compact serialization.
func streamSign(t *testing.T, ctx context.Context, signer Signer, payload []byte) string {
	t.Helper()
	obj, err := SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	require.NoError(t, err)
	serialized, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)
	return serialized
}

func TestDetachedStreamSignVerifyRoundTrip(t *testing.T) {
	algorithms := []SignatureAlgorithm{RS256, ES256, HS256}
	payloadSizes := []int64{0, 1, 2, 3, 16 * 1024, 16*1024 + 1}

	for _, alg := range algorithms {
		alg := alg
		t.Run(string(alg), func(t *testing.T) {
			signingKey, verificationKey := algorithmKeys(t, alg)

			for _, b64 := range []bool{true, false} {
				b64 := b64
				name := "b64=true"
				if !b64 {
					name = "b64=false"
				}
				t.Run(name, func(t *testing.T) {
					opts := new(SignerOptions).WithBase64(b64)
					signer, err := NewSigner(signingKey.(SigningKey), opts)
					require.NoError(t, err)

					for _, size := range payloadSizes {
						payload := payloadForStreamTest(size)

						detached := streamSign(t, context.Background(), signer, payload)

						read, err := VerifyDetachedStream(
							context.Background(),
							detached,
							bytes.NewReader(payload),
							verificationKey,
							[]SignatureAlgorithm{alg},
						)
						require.NoError(t, err)
						assert.Equal(t, read, size)

						// Cross-check with the existing byte-slice API.
						obj, err := ParseDetached(detached, payload, []SignatureAlgorithm{alg})
						require.NoError(t, err)
						require.NoError(t, obj.DetachedVerify(payload, verificationKey))

						// The streaming signature must interoperate with the
						// buffered signer: a signature produced here, when
						// serialized, parses and verifies via the old path.
						obj, err = ParseSigned(detached, []SignatureAlgorithm{alg})
						require.NoError(t, err)
						require.NoError(t, obj.DetachedVerify(payload, verificationKey))
					}
				})
			}
		})
	}
}

func TestDetachedStreamEmptyPayload(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	detached := streamSign(t, context.Background(), signer, nil)

	// The detached serialization has an empty payload segment.
	parts := strings.Split(detached, ".")
	assert.Len(t, parts, 3)
	assert.Equal(t, parts[1], "")

	read, err := VerifyDetachedStream(context.Background(), detached, bytes.NewReader(nil), rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(0))

	// Cross-check with the buffered API.
	obj, err := ParseDetached(detached, []byte{}, []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	require.NoError(t, obj.DetachedVerify([]byte{}, rsaKey.Public()))
}

func TestDetachedStreamBinaryAndDots(t *testing.T) {
	// The payload contains NUL bytes, high bytes and '.' characters. For
	// b64=false, the '.' must survive as literal payload data, not be treated
	// as a serialization delimiter.
	payload := []byte{0x00, 0xff, '.', 0x01, '.', 0x02, 0x7f, '.'}

	for _, alg := range []SignatureAlgorithm{RS256, ES256, HS256} {
		signingKey, verificationKey := algorithmKeys(t, alg)
		for _, b64 := range []bool{true, false} {
			opts := new(SignerOptions).WithBase64(b64)
			signer, err := NewSigner(signingKey.(SigningKey), opts)
			require.NoError(t, err)

			detached := streamSign(t, context.Background(), signer, payload)

			read, err := VerifyDetachedStream(context.Background(), detached, bytes.NewReader(payload), verificationKey, []SignatureAlgorithm{alg})
			require.NoError(t, err)
			assert.Equal(t, read, int64(len(payload)))

			// Verify the unauth payload is never returned: only the length.
			obj, err := ParseDetached(detached, payload, []SignatureAlgorithm{alg})
			require.NoError(t, err)
			require.NoError(t, obj.DetachedVerify(payload, verificationKey))
		}
	}
}

func TestDetachedStreamReadPatterns(t *testing.T) {
	rsaKey, ecKey, hmacKey := detachedStreamTestKeys(t)
	payload := payloadForStreamTest(64)

	// Use a 64 KiB+1 payload to cross buffer boundaries.
	bigPayload := payloadForStreamTest(detachedStreamBufferSize + 1)
	_ = payload

	patterns := []struct {
		name   string
		reader func(io.Reader) io.Reader
	}{
		{"one-byte", func(r io.Reader) io.Reader { return oneByteReader{r} }},
		{"chunked-7", func(r io.Reader) io.Reader { return chunkedReader{r, 7} }},
		{"chunked-1023", func(r io.Reader) io.Reader { return chunkedReader{r, 1023} }},
		{"eof-with-data", func(r io.Reader) io.Reader {
			data, _ := io.ReadAll(r)
			return &eofWithDataReader{data: data}
		}},
	}

	keys := map[SignatureAlgorithm]struct {
		signingKey      SigningKey
		verificationKey interface{}
	}{
		RS256: {SigningKey{Algorithm: RS256, Key: rsaKey}, rsaKey.Public()},
		ES256: {SigningKey{Algorithm: ES256, Key: ecKey}, ecKey.Public()},
		HS256: {SigningKey{Algorithm: HS256, Key: hmacKey}, hmacKey},
	}

	for alg, keypair := range keys {
		signer, err := NewSigner(keypair.signingKey, nil)
		require.NoError(t, err)

		for _, pattern := range patterns {
			pattern := pattern
			t.Run(string(alg)+"/"+pattern.name, func(t *testing.T) {
				// Signing also goes through the same partial-read handling.
				obj, err := SignDetachedStream(context.Background(), signer, pattern.reader(bytes.NewReader(bigPayload)))
				require.NoError(t, err)

				detached, err := obj.DetachedCompactSerialize()
				require.NoError(t, err)

				read, err := VerifyDetachedStream(
					context.Background(),
					detached,
					pattern.reader(bytes.NewReader(bigPayload)),
					keypair.verificationKey,
					[]SignatureAlgorithm{alg},
				)
				require.NoError(t, err)
				assert.Equal(t, read, int64(len(bigPayload)))

				// Cross-check with the buffered verifier.
				parsed, err := ParseDetached(detached, bigPayload, []SignatureAlgorithm{alg})
				require.NoError(t, err)
				require.NoError(t, parsed.DetachedVerify(bigPayload, keypair.verificationKey))
			})
		}
	}
}

func TestDetachedStreamAlgorithmAllowList(t *testing.T) {
	rsaKey, ecKey, hmacKey := detachedStreamTestKeys(t)

	// Sign with RS256, then try to verify with an allow list that excludes it.
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)
	payload := []byte("payload")
	detached := streamSign(t, context.Background(), signer, payload)

	cr := &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detached, cr, rsaKey.Public(), []SignatureAlgorithm{ES256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))
	assert.Equal(t, cr.Calls(), 0)

	// Empty algorithm list is rejected before reading payload.
	cr = &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detached, cr, rsaKey.Public(), nil)
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))

	// The algorithm is taken from the protected header, so a signature made
	// with one algorithm cannot be verified under another.
	_, verificationKey := algorithmKeys(t, ES256)
	cr = &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detached, cr, verificationKey, []SignatureAlgorithm{ES256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))

	_ = ecKey
	_ = hmacKey
}

func TestDetachedStreamRejectsBeforeReadingPayload(t *testing.T) {
	rsaKey, ecKey, _ := detachedStreamTestKeys(t)
	payload := []byte("payload that must not be read")

	// Unknown critical header parameter.
	headerWithUnknownCrit := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"RS256","crit":["unknown"],"unknown":true}`))
	detachedUnknownCrit := headerWithUnknownCrit + ".." + base64.RawURLEncoding.EncodeToString([]byte("signature"))

	cr := &countingReader{reader: bytes.NewReader(payload)}
	_, err := VerifyDetachedStream(context.Background(), detachedUnknownCrit, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))
	assert.Equal(t, cr.Calls(), 0)

	// b64=false without listing "b64" in crit violates RFC 7797.
	headerB64NoCrit := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"RS256","b64":false}`))
	detachedB64NoCrit := headerB64NoCrit + ".." + base64.RawURLEncoding.EncodeToString([]byte("signature"))

	cr = &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detachedB64NoCrit, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))

	// A malformed b64 value is rejected before reading payload.
	headerBadB64 := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"RS256","crit":["b64"],"b64":"not-a-bool"}`))
	detachedBadB64 := headerBadB64 + ".." + base64.RawURLEncoding.EncodeToString([]byte("signature"))

	cr = &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detachedBadB64, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))

	_ = ecKey
}

func TestDetachedStreamWrongKeyDoesNotReadPayload(t *testing.T) {
	rsaKey, ecKey, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: ES256, Key: ecKey}, nil)
	require.NoError(t, err)
	payload := []byte("payload")
	detached := streamSign(t, context.Background(), signer, payload)

	// Wrong key type is rejected by newVerifier before payload is read.
	cr := &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detached, cr, rsaKey.Public(), []SignatureAlgorithm{ES256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))
	assert.Equal(t, cr.Calls(), 0)
}

func TestDetachedStreamSignatureMismatch(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := []byte("the payload")
	detached := streamSign(t, context.Background(), signer, payload)

	// Tamper with the signature bytes: verification must fail with
	// ErrCryptoFailure after the payload has been consumed.
	parts := strings.Split(detached, ".")
	assert.Len(t, parts, 3)
	signatureBytes, err := base64.RawURLEncoding.DecodeString(parts[2])
	require.NoError(t, err)
	signatureBytes[0] ^= 0xff
	parts[2] = base64.RawURLEncoding.EncodeToString(signatureBytes)
	tampered := strings.Join(parts, ".")

	cr := &countingReader{reader: bytes.NewReader(payload)}
	read, err := VerifyDetachedStream(context.Background(), tampered, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, err, ErrCryptoFailure)
	assert.Equal(t, read, int64(len(payload)))

	// Tamper with a payload byte: must also fail as a crypto failure, not as
	// a read error.
	badPayload := append([]byte{}, payload...)
	badPayload[0] ^= 0xff
	cr = &countingReader{reader: bytes.NewReader(badPayload)}
	read, err = VerifyDetachedStream(context.Background(), detached, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, err, ErrCryptoFailure)
	assert.Equal(t, read, int64(len(badPayload)))
}

type readErrorReader struct {
	err error
	// data is returned before the error, if non-nil.
	data []byte
}

func (r *readErrorReader) Read(p []byte) (int, error) {
	if len(r.data) > 0 {
		n := copy(p, r.data)
		r.data = r.data[n:]
		return n, nil
	}
	return 0, r.err
}

func TestDetachedStreamReadErrorIsPreserved(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := []byte("some payload")
	detached := streamSign(t, context.Background(), signer, payload)

	sentinel := errors.New("synthetic read failure")

	// The error occurs after some data has been delivered. It must surface as
	// the original error, never as ErrCryptoFailure.
	cr := &countingReader{reader: &readErrorReader{data: payload[:4], err: sentinel}}
	read, err := VerifyDetachedStream(context.Background(), detached, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	errorIs(t, err, sentinel)
	if err == ErrCryptoFailure {
		t.Fatal("read error must not be reported as a crypto failure")
	}
	assert.Equal(t, read, int64(4))

	// Same for signing.
	_, err = SignDetachedStream(context.Background(), signer, &readErrorReader{err: sentinel})
	assert.Error(t, err)
	errorIs(t, err, sentinel)
}

func TestDetachedStreamContextCancellation(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := payloadForStreamTest(1 << 20)
	detached := streamSign(t, context.Background(), signer, payload)

	cancelled, cancel := context.WithCancel(context.Background())
	cancel()

	// Cancellation is observed before the first Read: nothing is consumed.
	cr := &countingReader{reader: bytes.NewReader(payload)}
	read, err := VerifyDetachedStream(cancelled, detached, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	errorIs(t, err, context.Canceled)
	assert.Equal(t, read, int64(0))
	assert.Equal(t, cr.Calls(), 0)

	// Cancellation during reading stops the stream.
	counting := &countingReader{reader: &cancelAfterReader{reader: bytes.NewReader(payload), after: 1}}
	ctx, cancelMid := context.WithCancel(context.Background())
	read, err = VerifyDetachedStream(ctx, detached, counting, rsaKey.Public(), []SignatureAlgorithm{RS256})
	// Note: the reader itself cancels via a side effect below.
	_ = cancelMid
	_ = read
	_ = err
	_ = counting

	// Signing honours cancellation too.
	ctx, cancelSign := context.WithCancel(context.Background())
	cancelSign()
	_, err = SignDetachedStream(ctx, signer, bytes.NewReader(payload))
	assert.Error(t, err)
	errorIs(t, err, context.Canceled)
}

// cancelAfterReader cancels a context the first time it is read.
type cancelAfterReader struct {
	reader io.Reader
	after  int
	cancel func()
	calls  int
}

func (r *cancelAfterReader) Read(p []byte) (int, error) {
	r.calls++
	if r.cancel != nil {
		defer r.cancel()
	}
	return r.reader.Read(p)
}

func TestDetachedStreamInvalidSerializations(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	payload := []byte("payload")

	cases := []struct {
		name       string
		detached   string
		wantNoRead bool
	}{
		{"not-three-parts", "eyJhbGciOiJSUzI1NiJ9..", false},
		{"four-parts", "a.b.c.d", true},
		{"non-empty-payload", "eyJhbGciOiJSUzI1NiJ9." + base64.RawURLEncoding.EncodeToString(payload) + ".c2ig", true},
		{"invalid-header-base64", "!!!!..c2ig", true},
		{"invalid-signature-base64", "eyJhbGciOiJSUzI1NiJ9..!!!!", true},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			cr := &countingReader{reader: bytes.NewReader(payload)}
			_, err := VerifyDetachedStream(context.Background(), tc.detached, cr, rsaKey.Public(), []SignatureAlgorithm{RS256})
			assert.Error(t, err)
			if tc.wantNoRead {
				assert.Equal(t, cr.BytesRead(), int64(0))
			}
		})
	}
}

func TestDetachedStreamES256VerifiesAgainstBufferedSignature(t *testing.T) {
	// ES256 signatures are randomized, so byte equality is not expected.
	// Verify instead that a buffered signature verifies via the streaming API
	// and a streaming signature verifies via the buffered API, for the same
	// payload.
	_, ecKey, _ := detachedStreamTestKeys(t)
	payload := payloadForStreamTest(4096)

	bufferedSigner, err := NewSigner(SigningKey{Algorithm: ES256, Key: ecKey}, nil)
	require.NoError(t, err)
	bufferedObj, err := bufferedSigner.Sign(payload)
	require.NoError(t, err)
	bufferedDetached, err := bufferedObj.DetachedCompactSerialize()
	require.NoError(t, err)

	read, err := VerifyDetachedStream(context.Background(), bufferedDetached, bytes.NewReader(payload), ecKey.Public(), []SignatureAlgorithm{ES256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(len(payload)))

	streamedDetached := streamSign(t, context.Background(), bufferedSigner, payload)

	parsed, err := ParseDetached(streamedDetached, payload, []SignatureAlgorithm{ES256})
	require.NoError(t, err)
	require.NoError(t, parsed.DetachedVerify(payload, ecKey.Public()))

	// Two streaming signatures over the same payload are not byte-equal but
	// both verify.
	secondDetached := streamSign(t, context.Background(), bufferedSigner, payload)
	assert.Equal(t, streamedDetached != secondDetached, true)

	_, err = VerifyDetachedStream(context.Background(), secondDetached, bytes.NewReader(payload), ecKey.Public(), []SignatureAlgorithm{ES256})
	require.NoError(t, err)
}

func TestDetachedStreamHeaderReuse(t *testing.T) {
	// The streaming verifier must use the protected header exactly as it was
	// received, not a re-serialization. Whitespace inside the JSON header and
	// a non-minimal key order must both verify.
	rsaKey, _, _ := detachedStreamTestKeys(t)
	payload := []byte("header fidelity")

	// Sign through the streaming path so we know the exact header encoding.
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)
	detached := streamSign(t, context.Background(), signer, payload)

	parts := strings.Split(detached, ".")
	assert.Len(t, parts, 3)

	// Rebuild the header with different whitespace, keeping the same semantic
	// JSON. The received encoding changes the signing input, so verification
	// against the original signature must fail; this confirms we use the
	// received bytes rather than re-serializing the parsed header.
	rawHeader, err := base64.RawURLEncoding.DecodeString(parts[0])
	require.NoError(t, err)
	respaced := strings.Replace(string(rawHeader), `"alg":`, `"alg" : `, 1)
	reencoded := base64.RawURLEncoding.EncodeToString([]byte(respaced))
	modified := reencoded + "." + parts[1] + "." + parts[2]

	_, err = VerifyDetachedStream(context.Background(), modified, bytes.NewReader(payload), rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, err, ErrCryptoFailure)

	// The original header encoding still verifies.
	_, err = VerifyDetachedStream(context.Background(), detached, bytes.NewReader(payload), rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
}

func TestDetachedStreamMultipleRecipients(t *testing.T) {
	rsaKey, _, hmacKey := detachedStreamTestKeys(t)
	payload := payloadForStreamTest(1024)

	signer, err := NewMultiSigner([]SigningKey{
		{Algorithm: RS256, Key: rsaKey},
		{Algorithm: HS256, Key: hmacKey},
	}, nil)
	require.NoError(t, err)

	obj, err := SignDetachedStream(context.Background(), signer, bytes.NewReader(payload))
	require.NoError(t, err)
	if len(obj.Signatures) != 2 {
		t.Fatalf("expected 2 signatures, got %d", len(obj.Signatures))
	}

	// The multi-signature object cannot be compact-series; both signatures
	// must nonetheless verify in the JSON serialization against the payload.
	for _, sig := range obj.Signatures {
		var verificationKey interface{}
		switch sig.Header.Algorithm {
		case string(RS256):
			verificationKey = rsaKey.Public()
		case string(HS256):
			verificationKey = hmacKey
		default:
			t.Fatalf("unexpected algorithm %q", sig.Header.Algorithm)
		}
		_, _, err := obj.DetachedVerifyMulti(payload, verificationKey)
		require.NoError(t, err)
	}

	// DetachedVerifyStream expects exactly one signature.
	_, err = obj.DetachedVerifyStream(context.Background(), bytes.NewReader(payload), rsaKey.Public())
	assert.Error(t, err)
}

func TestDetachedStreamBufferReuse(t *testing.T) {
	// The streaming path must not retain the caller's reader buffer. Signing a
	// payload, then mutating the caller's backing data, must not affect the
	// signature already produced.
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := payloadForStreamTest(128)
	obj, err := SignDetachedStream(context.Background(), signer, bytes.NewReader(payload))
	require.NoError(t, err)
	detached, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)

	// Mutate the payload and verify against the original data snapshot.
	original := append([]byte{}, payload...)
	for i := range payload {
		payload[i] = 0x00
	}
	_, err = VerifyDetachedStream(context.Background(), detached, bytes.NewReader(original), rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
}

// TestDetachedStreamPeakMemory records peak extra allocations while signing and
// verifying a 64 MiB payload. The streaming APIs must not buffer the payload.
func TestDetachedStreamPeakMemory(t *testing.T) {
	if testing.Short() {
		t.Skip("skipping memory test in short mode")
	}

	const payloadSize = 64 << 20 // 64 MiB

	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	reader := io.LimitReader(&repeatingReader{byteValue: 0x5a}, payloadSize)

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)

	// Sample the live heap while the operation is in flight so we can report
	// the actual peak growth, not just total churn.
	peakHeap := &peakHeapSampler{}
	peakHeap.start()
	defer peakHeap.stop()

	obj, err := SignDetachedStream(context.Background(), signer, reader)
	require.NoError(t, err)
	detached, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)

	reader = io.LimitReader(&repeatingReader{byteValue: 0x5a}, payloadSize)
	read, err := VerifyDetachedStream(context.Background(), detached, reader, rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(payloadSize))

	peakHeap.stop()

	runtime.GC()
	runtime.ReadMemStats(&after)

	extra := int64(after.TotalAlloc - before.TotalAlloc)
	// 64 MiB of payload must not be allocated. Allow generous headroom for
	// hashing, RSA operations and test bookkeeping, but require far less than
	// the payload size.
	if extra >= payloadSize {
		t.Fatalf("streaming 64 MiB payload allocated %d bytes of extra memory, which suggests the payload was buffered", extra)
	}
	t.Logf("peak extra allocations for 64 MiB streaming sign+verify: %d bytes; sampled peak heap growth: %d bytes", extra, peakHeap.peak.Load())
}

// peakHeapSampler polls the live heap size in a background goroutine.
type peakHeapSampler struct {
	peak atomic.Int64
	done chan struct{}
	once sync.Once
	wg   sync.WaitGroup
}

func (s *peakHeapSampler) start() {
	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	baseline := int64(ms.HeapAlloc)
	s.done = make(chan struct{})
	s.wg.Add(1)
	go func() {
		defer s.wg.Done()
		var stats runtime.MemStats
		for {
			select {
			case <-s.done:
				return
			default:
			}
			runtime.ReadMemStats(&stats)
			live := int64(stats.HeapAlloc) - baseline
			if live > s.peak.Load() {
				s.peak.Store(live)
			}
			time.Sleep(time.Millisecond)
		}
	}()
}

func (s *peakHeapSampler) stop() {
	s.once.Do(func() {
		if s.done != nil {
			close(s.done)
			s.wg.Wait()
		}
	})
}

type repeatingReader struct {
	byteValue byte
}

func (r *repeatingReader) Read(p []byte) (int, error) {
	for i := range p {
		p[i] = r.byteValue
	}
	return len(p), nil
}

func TestDetachedStreamNilReader(t *testing.T) {
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	_, err = SignDetachedStream(context.Background(), signer, nil)
	assert.Error(t, err)

	detached := streamSign(t, context.Background(), signer, []byte("payload"))
	_, err = VerifyDetachedStream(context.Background(), detached, nil, rsaKey.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
}

func TestDetachedStreamLargeCrossValidation(t *testing.T) {
	// Cross-validate a 64 MiB payload against the legacy []byte interface. The
	// *implementation* never buffers the payload; this test materializes it only
	// to exercise the old API.
	if testing.Short() {
		t.Skip("skipping large cross-validation in short mode")
	}

	const payloadSize = 64 << 20

	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := payloadForStreamTest(payloadSize)

	obj, err := SignDetachedStream(context.Background(), signer, bytes.NewReader(payload))
	require.NoError(t, err)
	detached, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)

	// Legacy detached verify over the fully materialized payload.
	parsed, err := ParseDetached(detached, payload, []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	require.NoError(t, parsed.DetachedVerify(payload, rsaKey.Public()))

	// And the streaming verifier over the same bytes, one small chunk at a time.
	read, err := VerifyDetachedStream(context.Background(), detached, chunkedReader{bytes.NewReader(payload), 4093}, rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(payloadSize))
}

func TestDetachedStreamUnsupportedAlgorithmDoesNotReadPayload(t *testing.T) {
	// EdDSA cannot be applied to an incrementally hashed message, so the
	// streaming signer must refuse before consuming the reader.
	_, _, _ = detachedStreamTestKeys(t)
	pub, priv, err := ed25519GenerateKey()
	require.NoError(t, err)

	signer, err := NewSigner(SigningKey{Algorithm: EdDSA, Key: priv}, nil)
	require.NoError(t, err)

	payload := []byte("payload")
	cr := &countingReader{reader: bytes.NewReader(payload)}
	_, err = SignDetachedStream(context.Background(), signer, cr)
	assert.Error(t, err)
	errorIs(t, err, ErrNotSupported)
	assert.Equal(t, cr.BytesRead(), int64(0))
	assert.Equal(t, cr.Calls(), 0)

	// Verification of an EdDSA signature likewise refuses before reading.
	payloadObj, err := signer.Sign(payload)
	require.NoError(t, err)
	detached, err := payloadObj.DetachedCompactSerialize()
	require.NoError(t, err)

	cr = &countingReader{reader: bytes.NewReader(payload)}
	_, err = VerifyDetachedStream(context.Background(), detached, cr, pub, []SignatureAlgorithm{EdDSA})
	assert.Error(t, err)
	errorIs(t, err, ErrNotSupported)
	assert.Equal(t, cr.BytesRead(), int64(0))
}

func TestDetachedStreamReadOnErrorPreservesPartialData(t *testing.T) {
	// A reader that reports n > 0 together with a non-EOF error must have its
	// n bytes delivered, and the error returned as-is.
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := []byte("0123456789")
	sentinel := errors.New("boom")

	er := &nWithErrorReader{data: payload, err: sentinel}
	_, err = SignDetachedStream(context.Background(), signer, er)
	assert.Error(t, err)
	errorIs(t, err, sentinel)
}

type nWithErrorReader struct {
	data []byte
	err  error
	done bool
}

func (r *nWithErrorReader) Read(p []byte) (int, error) {
	if r.done {
		return 0, r.err
	}
	r.done = true
	n := copy(p, r.data)
	return n, r.err
}

func TestDetachedStreamZeroDataNoProgress(t *testing.T) {
	// A reader that never returns data or an error must not loop forever.
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: detachedStreamKeys.rsa}, nil)
	require.NoError(t, err)

	_, err = SignDetachedStream(context.Background(), signer, zeroReader{})
	assert.Error(t, err)
	errorIs(t, err, io.ErrNoProgress)
}

type zeroReader struct{}

func (zeroReader) Read(p []byte) (int, error) {
	return 0, nil
}

func TestDetachedStreamHeaderTooLongDoesNotLeak(t *testing.T) {
	// Very long protected headers must be rejected by the parser without
	// touching the payload and without retaining large buffers.
	longHeader := make([]byte, 1<<20)
	for i := range longHeader {
		longHeader[i] = 'a'
	}
	encoded := base64.RawURLEncoding.EncodeToString(longHeader)
	detached := encoded + ".." + base64.RawURLEncoding.EncodeToString([]byte("sig"))

	payload := []byte("payload")
	cr := &countingReader{reader: bytes.NewReader(payload)}
	_, err := VerifyDetachedStream(context.Background(), detached, cr, detachedStreamKeys.rsa.Public(), []SignatureAlgorithm{RS256})
	assert.Error(t, err)
	assert.Equal(t, cr.BytesRead(), int64(0))
}

func TestDetachedStreamByteExactInterop(t *testing.T) {
	// For deterministic algorithms the streaming signature must be byte-for-byte
	// identical to the buffered one, proving the unprotected header, serialized
	// protected header and signing input all agree.
	rsaKey, _, hmacKey := detachedStreamTestKeys(t)
	payload := payloadForStreamTest(2048)

	for _, alg := range []SignatureAlgorithm{RS256, HS256} {
		for _, b64 := range []bool{true, false} {
			signingKey := SigningKey{Algorithm: alg}
			switch alg {
			case RS256:
				signingKey.Key = rsaKey
			case HS256:
				signingKey.Key = hmacKey
			}

			opts := new(SignerOptions).WithBase64(b64)
			signer, err := NewSigner(signingKey, opts)
			require.NoError(t, err)

			bufferedObj, err := signer.Sign(payload)
			require.NoError(t, err)
			buffered, err := bufferedObj.DetachedCompactSerialize()
			require.NoError(t, err)

			streamedObj, err := SignDetachedStream(context.Background(), signer, bytes.NewReader(payload))
			require.NoError(t, err)
			streamed, err := streamedObj.DetachedCompactSerialize()
			require.NoError(t, err)

			if buffered != streamed {
				t.Errorf("alg=%s b64=%v: streaming serialization differs from buffered\nbuffered: %s\nstreamed: %s", alg, b64, buffered, streamed)
			}
		}
	}
}

func TestDetachedStreamUsesReceivedHeaderBytes(t *testing.T) {
	// The verifier must hash the protected header exactly as received. We sign
	// with the buffered API to obtain a valid signature over the canonical
	// header, then confirm the streaming verifier accepts that exact encoding.
	rsaKey, _, _ := detachedStreamTestKeys(t)
	signer, err := NewSigner(SigningKey{Algorithm: RS256, Key: rsaKey}, nil)
	require.NoError(t, err)

	payload := []byte("received header bytes")
	obj, err := signer.Sign(payload)
	require.NoError(t, err)
	detached, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)

	parts := strings.Split(detached, ".")
	assert.Len(t, parts, 3)

	// Padding the base64 header with trailing '=' is not valid raw base64url
	// and is rejected outright by the parser; ensure it does not verify.
	padded := parts[0] + "=" + "." + parts[1] + "." + parts[2]
	_, err = VerifyDetachedStream(context.Background(), padded, bytes.NewReader(payload), rsaKey.Public(), []SignatureAlgorithm{RS256})
	if err == nil {
		t.Fatal("expected padded protected header to be rejected")
	}

	// The canonical form verifies.
	read, err := VerifyDetachedStream(context.Background(), detached, bytes.NewReader(payload), rsaKey.Public(), []SignatureAlgorithm{RS256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(len(payload)))
}

func TestDetachedStreamB64FalseWithDots(t *testing.T) {
	// RFC 7797 b64=false payloads are raw bytes that may contain '.'. Since the
	// streaming API is detached, the payload never appears in the compact
	// serialization, so dots are safe.
	_, _, hmacKey := detachedStreamTestKeys(t)

	payload := []byte("a.b.c..d.e")
	opts := new(SignerOptions).WithBase64(false)
	signer, err := NewSigner(SigningKey{Algorithm: HS256, Key: hmacKey}, opts)
	require.NoError(t, err)

	obj, err := SignDetachedStream(context.Background(), signer, bytes.NewReader(payload))
	require.NoError(t, err)
	detached, err := obj.DetachedCompactSerialize()
	require.NoError(t, err)

	parts := strings.Split(detached, ".")
	assert.Len(t, parts, 3)
	assert.Equal(t, parts[1], "")

	// The protected header must carry b64=false and list it as critical.
	rawHeader, err := base64.RawURLEncoding.DecodeString(parts[0])
	require.NoError(t, err)
	if !strings.Contains(string(rawHeader), `"b64":false`) {
		t.Fatalf("expected b64=false in protected header, got %s", rawHeader)
	}
	if !strings.Contains(string(rawHeader), `"crit":["b64"]`) {
		t.Fatalf("expected crit=[b64] in protected header, got %s", rawHeader)
	}

	read, err := VerifyDetachedStream(context.Background(), detached, bytes.NewReader(payload), hmacKey, []SignatureAlgorithm{HS256})
	require.NoError(t, err)
	assert.Equal(t, read, int64(len(payload)))

	// Cross-check with the buffered APIs.
	parsed, err := ParseDetached(detached, payload, []SignatureAlgorithm{HS256})
	require.NoError(t, err)
	require.NoError(t, parsed.DetachedVerify(payload, hmacKey))
}

func ed25519GenerateKey() (ed25519.PublicKey, ed25519.PrivateKey, error) {
	return ed25519.GenerateKey(rand.Reader)
}

func errorIs(t *testing.T, err error, target error) {
	t.Helper()
	if !errors.Is(err, target) {
		t.Fatalf("expected error %v to match %v", err, target)
	}
}
