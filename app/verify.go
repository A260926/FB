package app

import (
	"encoding/json"
	"errors"
	"fmt"
	"sort"
)

type proofIn struct {
	CertificateIDs *[]string `json:"certificateIds"`
	Steps          *[]stepIn `json:"steps"`
	FinalStep      *string   `json:"finalStep"`
}

type stepIn struct {
	ID            *string         `json:"id"`
	Kind          *string         `json:"kind"`
	CertificateID *string         `json:"certificateId"`
	Dependencies  *[]string       `json:"dependencies"`
	Claim         json.RawMessage `json:"claim"`
	Quorum        *[]quorumIn     `json:"quorum"`
}

type quorumIn struct {
	Branch *json.Number `json:"branch"`
	Key    *string      `json:"key"`
}

type parsedProof struct {
	CertificateIDs []string
	Steps          []*parsedStep
	FinalStep      string
}

type parsedStep struct {
	ID            string
	Kind          string
	CertificateID string
	Dependencies  []string
	ClaimRaw      json.RawMessage
	Quorum        []quorumIn
}

type claimCap struct {
	Type     string
	Key      string
	Action   string
	Resource string
	Delegate bool
}

type claimName struct {
	Type  string
	Owner string
	Key   string
	Name  string
}

func parseProofJSON(raw []byte) (*parsedProof, error) {
	var in proofIn
	if err := decodeStrict(raw, &in); err != nil {
		return nil, err
	}
	if in.CertificateIDs == nil || in.Steps == nil || in.FinalStep == nil {
		return nil, errors.New("proof requires certificateIds, steps, and finalStep")
	}
	pp := &parsedProof{CertificateIDs: append([]string{}, (*in.CertificateIDs)...), FinalStep: *in.FinalStep}
	for i, si := range *in.Steps {
		if si.ID == nil || si.Kind == nil || si.CertificateID == nil || si.Dependencies == nil || len(si.Claim) == 0 {
			return nil, fmt.Errorf("steps[%d] missing a required field", i)
		}
		ps := &parsedStep{ID: *si.ID, Kind: *si.Kind, CertificateID: *si.CertificateID, Dependencies: append([]string{}, (*si.Dependencies)...), ClaimRaw: si.Claim}
		if si.Quorum != nil {
			for j, q := range *si.Quorum {
				if q.Branch == nil || q.Key == nil {
					return nil, fmt.Errorf("steps[%d].quorum[%d] missing branch or key", i, j)
				}
				ps.Quorum = append(ps.Quorum, quorumIn{Branch: q.Branch, Key: q.Key})
			}
		}
		pp.Steps = append(pp.Steps, ps)
	}
	return pp, nil
}

func parseCapClaim(raw json.RawMessage) (claimCap, error) {
	var c struct {
		Type     *string `json:"type"`
		Key      *string `json:"key"`
		Action   *string `json:"action"`
		Resource *string `json:"resource"`
		Delegate *bool   `json:"delegate"`
	}
	if err := decodeStrict(raw, &c); err != nil {
		return claimCap{}, err
	}
	if c.Type == nil || c.Key == nil || c.Action == nil || c.Resource == nil || c.Delegate == nil {
		return claimCap{}, errors.New("cap claim missing a required field")
	}
	if *c.Type != "cap" {
		return claimCap{}, errors.New("cap claim has wrong type")
	}
	return claimCap{Type: *c.Type, Key: *c.Key, Action: *c.Action, Resource: *c.Resource, Delegate: *c.Delegate}, nil
}

func parseNameClaim(raw json.RawMessage) (claimName, error) {
	var c struct {
		Type  *string `json:"type"`
		Owner *string `json:"owner"`
		Key   *string `json:"key"`
		Name  *string `json:"name"`
	}
	if err := decodeStrict(raw, &c); err != nil {
		return claimName{}, err
	}
	if c.Type == nil || c.Owner == nil || c.Key == nil || c.Name == nil {
		return claimName{}, errors.New("name claim missing a required field")
	}
	if *c.Type != "name" {
		return claimName{}, errors.New("name claim has wrong type")
	}
	return claimName{Type: *c.Type, Owner: *c.Owner, Key: *c.Key, Name: *c.Name}, nil
}

// resolveWithEdges resolves an atom using only a fixed set of name edges.
func resolveWithEdges(cp *compiledProject, a atom, edges map[edge]bool) map[string]bool {
	if a.isKey() {
		k := cp.Keys[a.Key]
		if k == nil {
			return nil
		}
		return map[string]bool{k.Hex: true}
	}
	base := cp.Keys[a.Base]
	if base == nil {
		return nil
	}
	cur := map[string]bool{base.Hex: true}
	for _, nm := range a.Names {
		next := map[string]bool{}
		for k := range cur {
			for e := range edges {
				if e.Ns == k && e.Name == nm {
					next[e.Key] = true
				}
			}
		}
		cur = next
		if len(cur) == 0 {
			break
		}
	}
	return cur
}

func verifyProof(cp *compiledProject, q Query, disabled map[string]bool, pp *parsedProof) (bool, string) {
	queryKeyPub, _ := cp.queryKeyPub(q.Key)
	fail := func(reason string) (bool, string) { return false, reason }

	// --- structural checks over the DAG -------------------------------------
	if len(pp.Steps) == 0 {
		return fail("proof has no steps")
	}
	if len(pp.CertificateIDs) == 0 && hasAnyCert(pp) {
		return fail("proof certificateIds is empty")
	}
	for i := 1; i < len(pp.CertificateIDs); i++ {
		if pp.CertificateIDs[i-1] >= pp.CertificateIDs[i] {
			return fail("certificateIds must be sorted and unique")
		}
	}
	nodes := map[string]*parsedStep{}
	for i, st := range pp.Steps {
		if st.ID == "" || st.ID != pp.Steps[i].ID {
			return fail("empty step id")
		}
		if nodes[st.ID] != nil {
			return fail("duplicate step id")
		}
		if st.Kind != "anchor" && st.Kind != "name" && st.Kind != "grant" {
			return fail("unknown step kind")
		}
		if st.Kind == "anchor" {
			if st.CertificateID != "" {
				return fail("anchor step must have an empty certificateId")
			}
		} else if st.CertificateID == "" {
			return fail("non-anchor step requires a certificateId")
		}
		seenDep := map[string]bool{}
		for _, dep := range st.Dependencies {
			prev, ok := nodes[dep]
			if !ok {
				return fail("dependency references an unknown or later step")
			}
			if prev == nil {
				return fail("dependency references an unknown step")
			}
			if seenDep[dep] {
				return fail("duplicate dependency")
			}
			seenDep[dep] = true
		}
		nodes[st.ID] = st
	}
	if pp.FinalStep != pp.Steps[len(pp.Steps)-1].ID {
		return fail("finalStep must name the last step")
	}
	// each step's dependencies must be strictly earlier in the given order
	pos := map[string]int{}
	for i, st := range pp.Steps {
		pos[st.ID] = i
	}
	for i, st := range pp.Steps {
		for _, dep := range st.Dependencies {
			if pos[dep] >= i {
				return fail("dependency does not precede its step")
			}
		}
	}
	// all non-anchor steps must be in the final closure
	reachable := map[string]bool{}
	var walk func(string)
	walk = func(id string) {
		if reachable[id] {
			return
		}
		reachable[id] = true
		for _, dep := range nodes[id].Dependencies {
			walk(dep)
		}
	}
	walk(pp.FinalStep)
	for _, st := range pp.Steps {
		if st.Kind != "anchor" && !reachable[st.ID] {
			return fail("non-anchor step outside the final proof closure")
		}
	}
	// declared certificate set must equal exactly the non-empty step certificateIds
	declared := map[string]bool{}
	for _, id := range pp.CertificateIDs {
		declared[id] = true
	}
	used := map[string]bool{}
	for _, st := range pp.Steps {
		if st.CertificateID != "" {
			used[st.CertificateID] = true
		}
	}
	if len(declared) != len(used) {
		return fail("certificateIds does not match the proof steps")
	}
	for id := range used {
		if !declared[id] {
			return fail("certificateIds does not match the proof steps")
		}
	}
	// every referenced certificate must exist and be currently eligible
	for id := range declared {
		pc := cp.CertByID[id]
		if pc == nil {
			return fail("proof references an unknown certificate")
		}
		if pc.BodyErr != nil || pc.RefErr != nil {
			return fail("proof references a structurally invalid certificate")
		}
		if disabled[id] {
			return fail("proof references a disabled certificate")
		}
		if !cp.isActive(pc.Body, q.Time) {
			return fail("proof references an inactive certificate")
		}
		switch pc.Body.Kind {
		case "name":
			if !pc.ValidPubs[cp.Keys[pc.Body.Name.Issuer].Hex] {
				return fail("proof references a name certificate without a valid issuer signature")
			}
		case "grant":
			if len(pc.ValidPubs) == 0 {
				return fail("proof references a grant without a valid signature")
			}
		}
	}

	// --- per-step semantic validation -------------------------------------
	edgesOf := map[string]map[edge]bool{} // step id -> edges asserted by that step
	capsOf := map[string]map[capFact]bool{}
	ancEdges := func(id string) map[edge]bool {
		out := map[edge]bool{}
		seen := map[string]bool{}
		var collect func(string)
		collect = func(n string) {
			if seen[n] {
				return
			}
			seen[n] = true
			for e := range edgesOf[n] {
				out[e] = true
			}
			for _, dep := range nodes[n].Dependencies {
				collect(dep)
			}
		}
		for _, dep := range nodes[id].Dependencies {
			collect(dep)
		}
		return out
	}
	ancCaps := func(id string) map[capFact]bool {
		out := map[capFact]bool{}
		seen := map[string]bool{}
		var collect func(string)
		collect = func(n string) {
			if seen[n] {
				return
			}
			seen[n] = true
			for f := range capsOf[n] {
				out[f] = true
			}
			for _, dep := range nodes[n].Dependencies {
				collect(dep)
			}
		}
		for _, dep := range nodes[id].Dependencies {
			collect(dep)
		}
		return out
	}

	var finalClaim *claimCap
	for _, st := range pp.Steps {
		edgesOf[st.ID] = map[edge]bool{}
		capsOf[st.ID] = map[capFact]bool{}
		switch st.Kind {
		case "anchor":
			claim, err := parseCapClaim(st.ClaimRaw)
			if err != nil {
				return fail("bad anchor claim: " + err.Error())
			}
			k := cp.Keys[claim.Key]
			if k == nil || k.ID != cp.canonicalID(k.Hex) {
				return fail("anchor claim key must be a canonical key id")
			}
			if len(st.Quorum) != 0 {
				return fail("anchor step must not carry quorum")
			}
			anchorOK := false
			for _, a := range cp.Anchors {
				if a.KeyHex != k.Hex {
					continue
				}
				if !a.ActionSet[claim.Action] {
					continue
				}
				if !cp.scopeCovers(a.Scope, claim.Resource) {
					continue
				}
				if claim.Delegate && !a.Delegate {
					continue
				}
				anchorOK = true
			}
			if !anchorOK {
				return fail("anchor claim is not covered by a local anchor")
			}
			cf := capFact{Key: k.Hex, Action: claim.Action, Resource: claim.Resource, Delegate: claim.Delegate}
			capsOf[st.ID][cf] = true
			// delegate=true also establishes access
			capsOf[st.ID][capFact{Key: k.Hex, Action: claim.Action, Resource: claim.Resource, Delegate: false}] = true

		case "name":
			claim, err := parseNameClaim(st.ClaimRaw)
			if err != nil {
				return fail("bad name claim: " + err.Error())
			}
			if len(st.Quorum) != 0 {
				return fail("name step must not carry quorum")
			}
			pc := cp.CertByID[st.CertificateID]
			nb := pc.Body.Name
			owner := cp.Keys[claim.Owner]
			member := cp.Keys[claim.Key]
			if owner == nil || member == nil {
				return fail("name claim references an unknown key")
			}
			if claim.Owner != cp.canonicalID(owner.Hex) || claim.Key != cp.canonicalID(member.Hex) {
				return fail("name claim keys must be canonical key ids")
			}
			issuerPub := cp.Keys[nb.Issuer].Hex
			if owner.Hex != issuerPub {
				return fail("name claim owner does not match the certificate issuer")
			}
			if claim.Name != nb.Name {
				return fail("name claim name does not match the certificate")
			}
			if !pc.ValidPubs[issuerPub] {
				return fail("name certificate issuer signature is not valid")
			}
			edges := ancEdges(st.ID)
			res := resolveWithEdges(cp, nb.Subject, edges)
			if !res[member.Hex] {
				return fail("name claim member is not resolved by the certificate subject path")
			}
			e := edge{Ns: issuerPub, Name: nb.Name, Key: member.Hex}
			edgesOf[st.ID][e] = true

		case "grant":
			claim, err := parseCapClaim(st.ClaimRaw)
			if err != nil {
				return fail("bad grant claim: " + err.Error())
			}
			pc := cp.CertByID[st.CertificateID]
			g := pc.Body.Grant
			key := cp.Keys[claim.Key]
			if key == nil || key.ID != cp.canonicalID(key.Hex) {
				return fail("grant claim key must be a canonical key id")
			}
			actionOK := false
			for _, a := range g.Actions {
				if a == claim.Action {
					actionOK = true
				}
			}
			if actionOK == false || !cp.scopeCovers(g.Scope, claim.Resource) {
				return fail("grant claim action/resource is outside the certificate")
			}
			if claim.Delegate && !g.Delegate {
				return fail("grant claim requests delegate from a non-delegating grant")
			}
			edges := ancEdges(st.ID)
			depCaps := ancCaps(st.ID)
			threshold := g.Threshold
			if len(st.Quorum) != threshold {
				return fail("quorum must contain exactly threshold pairs")
			}
			seenBranch := map[int]bool{}
			seenKey := map[string]bool{}
			for _, qp := range st.Quorum {
				br, err := parseBranch(qp.Branch)
				if err != nil {
					return fail("bad quorum branch index")
				}
				if br < 0 || br >= len(g.Issuers) {
					return fail("quorum branch out of range")
				}
				if seenBranch[br] {
					return fail("quorum reuses a branch")
				}
				seenBranch[br] = true
				pk := cp.Keys[*qp.Key]
				if pk == nil {
					return fail("quorum references an unknown key")
				}
				if cp.canonicalID(pk.Hex) != *qp.Key {
					return fail("quorum key must be a canonical key id")
				}
				if seenKey[pk.Hex] {
					return fail("quorum reuses a public key")
				}
				seenKey[pk.Hex] = true
				if !pc.ValidPubs[pk.Hex] {
					return fail("quorum key did not sign this grant")
				}
				if !resolveWithEdges(cp, g.Issuers[br], edges)[pk.Hex] {
					return fail("quorum key is not resolved by its issuer branch")
				}
				df := capFact{Key: pk.Hex, Action: claim.Action, Resource: claim.Resource, Delegate: true}
				if !depCaps[df] {
					return fail("quorum key lacks a delegated capability dependency")
				}
			}
			// recipient must be resolved from some subject atom
			recipientOK := false
			for _, at := range g.Subjects {
				if resolveWithEdges(cp, at, edges)[key.Hex] {
					recipientOK = true
					break
				}
			}
			if !recipientOK {
				return fail("grant recipient is not resolved by a subject atom")
			}
			if claim.Action == "" {
				return fail("grant claim missing action")
			}
			cf := capFact{Key: key.Hex, Action: claim.Action, Resource: claim.Resource, Delegate: claim.Delegate}
			capsOf[st.ID][cf] = true
			if claim.Delegate {
				capsOf[st.ID][capFact{Key: key.Hex, Action: claim.Action, Resource: claim.Resource, Delegate: false}] = true
			}
			c := claim
			finalClaim = &c
		}
	}

	if finalClaim == nil {
		return fail("finalStep must be a capability claim")
	}
	if finalClaim.Type != "cap" {
		return fail("final step claim is not a capability")
	}
	if finalClaim.Key != cp.canonicalID(queryKeyPub) {
		return fail("final claim key does not match the query key")
	}
	if finalClaim.Action != q.Action || finalClaim.Resource != q.Resource {
		return fail("final claim does not cover the query action/resource")
	}
	if q.RequireDelegate && !finalClaim.Delegate {
		return fail("query requires delegate but the final claim is access-only")
	}
	// The final step must itself establish the query capability for the query key.
	if !capsOf[pp.FinalStep][capFact{Key: queryKeyPub, Action: q.Action, Resource: q.Resource, Delegate: q.RequireDelegate}] {
		return fail("final step does not assert the queried capability")
	}
	return true, ""
}

func hasAnyCert(pp *parsedProof) bool {
	for _, st := range pp.Steps {
		if st.CertificateID != "" {
			return true
		}
	}
	return false
}

func parseBranch(n *json.Number) (int, error) {
	if n == nil {
		return 0, errors.New("missing branch")
	}
	s := string(*n)
	for _, r := range s {
		if r < '0' || r > '9' {
			return 0, errors.New("branch must be a non-negative integer")
		}
	}
	if s == "" {
		return 0, errors.New("empty branch")
	}
	v := 0
	for _, r := range s {
		v = v*10 + int(r-'0')
		if v > 64 {
			return 0, errors.New("branch out of range")
		}
	}
	return v, nil
}

var _ = sort.Strings
