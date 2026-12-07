package app

import (
	"bytes"
	"crypto/ed25519"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"sort"
	"strconv"
	"strings"
	"unicode/utf8"
)

const (
	provenanceMarker = "人工构造的公开合成输入"
	maxBodyBytes     = 8192
	maxTime          = int64(1)<<53 - 1
	maxCertificates  = 18
	maxKeys          = 12
	maxDistinctKeys  = 8
	maxResources     = 8
	maxActions       = 3
	maxSignatures    = 12
	maxBranches      = 4
	maxSubjects      = 4
	maxPath          = 4
	maxNamePairs     = 32
)

// ---------------------------------------------------------------------------------
// Wire / project types

type ProjectJSON struct {
	Provenance   string         `json:"provenance"`
	Keys         []KeyJSON      `json:"keys"`
	Resources    []ResourceJSON `json:"resources"`
	Actions      []string       `json:"actions"`
	Anchors      []AnchorJSON   `json:"anchors"`
	Certificates []CertJSON     `json:"certificates"`
	Query        *QueryJSON     `json:"query,omitempty"`
}

type KeyJSON struct {
	ID        string `json:"id"`
	PublicKey string `json:"publicKey"`
}

type ResourceJSON struct {
	ID     string `json:"id"`
	Parent string `json:"parent"`
}

type AnchorJSON struct {
	Key      string   `json:"key"`
	Actions  []string `json:"actions"`
	Scope    string   `json:"scope"`
	Delegate bool     `json:"delegate"`
}

type CertJSON struct {
	ID         string          `json:"id"`
	Body       string          `json:"body"`
	Signatures []SignatureJSON `json:"signatures"`
}

type SignatureJSON struct {
	Key       string `json:"key"`
	Signature string `json:"signature"`
}

type QueryJSON struct {
	Key             string   `json:"key"`
	Action          string   `json:"action"`
	Resource        string   `json:"resource"`
	Time            int64    `json:"time"`
	RequireDelegate bool     `json:"requireDelegate"`
	Disabled        []string `json:"disabled,omitempty"`
}

type Query struct {
	Key             string
	Action          string
	Resource        string
	Time            int64
	RequireDelegate bool
	Disabled        []string
}

// -----------------------------------------------------------------------------
// Strict JSON helpers

// checkNoDuplicateKeys walks every JSON value and rejects duplicate object keys.
func checkNoDuplicateKeys(raw []byte) error {
	dec := json.NewDecoder(bytes.NewReader(raw))
	dec.UseNumber()
	var walk func() error
	walk = func() error {
		tok, err := dec.Token()
		if err != nil {
			return err
		}
		switch d := tok.(type) {
		case json.Delim:
			switch d {
			case '{':
				seen := map[string]bool{}
				for dec.More() {
					kt, err := dec.Token()
					if err != nil {
						return err
					}
					k, ok := kt.(string)
					if !ok {
						return errors.New("object key is not a string")
					}
					if seen[k] {
						return fmt.Errorf("duplicate JSON key %q", k)
					}
					seen[k] = true
					if err := walk(); err != nil {
						return err
					}
				}
				if _, err := dec.Token(); err != nil {
					return err
				}
			case '[':
				for dec.More() {
					if err := walk(); err != nil {
						return err
					}
				}
				if _, err := dec.Token(); err != nil {
					return err
				}
			default:
				return errors.New("unexpected JSON delimiter")
			}
		}
		return nil
	}
	if err := walk(); err != nil {
		return err
	}
	if _, err := dec.Token(); err != io.EOF {
		if err == nil {
			return errors.New("trailing JSON data")
		}
		return err
	}
	return nil
}

func decodeStrict(raw []byte, dst interface{}) error {
	if len(raw) == 0 {
		return errors.New("empty JSON")
	}
	if !utf8.Valid(raw) {
		return errors.New("JSON is not valid UTF-8")
	}
	if err := checkNoDuplicateKeys(raw); err != nil {
		return err
	}
	dec := json.NewDecoder(bytes.NewReader(raw))
	dec.UseNumber()
	dec.DisallowUnknownFields()
	if err := dec.Decode(dst); err != nil {
		return err
	}
	var extra interface{}
	if err := dec.Decode(&extra); err != io.EOF {
		if err == nil {
			return errors.New("trailing JSON data")
		}
		return err
	}
	return nil
}

func objectRaw(raw json.RawMessage, what string) (map[string]json.RawMessage, error) {
	var m map[string]json.RawMessage
	if err := json.Unmarshal(raw, &m); err != nil {
		return nil, fmt.Errorf("%s: not a JSON object", what)
	}
	if m == nil {
		return nil, fmt.Errorf("%s: not a JSON object", what)
	}
	return m, nil
}

func arrayRaw(raw json.RawMessage, what string) ([]json.RawMessage, error) {
	var a []json.RawMessage
	if err := json.Unmarshal(raw, &a); err != nil {
		return nil, fmt.Errorf("%s: not a JSON array", what)
	}
	if a == nil {
		return nil, fmt.Errorf("%s: not a JSON array", what)
	}
	return a, nil
}

func decodeString(raw json.RawMessage, what string) (string, error) {
	var s string
	if err := json.Unmarshal(raw, &s); err != nil {
		return "", fmt.Errorf("%s must be a string", what)
	}
	return s, nil
}

func decodeBool(raw json.RawMessage, what string) (bool, error) {
	var b bool
	if err := json.Unmarshal(raw, &b); err != nil {
		return false, fmt.Errorf("%s must be a boolean", what)
	}
	return b, nil
}

func decodeInt(raw json.RawMessage, what string) (int64, error) {
	var v interface{}
	dec := json.NewDecoder(bytes.NewReader(raw))
	dec.UseNumber()
	if err := dec.Decode(&v); err != nil {
		return 0, fmt.Errorf("%s must be an integer", what)
	}
	n, ok := v.(json.Number)
	if !ok {
		return 0, fmt.Errorf("%s must be a non-negative integer", what)
	}
	s := string(n)
	if s == "" {
		return 0, fmt.Errorf("%s must be an integer", what)
	}
	if s[0] == '-' || s[0] == '+' {
		return 0, fmt.Errorf("%s must be a non-negative integer", what)
	}
	for _, r := range s {
		if r < '0' || r > '9' {
			return 0, fmt.Errorf("%s must be an integer", what)
		}
	}
	val, err := strconv.ParseInt(s, 10, 64)
	if err != nil || val < 0 || val > maxTime {
		return 0, fmt.Errorf("%s out of range", what)
	}
	return val, nil
}

func validID(s string) bool {
	if len(s) < 1 || len(s) > 32 {
		return false
	}
	c := s[0]
	if !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
		return false
	}
	for i := 1; i < len(s); i++ {
		c = s[i]
		if (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' {
			continue
		}
		return false
	}
	return true
}

func decodeB64(s string) ([]byte, error) {
	return base64.StdEncoding.DecodeString(s)
}

// -----------------------------------------------------------------------------
// Request body / atom forms

type atom struct {
	Key   string
	Base  string
	Names []string
}

func (a atom) isKey() bool { return a.Key != "" }

func parseAtom(raw json.RawMessage, what string) (atom, error) {
	m, err := objectRaw(raw, what)
	if err != nil {
		return atom{}, err
	}
	if len(m) == 0 {
		return atom{}, fmt.Errorf("%s: empty atom", what)
	}
	if _, hasKey := m["key"]; hasKey {
		if len(m) != 1 {
			return atom{}, fmt.Errorf("%s: atom mixes key and name-path fields", what)
		}
		id, err := decodeString(m["key"], what+".key")
		if err != nil {
			return atom{}, err
		}
		if !validID(id) {
			return atom{}, fmt.Errorf("%s: invalid key identifier", what)
		}
		return atom{Key: id}, nil
	}
	if _, hasBase := m["base"]; hasBase {
		if len(m) != 2 {
			return atom{}, fmt.Errorf("%s: unknown atom field", what)
		}
		base, err := decodeString(m["base"], what+".base")
		if err != nil {
			return atom{}, err
		}
		if !validID(base) {
			return atom{}, fmt.Errorf("%s: invalid base identifier", what)
		}
		namesRaw, err := arrayRaw(m["names"], what+".names")
		if err != nil {
			return atom{}, err
		}
		if len(namesRaw) < 1 || len(namesRaw) > maxPath {
			return atom{}, fmt.Errorf("%s: name path must have 1..%d entries", what, maxPath)
		}
		names := make([]string, 0, len(namesRaw))
		for i, nr := range namesRaw {
			n, err := decodeString(nr, fmt.Sprintf("%s.names[%d]", what, i))
			if err != nil {
				return atom{}, err
			}
			if !validID(n) {
				return atom{}, fmt.Errorf("%s: invalid local name", what)
			}
			names = append(names, n)
		}
		return atom{Base: base, Names: names}, nil
	}
	return atom{}, fmt.Errorf("%s: atom must be exactly {key} or {base,names}", what)
}

type nameBody struct {
	ID        string
	Issuer    string
	Name      string
	Subject   atom
	NotBefore int64
	NotAfter  int64
}

type grantBody struct {
	ID        string
	Issuers   []atom
	Threshold int
	Subjects  []atom
	Actions   []string
	Scope     string
	Delegate  bool
	NotBefore int64
	NotAfter  int64
}

type parsedBody struct {
	Kind  string
	Name  *nameBody
	Grant *grantBody
}

func parseBody(raw []byte, outerID string) (*parsedBody, error) {
	if !utf8.Valid(raw) {
		return nil, errors.New("body is not valid UTF-8")
	}
	if err := checkNoDuplicateKeys(raw); err != nil {
		return nil, fmt.Errorf("body is invalid JSON: %v", err)
	}
	m, err := objectRaw(raw, "body")
	if err != nil {
		return nil, err
	}
	kindRaw, ok := m["kind"]
	if !ok {
		return nil, errors.New("body missing kind")
	}
	kind, err := decodeString(kindRaw, "body.kind")
	if err != nil {
		return nil, err
	}
	switch kind {
	case "name":
		return parseNameBody(m, outerID)
	case "grant":
		return parseGrantBody(m, outerID)
	default:
		return nil, fmt.Errorf("unknown certificate kind %q", kind)
	}
}

func requireFields(m map[string]json.RawMessage, required []string, what string) error {
	for _, f := range required {
		if _, ok := m[f]; !ok {
			return fmt.Errorf("%s: missing field %q", what, f)
		}
	}
	if len(m) != len(required) {
		return fmt.Errorf("%s: unknown field", what)
	}
	return nil
}

func parseValidity(m map[string]json.RawMessage, what string) (int64, int64, error) {
	nb, err := decodeInt(m["notBefore"], what+".notBefore")
	if err != nil {
		return 0, 0, err
	}
	na, err := decodeInt(m["notAfter"], what+".notAfter")
	if err != nil {
		return 0, 0, err
	}
	if nb >= na {
		return 0, 0, fmt.Errorf("%s: notBefore must be less than notAfter", what)
	}
	return nb, na, nil
}

func parseNameBody(m map[string]json.RawMessage, outerID string) (*parsedBody, error) {
	if err := requireFields(m, []string{"kind", "id", "issuer", "name", "subject", "notBefore", "notAfter"}, "name body"); err != nil {
		return nil, err
	}
	id, err := decodeString(m["id"], "body.id")
	if err != nil {
		return nil, err
	}
	if !validID(id) {
		return nil, errors.New("body.id is not a valid identifier")
	}
	if id != outerID {
		return nil, errors.New("outer certificate id does not match body.id")
	}
	issuer, err := decodeString(m["issuer"], "body.issuer")
	if err != nil {
		return nil, err
	}
	if !validID(issuer) {
		return nil, errors.New("body.issuer is not a valid identifier")
	}
	name, err := decodeString(m["name"], "body.name")
	if err != nil {
		return nil, err
	}
	if !validID(name) {
		return nil, errors.New("body.name is not a valid identifier")
	}
	subject, err := parseAtom(m["subject"], "body.subject")
	if err != nil {
		return nil, err
	}
	nb, na, err := parseValidity(m, "name body")
	if err != nil {
		return nil, err
	}
	return &parsedBody{Kind: "name", Name: &nameBody{ID: id, Issuer: issuer, Name: name, Subject: subject, NotBefore: nb, NotAfter: na}}, nil
}

func parseGrantBody(m map[string]json.RawMessage, outerID string) (*parsedBody, error) {
	if err := requireFields(m, []string{"kind", "id", "issuers", "threshold", "subjects", "actions", "scope", "delegate", "notBefore", "notAfter"}, "grant body"); err != nil {
		return nil, err
	}
	id, err := decodeString(m["id"], "body.id")
	if err != nil {
		return nil, err
	}
	if !validID(id) {
		return nil, errors.New("body.id is not a valid identifier")
	}
	if id != outerID {
		return nil, errors.New("outer certificate id does not match body.id")
	}
	issuersRaw, err := arrayRaw(m["issuers"], "body.issuers")
	if err != nil {
		return nil, err
	}
	if len(issuersRaw) < 1 || len(issuersRaw) > maxBranches {
		return nil, fmt.Errorf("body.issuers must have 1..%d entries", maxBranches)
	}
	issuers := make([]atom, 0, len(issuersRaw))
	for i, ar := range issuersRaw {
		a, err := parseAtom(ar, fmt.Sprintf("body.issuers[%d]", i))
		if err != nil {
			return nil, err
		}
		issuers = append(issuers, a)
	}
	threshold, err := decodeInt(m["threshold"], "body.threshold")
	if err != nil {
		return nil, err
	}
	if int(threshold) < 1 || int(threshold) > len(issuers) {
		return nil, errors.New("body.threshold must be between 1 and number of issuer branches")
	}
	subjectsRaw, err := arrayRaw(m["subjects"], "body.subjects")
	if err != nil {
		return nil, err
	}
	if len(subjectsRaw) < 1 || len(subjectsRaw) > maxSubjects {
		return nil, fmt.Errorf("body.subjects must have 1..%d entries", maxSubjects)
	}
	subjects := make([]atom, 0, len(subjectsRaw))
	for i, sr := range subjectsRaw {
		a, err := parseAtom(sr, fmt.Sprintf("body.subjects[%d]", i))
		if err != nil {
			return nil, err
		}
		subjects = append(subjects, a)
	}
	actionsRaw, err := arrayRaw(m["actions"], "body.actions")
	if err != nil {
		return nil, err
	}
	if len(actionsRaw) < 1 || len(actionsRaw) > maxActions {
		return nil, fmt.Errorf("body.actions must have 1..%d entries", maxActions)
	}
	actions := make([]string, 0, len(actionsRaw))
	seenAction := map[string]bool{}
	for i, ar := range actionsRaw {
		a, err := decodeString(ar, fmt.Sprintf("body.actions[%d]", i))
		if err != nil {
			return nil, err
		}
		if !validID(a) {
			return nil, errors.New("body.actions contains an invalid identifier")
		}
		if seenAction[a] {
			return nil, errors.New("body.actions must be unique")
		}
		seenAction[a] = true
		actions = append(actions, a)
	}
	scope, err := decodeString(m["scope"], "body.scope")
	if err != nil {
		return nil, err
	}
	if !validID(scope) {
		return nil, errors.New("body.scope is not a valid identifier")
	}
	deleg, err := decodeBool(m["delegate"], "body.delegate")
	if err != nil {
		return nil, err
	}
	nb, na, err := parseValidity(m, "grant body")
	if err != nil {
		return nil, err
	}
	return &parsedBody{Kind: "grant", Grant: &grantBody{
		ID: id, Issuers: issuers, Threshold: int(threshold), Subjects: subjects,
		Actions: actions, Scope: scope, Delegate: deleg, NotBefore: nb, NotAfter: na,
	}}, nil
}

// -----------------------------------------------------------------------------
// Project parsing / validation

type keyIn struct {
	ID        *string `json:"id"`
	PublicKey *string `json:"publicKey"`
}
type resourceIn struct {
	ID     *string `json:"id"`
	Parent *string `json:"parent"`
}
type anchorIn struct {
	Key      *string   `json:"key"`
	Actions  *[]string `json:"actions"`
	Scope    *string   `json:"scope"`
	Delegate *bool     `json:"delegate"`
}
type signatureIn struct {
	Key       *string `json:"key"`
	Signature *string `json:"signature"`
}
type certIn struct {
	ID         *string        `json:"id"`
	Body       *string        `json:"body"`
	Signatures *[]signatureIn `json:"signatures"`
}
type queryIn struct {
	Key             *string         `json:"key"`
	Action          *string         `json:"action"`
	Resource        *string         `json:"resource"`
	Time            json.RawMessage `json:"time"`
	RequireDelegate *bool           `json:"requireDelegate"`
	Disabled        *[]string       `json:"disabled"`
}

type projectIn struct {
	Provenance   *string         `json:"provenance"`
	Keys         *[]keyIn        `json:"keys"`
	Resources    *[]resourceIn   `json:"resources"`
	Actions      *[]string       `json:"actions"`
	Anchors      *[]anchorIn     `json:"anchors"`
	Certificates *[]certIn       `json:"certificates"`
	Query        json.RawMessage `json:"query"`
}

func parseProjectJSON(raw []byte) (*ProjectJSON, error) {
	var in projectIn
	if err := decodeStrict(raw, &in); err != nil {
		return nil, err
	}
	if in.Provenance == nil {
		return nil, errors.New("missing provenance")
	}
	if *in.Provenance != provenanceMarker {
		return nil, errors.New("provenance is not the public synthetic marker")
	}
	if in.Keys == nil || in.Resources == nil || in.Actions == nil || in.Anchors == nil || in.Certificates == nil {
		return nil, errors.New("project is missing a required top-level array")
	}
	p := &ProjectJSON{Provenance: *in.Provenance}
	// keys
	if len(*in.Keys) > maxKeys {
		return nil, fmt.Errorf("too many keys (%d > %d)", len(*in.Keys), maxKeys)
	}
	seenKey := map[string]bool{}
	pubs := map[string]bool{}
	for i, k := range *in.Keys {
		if k.ID == nil || k.PublicKey == nil {
			return nil, fmt.Errorf("keys[%d] missing id or publicKey", i)
		}
		if !validID(*k.ID) {
			return nil, fmt.Errorf("keys[%d]: invalid id", i)
		}
		if seenKey[*k.ID] {
			return nil, fmt.Errorf("duplicate key id %q", *k.ID)
		}
		seenKey[*k.ID] = true
		raw, err := decodeB64(*k.PublicKey)
		if err != nil || len(raw) != ed25519.PublicKeySize {
			return nil, fmt.Errorf("keys[%d]: publicKey must be standard base64 of 32 bytes", i)
		}
		pubs[hex.EncodeToString(raw)] = true
		p.Keys = append(p.Keys, KeyJSON{ID: *k.ID, PublicKey: *k.PublicKey})
	}
	if len(pubs) > maxDistinctKeys {
		return nil, fmt.Errorf("too many distinct public keys (%d > %d)", len(pubs), maxDistinctKeys)
	}
	// resources
	if len(*in.Resources) > maxResources {
		return nil, fmt.Errorf("too many resources (%d > %d)", len(*in.Resources), maxResources)
	}
	seenRes := map[string]bool{}
	resParent := map[string]string{}
	roots := 0
	for i, r := range *in.Resources {
		if r.ID == nil || r.Parent == nil {
			return nil, fmt.Errorf("resources[%d] missing id or parent", i)
		}
		if !validID(*r.ID) {
			return nil, fmt.Errorf("resources[%d]: invalid id", i)
		}
		if seenRes[*r.ID] {
			return nil, fmt.Errorf("duplicate resource id %q", *r.ID)
		}
		seenRes[*r.ID] = true
		if *r.Parent != "" && !validID(*r.Parent) {
			return nil, fmt.Errorf("resources[%d]: invalid parent", i)
		}
		if *r.Parent == "" {
			roots++
		}
		resParent[*r.ID] = *r.Parent
		p.Resources = append(p.Resources, ResourceJSON{ID: *r.ID, Parent: *r.Parent})
	}
	if len(p.Resources) > 0 && roots != 1 {
		return nil, fmt.Errorf("resource tree must have exactly one root, got %d", roots)
	}
	for id, parent := range resParent {
		if parent != "" && !seenRes[parent] {
			return nil, fmt.Errorf("resource %q references missing parent %q", id, parent)
		}
	}
	for id := range resParent {
		seen := map[string]bool{}
		cur := id
		for cur != "" {
			if seen[cur] {
				return nil, fmt.Errorf("resource parent cycle involving %q", id)
			}
			seen[cur] = true
			parent, ok := resParent[cur]
			if !ok {
				return nil, fmt.Errorf("resource %q references missing parent", cur)
			}
			cur = parent
		}
	}
	// actions
	if len(*in.Actions) < 1 || len(*in.Actions) > maxActions {
		return nil, fmt.Errorf("actions must have 1..%d entries", maxActions)
	}
	seenAction := map[string]bool{}
	for i, a := range *in.Actions {
		if !validID(a) {
			return nil, fmt.Errorf("actions[%d]: invalid id", i)
		}
		if seenAction[a] {
			return nil, fmt.Errorf("duplicate action id %q", a)
		}
		seenAction[a] = true
	}
	p.Actions = append([]string{}, (*in.Actions)...)
	// anchors
	for i, a := range *in.Anchors {
		if a.Key == nil || a.Actions == nil || a.Scope == nil || a.Delegate == nil {
			return nil, fmt.Errorf("anchors[%d] missing a required field", i)
		}
		if !validID(*a.Key) {
			return nil, fmt.Errorf("anchors[%d]: invalid key", i)
		}
		if !seenKey[*a.Key] {
			return nil, fmt.Errorf("anchors[%d]: unknown key %q", i, *a.Key)
		}
		if len(*a.Actions) < 1 || len(*a.Actions) > maxActions {
			return nil, fmt.Errorf("anchors[%d]: actions must have 1..%d entries", i, maxActions)
		}
		seen := map[string]bool{}
		for _, act := range *a.Actions {
			if !validID(act) || !seenAction[act] {
				return nil, fmt.Errorf("anchors[%d]: unknown or invalid action %q", i, act)
			}
			if seen[act] {
				return nil, fmt.Errorf("anchors[%d]: duplicate action %q", i, act)
			}
			seen[act] = true
		}
		if !validID(*a.Scope) || !seenRes[*a.Scope] {
			return nil, fmt.Errorf("anchors[%d]: unknown or invalid scope %q", i, *a.Scope)
		}
		p.Anchors = append(p.Anchors, AnchorJSON{Key: *a.Key, Actions: append([]string{}, (*a.Actions)...), Scope: *a.Scope, Delegate: *a.Delegate})
	}
	// certificates
	if len(*in.Certificates) > maxCertificates {
		return nil, fmt.Errorf("too many certificates (%d > %d)", len(*in.Certificates), maxCertificates)
	}
	seenCert := map[string]bool{}
	for i, c := range *in.Certificates {
		if c.ID == nil || c.Body == nil || c.Signatures == nil {
			return nil, fmt.Errorf("certificates[%d] missing a required field", i)
		}
		if !validID(*c.ID) {
			return nil, fmt.Errorf("certificates[%d]: invalid id", i)
		}
		if seenCert[*c.ID] {
			return nil, fmt.Errorf("duplicate certificate id %q", *c.ID)
		}
		seenCert[*c.ID] = true
		if len(*c.Signatures) > maxSignatures {
			return nil, fmt.Errorf("certificates[%d]: too many signatures", i)
		}
		cj := CertJSON{ID: *c.ID, Body: *c.Body, Signatures: []SignatureJSON{}}
		for j, s := range *c.Signatures {
			if s.Key == nil || s.Signature == nil {
				return nil, fmt.Errorf("certificates[%d].signatures[%d] missing key or signature", i, j)
			}
			cj.Signatures = append(cj.Signatures, SignatureJSON{Key: *s.Key, Signature: *s.Signature})
		}
		p.Certificates = append(p.Certificates, cj)
	}
	// query (optional, never grants anything)
	if len(in.Query) > 0 && string(bytes.TrimSpace(in.Query)) != "null" {
		q, err := parseQueryRaw(in.Query)
		if err != nil {
			return nil, err
		}
		p.Query = q
	}
	return p, nil
}

func parseQueryRaw(raw []byte) (*QueryJSON, error) {
	q, err := parseQueryStrict(raw)
	if err != nil {
		return nil, err
	}
	return q, nil
}

func parseQueryStrict(raw []byte) (*QueryJSON, error) {
	var in queryIn
	if err := decodeStrict(raw, &in); err != nil {
		return nil, err
	}
	if in.Key == nil || in.Action == nil || in.Resource == nil || len(in.Time) == 0 {
		return nil, errors.New("query is missing key, action, resource, or time")
	}
	if !validID(*in.Key) || !validID(*in.Action) || !validID(*in.Resource) {
		return nil, errors.New("query contains an invalid identifier")
	}
	t, err := decodeInt(in.Time, "query.time")
	if err != nil {
		return nil, err
	}
	q := &QueryJSON{Key: *in.Key, Action: *in.Action, Resource: *in.Resource, Time: t}
	if in.RequireDelegate != nil {
		q.RequireDelegate = *in.RequireDelegate
	}
	if in.Disabled != nil {
		q.Disabled = append([]string{}, (*in.Disabled)...)
	}
	return q, nil
}

func (p *ProjectJSON) toQueryJSON(q *Query) *QueryJSON {
	if q == nil {
		return nil
	}
	return &QueryJSON{Key: q.Key, Action: q.Action, Resource: q.Resource, Time: q.Time, RequireDelegate: q.RequireDelegate, Disabled: append([]string{}, q.Disabled...)}
}

// -----------------------------------------------------------------------------
// Compiled project

type compKey struct {
	ID  string
	Pub []byte
	Hex string
}

type compResource struct {
	ID     string
	Parent string
}

type compAnchor struct {
	KeyHex    string
	Actions   []string
	Scope     string
	Delegate  bool
	ActionSet map[string]bool
}

type compCert struct {
	ID        string
	Index     int
	RawBody   []byte
	Body      *parsedBody
	BodyErr   error
	RefErr    error
	ValidSigs []string
	BadSigs   []string
	ValidPubs map[string]bool
	Outer     CertJSON
}

type compiledProject struct {
	JSON        *ProjectJSON
	Keys        map[string]*compKey
	PubCanon    map[string]string // pub hex -> smallest alias id
	PubIDs      map[string][]string
	Resources   map[string]*compResource
	Children    map[string][]string
	Actions     map[string]bool
	ActionOrder []string
	Anchors     []compAnchor
	Certs       []*compCert
	CertByID    map[string]*compCert
}

func compileProject(p *ProjectJSON) (*compiledProject, error) {
	cp := &compiledProject{
		JSON:      p,
		Keys:      map[string]*compKey{},
		PubCanon:  map[string]string{},
		PubIDs:    map[string][]string{},
		Resources: map[string]*compResource{},
		Children:  map[string][]string{},
		Actions:   map[string]bool{},
		CertByID:  map[string]*compCert{},
	}
	for _, k := range p.Keys {
		raw, err := decodeB64(k.PublicKey)
		if err != nil || len(raw) != ed25519.PublicKeySize {
			return nil, fmt.Errorf("key %q has invalid publicKey", k.ID)
		}
		h := hex.EncodeToString(raw)
		cp.Keys[k.ID] = &compKey{ID: k.ID, Pub: raw, Hex: h}
		cp.PubIDs[h] = append(cp.PubIDs[h], k.ID)
	}
	for h, ids := range cp.PubIDs {
		sort.Strings(ids)
		cp.PubIDs[h] = ids
		cp.PubCanon[h] = ids[0]
	}
	for _, r := range p.Resources {
		cp.Resources[r.ID] = &compResource{ID: r.ID, Parent: r.Parent}
	}
	for _, r := range p.Resources {
		if r.Parent != "" {
			cp.Children[r.Parent] = append(cp.Children[r.Parent], r.ID)
		}
	}
	for id := range cp.Children {
		sort.Strings(cp.Children[id])
	}
	for _, a := range p.Actions {
		cp.Actions[a] = true
		cp.ActionOrder = append(cp.ActionOrder, a)
	}
	sort.Strings(cp.ActionOrder)
	for _, a := range p.Anchors {
		k := cp.Keys[a.Key]
		if k == nil {
			return nil, fmt.Errorf("anchor references unknown key %q", a.Key)
		}
		ca := compAnchor{KeyHex: k.Hex, Actions: append([]string{}, a.Actions...), Scope: a.Scope, Delegate: a.Delegate, ActionSet: map[string]bool{}}
		for _, act := range a.Actions {
			ca.ActionSet[act] = true
		}
		sort.Strings(ca.Actions)
		cp.Anchors = append(cp.Anchors, ca)
	}
	sort.Slice(cp.Anchors, func(i, j int) bool {
		if cp.Anchors[i].KeyHex != cp.Anchors[j].KeyHex {
			return cp.Anchors[i].KeyHex < cp.Anchors[j].KeyHex
		}
		if cp.Anchors[i].Scope != cp.Anchors[j].Scope {
			return cp.Anchors[i].Scope < cp.Anchors[j].Scope
		}
		return strings.Join(cp.Anchors[i].Actions, ",") < strings.Join(cp.Anchors[j].Actions, ",")
	})
	// certificates
	for i, cj := range p.Certificates {
		c := &compCert{ID: cj.ID, Index: i, Outer: cj, ValidPubs: map[string]bool{}}
		rawBody, err := decodeB64(cj.Body)
		if err != nil {
			c.BodyErr = errors.New("body is not standard base64")
		} else if len(rawBody) > maxBodyBytes {
			c.BodyErr = fmt.Errorf("body exceeds %d bytes", maxBodyBytes)
		} else {
			c.RawBody = rawBody
			if !utf8.Valid(rawBody) {
				c.BodyErr = errors.New("body is not valid UTF-8")
			} else {
				body, berr := parseBody(rawBody, cj.ID)
				if berr != nil {
					c.BodyErr = berr
				} else {
					c.Body = body
				}
			}
		}
		// signature diagnostics (raw-body verification, never re-encoding)
		seenValid := map[string]bool{}
		seenBad := map[string]bool{}
		for _, s := range cj.Signatures {
			k := cp.Keys[s.Key]
			if k == nil {
				addHint(seenBad, "unknown_key:"+s.Key)
				continue
			}
			sig, err := decodeB64(s.Signature)
			if err != nil {
				addHint(seenBad, "bad_base64:"+s.Key)
				continue
			}
			if len(sig) != ed25519.SignatureSize {
				addHint(seenBad, "bad_length:"+s.Key)
				continue
			}
			if c.RawBody == nil {
				addHint(seenBad, "no_body:"+s.Key)
				continue
			}
			if ed25519.Verify(ed25519.PublicKey(k.Pub), c.RawBody, sig) {
				if !seenValid[s.Key] {
					seenValid[s.Key] = true
					c.ValidSigs = append(c.ValidSigs, s.Key)
				}
				c.ValidPubs[k.Hex] = true
			} else {
				addHint(seenBad, "verify_failed:"+s.Key)
			}
		}
		sort.Strings(c.ValidSigs)
		for h := range seenBad {
			c.BadSigs = append(c.BadSigs, h)
		}
		sort.Strings(c.BadSigs)
		if c.Body != nil {
			c.RefErr = referenceError(cp, c.Body)
		}
		cp.Certs = append(cp.Certs, c)
		cp.CertByID[c.ID] = c
	}
	sort.Slice(cp.Certs, func(i, j int) bool { return cp.Certs[i].ID < cp.Certs[j].ID })
	// model bound: at most 32 distinct (real issuer public key, local name) pairs
	namePairs := map[string]bool{}
	for _, c := range cp.Certs {
		if c.Body == nil || c.Body.Kind != "name" {
			continue
		}
		issuer := cp.Keys[c.Body.Name.Issuer]
		if issuer == nil {
			continue
		}
		namePairs[issuer.Hex+"\x00"+c.Body.Name.Name] = true
	}
	if len(namePairs) > maxNamePairs {
		return nil, fmt.Errorf("too many distinct issuer/local-name pairs (%d > %d)", len(namePairs), maxNamePairs)
	}
	return cp, nil
}

func addHint(m map[string]bool, s string) { m[s] = true }

func referenceError(cp *compiledProject, b *parsedBody) error {
	checkAtom := func(a atom) error {
		if a.isKey() {
			if cp.Keys[a.Key] == nil {
				return fmt.Errorf("unknown key %q", a.Key)
			}
			return nil
		}
		if cp.Keys[a.Base] == nil {
			return fmt.Errorf("unknown key %q", a.Base)
		}
		return nil
	}
	if b.Kind == "name" {
		if cp.Keys[b.Name.Issuer] == nil {
			return fmt.Errorf("unknown issuer key %q", b.Name.Issuer)
		}
		return checkAtom(b.Name.Subject)
	}
	g := b.Grant
	for _, a := range g.Issuers {
		if err := checkAtom(a); err != nil {
			return err
		}
	}
	for _, a := range g.Subjects {
		if err := checkAtom(a); err != nil {
			return err
		}
	}
	for _, act := range g.Actions {
		if !cp.Actions[act] {
			return fmt.Errorf("unknown action %q", act)
		}
	}
	if cp.Resources[g.Scope] == nil {
		return fmt.Errorf("unknown resource %q", g.Scope)
	}
	return nil
}

// scopeCovers reports whether resource is at or below scope in the tree.
func (cp *compiledProject) scopeCovers(scope, resource string) bool {
	cur := resource
	for i := 0; i < maxResources+1 && cur != ""; i++ {
		if cur == scope {
			return true
		}
		r := cp.Resources[cur]
		if r == nil {
			return false
		}
		cur = r.Parent
	}
	return false
}

func (cp *compiledProject) descendants(scope string) []string {
	var out []string
	var walk func(string)
	walk = func(id string) {
		out = append(out, id)
		for _, c := range cp.Children[id] {
			walk(c)
		}
	}
	if cp.Resources[scope] != nil {
		walk(scope)
	}
	sort.Strings(out)
	return out
}

func (cp *compiledProject) keyByID(id string) *compKey { return cp.Keys[id] }

func (cp *compiledProject) canonicalID(pubHex string) string {
	if id, ok := cp.PubCanon[pubHex]; ok {
		return id
	}
	return ""
}

func (cp *compiledProject) pubOfAtomKey(id string) (string, bool) {
	k := cp.Keys[id]
	if k == nil {
		return "", false
	}
	return k.Hex, true
}

func (cp *compiledProject) queryKeyPub(id string) (string, bool) {
	k := cp.Keys[id]
	if k == nil {
		return "", false
	}
	return k.Hex, true
}

func (cp *compiledProject) isActive(b *parsedBody, t int64) bool {
	var nb, na int64
	if b.Kind == "name" {
		nb, na = b.Name.NotBefore, b.Name.NotAfter
	} else {
		nb, na = b.Grant.NotBefore, b.Grant.NotAfter
	}
	return nb <= t && t < na
}
