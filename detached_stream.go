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
	"context"
	"encoding/base64"
	"errors"
	"fmt"
	"hash"
	"io"
	"strings"

	"github.com/go-jose/go-jose/v4/json"
)

// detachedStreamBufferSize is the size of the fixed buffer used to shuttle
// payload bytes between the caller's reader and the cryptographic backend. It
// bounds the memory used by the streaming APIs to a small constant that does
// not depend on the payload size.
const detachedStreamBufferSize = 32 * 1024

// maxEmptyReads is the number of consecutive reads returning (0, nil) that
// are tolerated before the streaming loop gives up. Mirrors io.ErrNoProgress
// handling in the standard library.
const maxEmptyReads = 100

// StreamSigner is implemented by signers that can sign a payload supplied as
// an io.Reader, without buffering the whole payload in memory.
//
// Signers produced by NewSigner and NewMultiSigner implement this interface.
// It is deliberately kept separate from Signer so that existing implementations
// of the Signer interface keep compiling.
//
// Streaming signing is supported for RS256/RS384/RS512, PS256/PS384/PS512,
// ES256/ES384/ES512 and HS256/HS384/HS512. Signers backed by algorithms
// whose primitive requires the full message (such as EdDSA or an
// OpaqueSigner) return ErrNotSupported.
type StreamSigner interface {
	// SignStream reads the payload from payload and returns a JWS object
	// representing a detached signature. The returned object has no payload;
	// use DetachedCompactSerialize to obtain the compact detached
	// serialization, or FullSerialize for the JSON representation.
	//
	// The payload is read exactly once. The context is checked before and
	// after every call to Read; a cancelled context stops the operation. Blocking
	// Read calls are not forcibly interrupted by this library: callers that
	// need to unblock a Read must arrange for the reader itself to be
	// cancellable, and they retain ownership of the reader and responsibility
	// for closing it.
	SignStream(ctx context.Context, payload io.Reader) (*JSONWebSignature, error)
}

// SignDetachedStream signs the payload read from payload using the given
// signer and returns a detached JWS object. It is a convenience wrapper for
// signers that implement StreamSigner (all signers returned by NewSigner and
// NewMultiSigner do).
//
// The payload is read exactly once and is never buffered in its entirety. The
// object returned by this function does not carry the payload; use its
// DetachedCompactSerialize method to produce the detached compact serialization.
func SignDetachedStream(ctx context.Context, signer Signer, payload io.Reader) (*JSONWebSignature, error) {
	streamSigner, ok := signer.(StreamSigner)
	if !ok {
		return nil, ErrNotSupported
	}
	return streamSigner.SignStream(ctx, payload)
}

// VerifyDetachedStream verifies a detached compact JWS against the payload
// read from payload. The payload is read exactly once.
//
// The signature algorithm allow list, the protected header's "b64" value, and
// the contents of the protected "crit" header are all validated before any
// payload byte is read. Unknown critical header parameters are rejected.
//
// The input must be a detached compact serialization of the form
// "<protected>..<signature>"; a serialization that embeds its payload is
// rejected before the reader is touched.
//
// The returned int64 is the number of payload bytes read from payload. On
// success the signature is authentic. The payload itself is never returned to
// the caller; a successful return only authenticates the stream that was
// consumed.
//
// Read errors are returned as-is (wrapped only where necessary with %w so
// errors.Is/errors.As remain usable) and are never reported as a cryptographic
// failure. A Read that returns n > 0 together with io.EOF has its n bytes
// processed before the operation completes.
func VerifyDetachedStream(
	ctx context.Context,
	detached string,
	payload io.Reader,
	verificationKey interface{},
	signatureAlgorithms []SignatureAlgorithm,
) (int64, error) {
	detached = stripWhitespace(detached)

	// Require the detached compact shape up front: exactly three parts with
	// an empty payload segment. This keeps an attached JWS from being silently
	// authenticated against an unrelated reader.
	parts := strings.Split(detached, tokenDelim)
	if len(parts) != 3 {
		return 0, fmt.Errorf("go-jose/go-jose: compact JWS format must have three parts")
	}
	if parts[1] != "" {
		return 0, errors.New("go-jose/go-jose: payload is not detached")
	}

	obj, err := parseSignedCompact(detached, nil, signatureAlgorithms)
	if err != nil {
		return 0, err
	}
	return obj.DetachedVerifyStream(ctx, payload, verificationKey)
}

// DetachedVerifyStream validates a detached signature over the stream supplied
// in payload. It operates on an object produced by one of the parsing functions,
// for example ParseSignedCompact on a detached compact serialization such as
// "<protected>..<signature>".
//
// Header rules (the algorithm allow list checked at parse time, the protected
// "b64" parameter, and the "crit" set) are validated before payload is read.
// The authentication data is built from the exact protected header encoding
// that was received; the header is not re-serialized.
//
// On success the return value is the number of payload bytes read. The
// unauthenticated payload is never exposed to the caller.
//
// The streaming path is available for signature algorithms that can be applied
// to incrementally hashed data: RS256/RS384/RS512, PS256/PS384/PS512,
// ES256/ES384/ES512 and HS256/HS384/HS512. Algorithms whose primitive requires
// the full message (for example EdDSA) return ErrNotSupported.
func (obj JSONWebSignature) DetachedVerifyStream(
	ctx context.Context,
	payload io.Reader,
	verificationKey interface{},
) (int64, error) {
	if payload == nil {
		return 0, errors.New("go-jose/go-jose: nil payload reader")
	}

	if len(obj.Signatures) != 1 {
		if len(obj.Signatures) == 0 {
			return 0, errors.New("go-jose/go-jose: no signatures in payload")
		}
		return 0, errors.New("go-jose/go-jose: too many signatures in payload; expecting only one")
	}

	if obj.payload != nil && len(obj.payload) != 0 {
		// An object parsed from an attached serialization already embeds its
		// payload; verifying against a separate reader would be ambiguous.
		return 0, errors.New("go-jose/go-jose: payload is not detached")
	}

	signature := obj.Signatures[0]

	// Per RFC 7515 section 4.1.11, "crit" must occur only in the protected
	// header; reject an unprotected critical header outright.
	if signature.header != nil {
		if err := signature.header.checkNoCritical(); err != nil {
			return 0, err
		}
	}

	if signature.protected == nil {
		return 0, errors.New("go-jose/go-jose: missing protected header")
	}

	// Reject unsupported critical header parameters before touching payload.
	if err := signature.protected.checkSupportedCritical(supportedCritical); err != nil {
		return 0, err
	}

	// Resolve the "b64" rule before touching payload. RFC 7797 only allows
	// b64=false when "b64" is listed as a critical extension.
	needsBase64, err := signature.protected.getB64()
	if err != nil {
		return 0, fmt.Errorf("go-jose/go-jose: invalid b64 header parameter: %w", err)
	}
	if !needsBase64 {
		crit, err := signature.protected.getCritical()
		if err != nil {
			return 0, err
		}
		critContainsB64 := false
		for _, name := range crit {
			if name == headerB64 {
				critContainsB64 = true
				break
			}
		}
		if !critContainsB64 {
			return 0, errors.New("go-jose/go-jose: b64 header parameter must be critical when b64 is false")
		}
	}

	headers := signature.mergedHeaders()
	alg := headers.getSignatureAlgorithm()

	key, err := tryJWKS(verificationKey, obj.headers()...)
	if err != nil {
		return 0, err
	}
	verifier, err := newVerifier(key)
	if err != nil {
		return 0, err
	}
	streamVerifier, ok := verifier.(streamCapableVerifier)
	if !ok {
		return 0, ErrNotSupported
	}

	digest, err := streamVerifier.newDigest(alg)
	if err != nil {
		return 0, err
	}

	// Use the exact encoding of the protected header that was received, never
	// a re-serialization of the parsed header.
	encodedProtected, err := receivedProtectedHeader(signature)
	if err != nil {
		return 0, err
	}

	if _, err := digest.Write(encodedProtected); err != nil {
		return 0, err
	}
	if _, err := digest.Write([]byte{'.'}); err != nil {
		return 0, err
	}

	sink := io.Writer(digest)
	var encoder io.WriteCloser
	if needsBase64 {
		encoder = base64.NewEncoder(base64.RawURLEncoding, digest)
		sink = encoder
	}
	defer closeEncoder(&encoder)

	read, err := streamPayload(ctx, payload, []io.Writer{sink})
	if err != nil {
		return read, err
	}

	closeEncoder(&encoder)

	if err := streamVerifier.verifyDigest(digest.Sum(nil), signature.Signature, alg); err != nil {
		return read, ErrCryptoFailure
	}

	return read, nil
}

// SignStream signs a payload read from an io.Reader. See StreamSigner.
func (gctx *genericSigner) SignStream(ctx context.Context, payload io.Reader) (*JSONWebSignature, error) {
	if payload == nil {
		return nil, errors.New("go-jose/go-jose: nil payload reader")
	}

	type recipientState struct {
		recipient    recipientSigInfo
		streamSigner streamCapableSigner
		protected    map[HeaderKey]interface{}
		needsBase64  bool
		digest       hash.Hash
		encoder      io.WriteCloser
	}

	states := make([]recipientState, len(gctx.recipients))

	// Ensure any base64 encoders created below are torn down if we exit early
	// (for example because a later recipient is unsupported or its key is
	// invalid). Base64 encoders hold no external resources, but closing them
	// deterministically releases their internal buffers.
	defer func() {
		for i := range states {
			closeEncoder(&states[i].encoder)
		}
	}()

	for i, recipient := range gctx.recipients {
		streamSigner, ok := recipient.signer.(streamCapableSigner)
		if !ok {
			return nil, ErrNotSupported
		}

		protected, serializedProtected, needsBase64, err := gctx.recipientHeaders(recipient)
		if err != nil {
			return nil, err
		}

		digest, err := streamSigner.newDigest(recipient.sigAlg)
		if err != nil {
			return nil, err
		}

		// The signing input starts with the base64url encoding of the exact
		// serialized protected header we return to the caller.
		if _, err := digest.Write([]byte(base64.RawURLEncoding.EncodeToString(serializedProtected))); err != nil {
			return nil, err
		}
		if _, err := digest.Write([]byte{'.'}); err != nil {
			return nil, err
		}

		state := recipientState{
			recipient:    recipient,
			streamSigner: streamSigner,
			protected:    protected,
			needsBase64:  needsBase64,
			digest:       digest,
		}
		if needsBase64 {
			state.encoder = base64.NewEncoder(base64.RawURLEncoding, digest)
		}
		states[i] = state
	}

	sinks := make([]io.Writer, len(states))
	for i := range states {
		if states[i].encoder != nil {
			sinks[i] = states[i].encoder
		} else {
			sinks[i] = states[i].digest
		}
	}

	// The payload is consumed exactly once and fanned out to every recipient.
	if _, err := streamPayload(ctx, payload, sinks); err != nil {
		return nil, err
	}

	obj := &JSONWebSignature{
		Signatures: make([]Signature, len(states)),
	}

	for i := range states {
		closeEncoder(&states[i].encoder)

		sigBytes, err := states[i].streamSigner.signDigest(states[i].digest.Sum(nil), states[i].recipient.sigAlg)
		if err != nil {
			return nil, err
		}

		signature := Signature{Signature: sigBytes}
		signature.protected = &rawHeader{}
		for k, v := range states[i].protected {
			b, err := json.Marshal(v)
			if err != nil {
				return nil, fmt.Errorf("go-jose/go-jose: Error marshalling item %#v: %v", k, err)
			}
			(*signature.protected)[k] = makeRawMessage(b)
		}

		// Surface the parsed views of the protected header as well, so callers
		// can inspect the algorithm without re-parsing. The unprotected raw
		// header stays nil so the object remains compact-serializable.
		if parsed, err := signature.protected.sanitized(); err == nil {
			signature.Protected = parsed
		}
		if merged, err := signature.mergedHeaders().sanitized(); err == nil {
			signature.Header = merged
		}

		obj.Signatures[i] = signature
	}

	return obj, nil
}

// streamPayload reads payload once, writing every chunk to each sink. It checks
// ctx before and after each Read. Read errors are returned unchanged.
//
// A Read returning n > 0 together with io.EOF has its n bytes delivered before
// the loop terminates successfully.
func streamPayload(ctx context.Context, payload io.Reader, sinks []io.Writer) (int64, error) {
	buf := make([]byte, detachedStreamBufferSize)
	var total int64
	emptyReads := 0

	for {
		if err := ctx.Err(); err != nil {
			return total, err
		}

		n, readErr := payload.Read(buf)
		if err := ctx.Err(); err != nil {
			return total, err
		}

		if n > 0 {
			emptyReads = 0
			chunk := buf[:n]
			for _, sink := range sinks {
				if _, err := sink.Write(chunk); err != nil {
					return total, err
				}
			}
			total += int64(n)
		} else if readErr == nil {
			emptyReads++
			if emptyReads >= maxEmptyReads {
				return total, io.ErrNoProgress
			}
		}

		if readErr != nil {
			if readErr == io.EOF {
				return total, nil
			}
			return total, readErr
		}
	}
}

// receivedProtectedHeader returns the base64url encoding of the protected
// header exactly as it was received. It falls back to re-encoding the parsed
// header only for objects that were not produced by the parser (for example
// hand-constructed objects). The original string is preferred because re-encoding
// can differ from the received bytes when the source used non-canonical base64
// padding or whitespace-tolerant encodings.
func receivedProtectedHeader(signature Signature) ([]byte, error) {
	if signature.original != nil && signature.original.protectedEncoded != "" {
		return []byte(signature.original.protectedEncoded), nil
	}
	if signature.original != nil && signature.original.Protected != nil {
		return []byte(signature.original.Protected.base64()), nil
	}
	if signature.protected != nil {
		return []byte(base64.RawURLEncoding.EncodeToString(mustSerializeJSON(signature.protected))), nil
	}
	return nil, errors.New("go-jose/go-jose: missing protected header")
}

func closeEncoder(encoder *io.WriteCloser) {
	if *encoder != nil {
		_ = (*encoder).Close()
		*encoder = nil
	}
}
