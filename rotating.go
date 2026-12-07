package scs

import (
	"bytes"
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"errors"
	"fmt"
	"regexp"
	"sync/atomic"
	"time"
)

var (
	rotatingKeyIDPattern = regexp.MustCompile(`^[A-Za-z0-9_-]{1,32}$`)
	rotatingMagic        = []byte("SCSENC1\x00")
	rotatingNonceSize    = 12
	rotatingGCMTagSize   = 16
)

var (
	errRotatingEnvelope   = errors.New("scs: invalid rotating codec envelope")
	errRotatingKeyMissing = errors.New("scs: key is not present in the codec key snapshot")
	errRotatingLegacy     = errors.New("scs: input is not a rotating codec envelope")
)

// rotatingSnapshot is an immutable set of keys that has been published by a
// RotatingCodec. Its maps and byte slices are private copies and must never be
// mutated after publication.
type rotatingSnapshot struct {
	primary     string
	keys        map[string][]byte
	allowLegacy bool
}

// RotatingCodec is a Codec which encrypts session data with AES-256-GCM and
// supports key rotation. Writes always use the current primary key; reads
// accept any key in the current snapshot.
type RotatingCodec struct {
	snapshot atomic.Value // *rotatingSnapshot
}

// NewRotatingCodec returns a codec which encrypts new session records with the
// primary key and can decrypt records using any of the keys in keys. Every key
// must be exactly 32 bytes and every key ID must match [A-Za-z0-9_-]{1,32}.
// The primary key must exist in keys.
//
// If allowLegacy is true, inputs which do not start with the envelope magic are
// decoded with GobCodec. Inputs which do start with the magic never fall back
// to gob.
func NewRotatingCodec(primary string, keys map[string][]byte, allowLegacy bool) (*RotatingCodec, error) {
	snap, err := buildRotatingSnapshot(primary, keys, allowLegacy)
	if err != nil {
		return nil, err
	}

	c := &RotatingCodec{}
	c.snapshot.Store(snap)
	return c, nil
}

// ReplaceKeys atomically replaces the key snapshot used by the codec. The
// allowLegacy setting is retained. A replacement which fails validation leaves
// the preceding snapshot intact.
func (c *RotatingCodec) ReplaceKeys(primary string, keys map[string][]byte) error {
	snap, err := buildRotatingSnapshot(primary, keys, c.current().allowLegacy)
	if err != nil {
		return err
	}

	c.snapshot.Store(snap)
	return nil
}

func buildRotatingSnapshot(primary string, keys map[string][]byte, allowLegacy bool) (*rotatingSnapshot, error) {
	if !rotatingKeyIDPattern.MatchString(primary) {
		return nil, fmt.Errorf("scs: invalid primary key ID %q", primary)
	}
	if _, ok := keys[primary]; !ok {
		return nil, fmt.Errorf("scs: primary key %q is missing", primary)
	}

	copied := make(map[string][]byte, len(keys))
	for id, key := range keys {
		if !rotatingKeyIDPattern.MatchString(id) {
			return nil, fmt.Errorf("scs: invalid key ID %q", id)
		}
		if len(key) != 32 {
			return nil, fmt.Errorf("scs: key %q must be exactly 32 bytes, got %d", id, len(key))
		}
		k := make([]byte, len(key))
		copy(k, key)
		copied[id] = k
	}

	return &rotatingSnapshot{
		primary:     primary,
		keys:        copied,
		allowLegacy: allowLegacy,
	}, nil
}

func (c *RotatingCodec) current() *rotatingSnapshot {
	return c.snapshot.Load().(*rotatingSnapshot)
}

// Encode encodes deadline and values and encrypts the result with the current
// primary key. Each call uses a single immutable snapshot and a fresh random
// nonce.
func (c *RotatingCodec) Encode(deadline time.Time, values map[string]interface{}) ([]byte, error) {
	snap := c.current()

	plain, err := (GobCodec{}).Encode(deadline, values)
	if err != nil {
		return nil, err
	}

	return sealRotatingEnvelope(snap, snap.primary, plain)
}

// Decode decrypts and decodes a session record. Only keys in the current
// snapshot are accepted. A migration candidate is discarded.
func (c *RotatingCodec) Decode(b []byte) (time.Time, map[string]interface{}, error) {
	snap := c.current()
	deadline, values, _, err := decodeRotatingSnapshot(snap, b)
	return deadline, values, err
}

// DecodeForMigration decodes a session record and, when the record was accepted
// from non-primary-key ciphertext or from allowed legacy gob plaintext, returns
// a replacement encryption using the same snapshot's primary key. Records which
// were already encrypted with the primary key return a nil candidate.
func (c *RotatingCodec) DecodeForMigration(b []byte) (time.Time, map[string]interface{}, []byte, error) {
	snap := c.current()
	return decodeRotatingSnapshot(snap, b)
}

func decodeRotatingSnapshot(snap *rotatingSnapshot, b []byte) (time.Time, map[string]interface{}, []byte, error) {
	if bytes.HasPrefix(b, rotatingMagic) {
		keyID, plain, err := openRotatingEnvelope(snap, b)
		if err != nil {
			return time.Time{}, nil, nil, err
		}

		deadline, values, err := (GobCodec{}).Decode(plain)
		if err != nil {
			return time.Time{}, nil, nil, err
		}

		if keyID == snap.primary {
			return deadline, values, nil, nil
		}

		candidate, err := sealRotatingEnvelope(snap, snap.primary, plain)
		if err != nil {
			return time.Time{}, nil, nil, err
		}
		return deadline, values, candidate, nil
	}

	if !snap.allowLegacy {
		return time.Time{}, nil, nil, errRotatingLegacy
	}

	deadline, values, err := (GobCodec{}).Decode(b)
	if err != nil {
		return time.Time{}, nil, nil, err
	}

	candidate, err := sealRotatingEnvelope(snap, snap.primary, b)
	if err != nil {
		return time.Time{}, nil, nil, err
	}
	return deadline, values, candidate, nil
}

func sealRotatingEnvelope(snap *rotatingSnapshot, keyID string, plain []byte) ([]byte, error) {
	key, ok := snap.keys[keyID]
	if !ok {
		return nil, errRotatingKeyMissing
	}

	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return nil, err
	}

	prefix := make([]byte, 0, len(rotatingMagic)+1+len(keyID))
	prefix = append(prefix, rotatingMagic...)
	prefix = append(prefix, byte(len(keyID)))
	prefix = append(prefix, keyID...)

	nonce := make([]byte, rotatingNonceSize)
	if _, err := rand.Read(nonce); err != nil {
		return nil, err
	}

	out := make([]byte, 0, len(prefix)+rotatingNonceSize+len(plain)+rotatingGCMTagSize)
	out = append(out, prefix...)
	out = append(out, nonce...)
	out = append(out, gcm.Seal(nil, nonce, plain, prefix)...)
	return out, nil
}

func openRotatingEnvelope(snap *rotatingSnapshot, b []byte) (string, []byte, error) {
	if len(b) < len(rotatingMagic)+1 {
		return "", nil, errRotatingEnvelope
	}

	idLen := int(b[len(rotatingMagic)])
	if idLen < 1 || idLen > 32 {
		return "", nil, errRotatingEnvelope
	}
	if len(b) < len(rotatingMagic)+1+idLen {
		return "", nil, errRotatingEnvelope
	}

	keyID := string(b[len(rotatingMagic)+1 : len(rotatingMagic)+1+idLen])
	key, ok := snap.keys[keyID]
	if !ok {
		return "", nil, errRotatingKeyMissing
	}

	prefixEnd := len(rotatingMagic) + 1 + idLen
	if len(b) < prefixEnd+rotatingNonceSize+rotatingGCMTagSize {
		return "", nil, errRotatingEnvelope
	}

	prefix := b[:prefixEnd]
	nonce := b[prefixEnd : prefixEnd+rotatingNonceSize]
	ciphertext := b[prefixEnd+rotatingNonceSize:]

	block, err := aes.NewCipher(key)
	if err != nil {
		return "", nil, err
	}
	gcm, err := cipher.NewGCM(block)
	if err != nil {
		return "", nil, err
	}

	plain, err := gcm.Open(nil, nonce, ciphertext, prefix)
	if err != nil {
		return "", nil, err
	}
	return keyID, plain, nil
}
