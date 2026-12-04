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
	"encoding/base64"
	"errors"
	"fmt"
	"io"
	"strings"
	"sync"
)

// This file implements streaming variants of detached JWS signing and
// verification for large payloads. The payload is read exactly once from a
// caller-provided io.Reader and is never buffered in full: extra memory use
// is bounded by a fixed set of buffers plus the size of the protected header
// and the key material, independent of the payload size.
//
// Both the default JWS behavior (payload base64url-encoded into the signing
// input) and the RFC 7797 "b64":false extension (payload used verbatim) are
// supported. Header handling and the cryptographic backends are the same code
// paths used by the byte-slice APIs, so the compact serializations produced
// and accepted here are fully interoperable with ParseDetached,
// JSONWebSignature.DetachedVerify and JSONWebSignature.DetachedCompactSerialize.

const (
	// streamRawChunk is the size of the buffer used to read payload data when
	// streaming. It is a multiple of 3 so that base64url encoding never needs
	// to carry more than a 2-byte remainder between reads.
	streamRawChunk = 48 * 1024

	// streamEncChunk is the size of the buffer holding the base64url encoding
	// of one streamRawChunk block, plus room for the final partial quantum
	// (1 or 2 leftover bytes encode to 2 or 3 characters).
	streamEncChunk = streamRawChunk/3*4 + 4
)

// payloadReader adapts the caller-provided payload reader for streaming JWS
// operations. It checks for context cancellation before and after every Read,
// counts the number of payload bytes consumed, and records the first non-EOF
// read error so that it can be reported verbatim instead of surfacing as a
// signature mismatch.
//
// Note that checking the context cannot interrupt a Read that is already
// blocked inside the underlying reader: callers that need to abort a blocked
// read must supply a reader they can unblock themselves (for example by
// closing the underlying source).
type payloadReader struct {
	ctx context.Context
	r   io.Reader
	n   int64 // payload bytes successfully read
	err error // first non-EOF error (including context cancellation), sticky
	eof bool  // underlying reader returned io.EOF
}

func (pr *payloadReader) Read(p []byte) (int, error) {
	if pr.err != nil {
		return 0, pr.err
	}
	if pr.eof {
		return 0, io.EOF
	}
	if err := pr.ctx.Err(); err != nil {
		pr.err = err
		return 0, err
	}

	n, err := pr.r.Read(p)
	pr.n += int64(n)

	switch {
	case err == io.EOF:
		pr.eof = true
	case err != nil:
		pr.err = err
	}
	if cerr := pr.ctx.Err(); cerr != nil && pr.err == nil {
		pr.err = cerr
	}

	if n > 0 {
		// Data and a terminal condition (EOF, an error, or cancellation) may
		// arrive from the same underlying Read; the data must be processed
		// first, so the condition is reported on a subsequent call.
		return n, nil
	}
	if pr.err != nil {
		return 0, pr.err
	}
	if pr.eof {
		return 0, io.EOF
	}
	return 0, nil
}

// b64urlEncoder transforms a raw payload stream into its unpadded base64url
// encoding (RFC 4648 section 5), as required for the JWS signing input when
// the "b64" protected header parameter is not false. Bytes are encoded in
// 3-byte quanta; a 1- or 2-byte remainder left over after a Read is carried
// over and combined with the next chunk, and the final partial quantum is
// flushed (without padding) once the underlying stream reaches EOF.
type b64urlEncoder struct {
	pr    *payloadReader
	raw   []byte // streamRawChunk bytes
	out   []byte // streamEncChunk bytes
	outLo int
	outHi int
	pend  [2]byte // leftover raw bytes (0-2) carried between reads
	npend int
	eof   bool // underlying stream reached EOF and the final quantum was flushed
}

var b64EncoderPool = sync.Pool{
	New: func() interface{} {
		return &b64urlEncoder{
			raw: make([]byte, streamRawChunk),
			out: make([]byte, streamEncChunk),
		}
	},
}

// acquireB64Encoder takes an encoder from the pool and resets it to encode
// from pr. The encoder must be returned with releaseB64Encoder.
func acquireB64Encoder(pr *payloadReader) *b64urlEncoder {
	enc := b64EncoderPool.Get().(*b64urlEncoder)
	enc.pr = pr
	enc.outLo, enc.outHi = 0, 0
	enc.npend = 0
	enc.eof = false
	return enc
}

// releaseB64Encoder returns enc to the pool. It is called on every exit path
// of the streaming entry points so the (relatively large) buffers are not
// retained by the operation after it returns.
func releaseB64Encoder(enc *b64urlEncoder) {
	enc.pr = nil
	b64EncoderPool.Put(enc)
}

func (e *b64urlEncoder) Read(p []byte) (int, error) {
	for e.outLo == e.outHi {
		if e.eof {
			if e.pr.err != nil {
				return 0, e.pr.err
			}
			return 0, io.EOF
		}
		if err := e.fill(); err != nil {
			return 0, err
		}
	}
	n := copy(p, e.out[e.outLo:e.outHi])
	e.outLo += n
	return n, nil
}

// fill reads the next chunk of raw payload and encodes it into e.out.
func (e *b64urlEncoder) fill() error {
	copy(e.raw, e.pend[:e.npend])
	n, err := e.pr.Read(e.raw[e.npend:])
	total := e.npend + n

	full := total - total%3
	base64.RawURLEncoding.Encode(e.out, e.raw[:full])
	e.outLo, e.outHi = 0, full/3*4

	if err == io.EOF {
		// Flush the final partial quantum (unpadded): 1 byte encodes to 2
		// characters, 2 bytes encode to 3 characters.
		switch total % 3 {
		case 1:
			base64.RawURLEncoding.Encode(e.out[e.outHi:], e.raw[full:total])
			e.outHi += 2
		case 2:
			base64.RawURLEncoding.Encode(e.out[e.outHi:], e.raw[full:total])
			e.outHi += 3
		}
		e.npend = 0
		e.eof = true
		return nil
	}
	if err != nil {
		return err
	}

	e.npend = total % 3
	copy(e.pend[:], e.raw[full:total])
	return nil
}

// streamInput assembles the JWS signing input for a streaming operation: the
// encoded protected header prefix, followed by the payload (base64url-encoded
// or verbatim, depending on needsBase64) read from payload. The returned
// release function must be called when the input is no longer needed; it
// returns any pooled buffers.
func streamInput(prefix []byte, needsBase64 bool, pr *payloadReader) (io.Reader, func()) {
	var src io.Reader = pr
	if !needsBase64 {
		return io.MultiReader(bytes.NewReader(prefix), src), func() {}
	}
	enc := acquireB64Encoder(pr)
	return io.MultiReader(bytes.NewReader(prefix), enc), func() {
		releaseB64Encoder(enc)
	}
}

// SignDetachedStream signs the payload read from payload and returns the JWS
// Compact Serialization with a detached payload ("protected..signature"). The
// result is identical in form to JSONWebSignature.DetachedCompactSerialize
// and can be verified with VerifyDetachedStream, or with ParseDetached and
// JSONWebSignature.DetachedVerify from the byte-slice API.
//
// The signer must have been created by NewSigner or NewMultiSigner with
// exactly one signing key; the payload encoding (default base64url, or
// RFC 7797 "b64":false) is selected through SignerOptions.WithBase64 as with
// the byte-slice API. Streaming is supported for the RSA, ECDSA and HMAC
// based algorithms (including RS256, ES256 and HS256); algorithms whose
// backends cannot process a stream (EdDSA, OpaqueSigner) are rejected with an
// error wrapping ErrUnsupportedAlgorithm before any payload is read.
//
// The payload is read exactly once and is never buffered in full: memory use
// beyond the caller's own buffers is bounded by fixed-size buffers plus the
// size of the protected header and key material, so arbitrarily large
// payloads are supported. The provided context is checked before and after
// every Read; note that this cannot interrupt a Read that is already blocked
// inside the underlying reader. Callers retain ownership of payload and are
// responsible for unblocking or closing it themselves if cancellation must
// take effect while a Read is in progress.
func SignDetachedStream(ctx context.Context, signer Signer, payload io.Reader) (string, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	if err := ctx.Err(); err != nil {
		return "", err
	}
	if payload == nil {
		return "", errors.New("go-jose/go-jose: nil payload reader")
	}

	gs, ok := signer.(*genericSigner)
	if !ok {
		return "", errors.New("go-jose/go-jose: streaming sign requires a signer created by NewSigner or NewMultiSigner")
	}
	if len(gs.recipients) != 1 {
		// The compact serialization can only represent a single signature.
		return "", ErrNotSupported
	}
	recipient := gs.recipients[0]

	streamSigner, ok := recipient.signer.(payloadStreamSigner)
	if !ok {
		return "", fmt.Errorf("go-jose/go-jose: streaming sign is not supported for algorithm %q: %w", recipient.sigAlg, ErrUnsupportedAlgorithm)
	}

	protected, err := gs.makeProtectedHeader(recipient)
	if err != nil {
		return "", err
	}
	needsBase64, err := payloadNeedsBase64(protected)
	if err != nil {
		return "", err
	}
	prefix := base64.RawURLEncoding.EncodeToString(mustSerializeJSON(protected)) + "."

	pr := &payloadReader{ctx: ctx, r: payload}
	input, release := streamInput([]byte(prefix), needsBase64, pr)
	defer release()

	sig, err := streamSigner.signPayloadStream(input, recipient.sigAlg)
	if pr.err != nil {
		return "", fmt.Errorf("go-jose/go-jose: error reading payload: %w", pr.err)
	}
	if err != nil {
		return "", err
	}

	var out strings.Builder
	out.Grow(len(prefix) + 1 + base64.RawURLEncoding.EncodedLen(len(sig.Signature)))
	out.WriteString(prefix)
	out.WriteByte('.')
	out.WriteString(base64.RawURLEncoding.EncodeToString(sig.Signature))
	return out.String(), nil
}

// VerifyDetachedStream verifies a detached JWS Compact Serialization
// ("protected..signature", as produced by SignDetachedStream or
// JSONWebSignature.DetachedCompactSerialize) against the payload read from
// payload. It returns the number of payload bytes that were read. The payload
// itself is deliberately not returned: it is not authenticated until the
// signature has been verified, so callers must treat anything they read (or
// forwarded) from the source as untrusted until this function returns nil.
//
// The compact serialization is parsed with the same strict parser and header
// rules as the byte-slice API: the "alg" parameter must be one of
// signatureAlgorithms, critical header parameters must be protected and
// understood (only "b64" is supported), and the RFC 7797 "b64" parameter is
// honored. All of these rules are enforced before the first payload byte is
// read, as is key resolution; the received (not re-serialized) encoding of
// the protected header is used as the signing input prefix.
//
// The payload is read exactly once and is never buffered in full: memory use
// beyond the caller's own buffers is bounded by fixed-size buffers plus the
// size of the protected header and key material. The provided context is
// checked before and after every Read; note that this cannot interrupt a Read
// that is already blocked inside the underlying reader. Callers retain
// ownership of payload and are responsible for unblocking or closing it
// themselves if cancellation must take effect while a Read is in progress.
//
// A failure to read the payload is reported as an error wrapping the
// underlying read error (see errors.Is/As), never as a signature mismatch. A
// signature that does not match yields ErrCryptoFailure.
func VerifyDetachedStream(
	ctx context.Context,
	signature string,
	payload io.Reader,
	verificationKey interface{},
	signatureAlgorithms []SignatureAlgorithm,
) (int64, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	if err := ctx.Err(); err != nil {
		return 0, err
	}
	if payload == nil {
		return 0, errors.New("go-jose/go-jose: nil payload reader")
	}

	// Reuse the strict compact parser. Passing a non-nil (empty) payload
	// makes it reject compact serializations that embed a payload, so only
	// detached input is accepted here.
	obj, err := parseSignedCompact(stripWhitespace(signature), []byte{}, signatureAlgorithms)
	if err != nil {
		return 0, err
	}
	if len(obj.Signatures) != 1 {
		return 0, errors.New("go-jose/go-jose: too many signatures in payload; expecting only one")
	}
	sig := obj.Signatures[0]

	// The same header rules as JSONWebSignature.DetachedVerify, all enforced
	// before any payload byte is read.
	if sig.header != nil {
		// Per https://www.rfc-editor.org/rfc/rfc7515.html#section-4.1.11,
		// 4.1.11. "crit" (Critical) Header Parameter
		// "When used, this Header Parameter MUST be integrity
		// protected; therefore, it MUST occur only within the JWS
		// Protected Header."
		if err := sig.header.checkNoCritical(); err != nil {
			return 0, err
		}
	}
	if sig.protected != nil {
		if err := sig.protected.checkSupportedCritical(supportedCritical); err != nil {
			return 0, err
		}
	}

	key, err := tryJWKS(verificationKey, obj.headers()...)
	if err != nil {
		return 0, err
	}
	verifier, err := newVerifier(key)
	if err != nil {
		return 0, err
	}
	streamVerifier, ok := verifier.(payloadStreamVerifier)
	if !ok {
		return 0, fmt.Errorf("go-jose/go-jose: streaming verification is not supported for algorithm %q: %w",
			sig.mergedHeaders().getSignatureAlgorithm(), ErrUnsupportedAlgorithm)
	}

	// The prefix uses the raw, originally received encoding of the protected
	// header; the header is not re-serialized for verification.
	prefix, needsBase64, err := computeAuthDataPrefix(&sig)
	if err != nil {
		return 0, ErrCryptoFailure
	}

	pr := &payloadReader{ctx: ctx, r: payload}
	input, release := streamInput(prefix, needsBase64, pr)
	defer release()

	alg := sig.mergedHeaders().getSignatureAlgorithm()
	verr := streamVerifier.verifyPayloadStream(input, sig.Signature, alg)
	if pr.err != nil {
		return pr.n, fmt.Errorf("go-jose/go-jose: error reading payload: %w", pr.err)
	}
	if verr != nil {
		return pr.n, ErrCryptoFailure
	}
	return pr.n, nil
}
