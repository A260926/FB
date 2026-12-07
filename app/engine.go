package app

import (
	"encoding/json"
	"fmt"
	"sort"
)

// -----------------------------------------------------------------------------
// Facts

type edge struct {
	Ns   string // issuer real public key hex
	Name string // local name
	Key  string // member real public key hex
}

func (e edge) sortKey() string { return e.Ns + "\x00" + e.Name + "\x00" + e.Key }

type capFact struct {
	Key      string // real public key hex
	Action   string
	Resource string
	Delegate bool
}

func (f capFact) sortKey() string {
	d := "0"
	if f.Delegate {
		d = "1"
	}
	return f.Key + "\x00" + f.Action + "\x00" + f.Resource + "\x00" + d
}

type matchPair struct {
	Branch int
	KeyHex string
}

type edgeWitness struct {
	CertID string
	Deps   []edge
}

type capWitness struct {
	Kind        string // "anchor" or "grant"
	CertID      string
	AnchorIndex int
	Pairs       []matchPair
	BranchDeps  map[int][]edge
	SubjectDeps map[string][]edge
	Action      string
	Resource    string
}

type snapshot struct {
	cp        *compiledProject
	edges     map[edge]bool
	edgeW     map[edge]edgeWitness
	caps      map[capFact]bool
	capW      map[capFact]capWitness
	nameCerts []*compCert
	grants    []*compCert
}

// -----------------------------------------------------------------------------
// Deterministic set helpers

func mergeEdges(parts ...[]edge) []edge {
	all := []edge{}
	seen := map[edge]bool{}
	for _, p := range parts {
		for _, e := range p {
			if !seen[e] {
				seen[e] = true
				all = append(all, e)
			}
		}
	}
	sort.Slice(all, func(i, j int) bool { return all[i].sortKey() < all[j].sortKey() })
	return all
}

func edgeListLess(a, b []edge) bool {
	n := len(a)
	if len(b) < n {
		n = len(b)
	}
	for i := 0; i < n; i++ {
		if a[i].sortKey() != b[i].sortKey() {
			return a[i].sortKey() < b[i].sortKey()
		}
	}
	return len(a) < len(b)
}

func chooseDeps(old, cand []edge) []edge {
	if old == nil {
		return mergeEdges(cand)
	}
	cand = mergeEdges(cand)
	if edgeListLess(cand, old) {
		return cand
	}
	return old
}

func sortedKeys(m map[string][]edge) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

// resolveAtom resolves a subject/issuer atom to real public keys plus, for each
// resolved key, the set of name edges used to justify it.
func (s *snapshot) resolveAtom(a atom, cp *compiledProject) map[string][]edge {
	if a.isKey() {
		k := cp.Keys[a.Key]
		if k == nil {
			return nil
		}
		return map[string][]edge{k.Hex: {}}
	}
	base := cp.Keys[a.Base]
	if base == nil {
		return nil
	}
	cur := map[string][]edge{base.Hex: {}}
	for _, nm := range a.Names {
		next := map[string][]edge{}
		for _, k := range sortedKeys(cur) {
			deps := cur[k]
			var members []string
			for e := range s.edges {
				if e.Ns == k && e.Name == nm {
					members = append(members, e.Key)
				}
			}
			sort.Strings(members)
			for _, m := range members {
				cand := mergeEdges(deps, []edge{{Ns: k, Name: nm, Key: m}})
				next[m] = chooseDeps(next[m], cand)
			}
		}
		cur = next
		if len(cur) == 0 {
			break
		}
	}
	return cur
}

func canonID(cp *compiledProject, pubHex string) string { return cp.canonicalID(pubHex) }

// -----------------------------------------------------------------------------
// Snapshot construction

func buildSnapshot(cp *compiledProject, certs []*compCert, t int64) *snapshot {
	s := &snapshot{
		cp:    cp,
		edges: map[edge]bool{},
		edgeW: map[edge]edgeWitness{},
		caps:  map[capFact]bool{},
		capW:  map[capFact]capWitness{},
	}
	for _, c := range certs {
		switch c.Body.Kind {
		case "name":
			issuerPub := cp.Keys[c.Body.Name.Issuer].Hex
			if c.ValidPubs[issuerPub] {
				s.nameCerts = append(s.nameCerts, c)
			}
		case "grant":
			s.grants = append(s.grants, c)
		}
	}
	sort.Slice(s.nameCerts, func(i, j int) bool { return s.nameCerts[i].ID < s.nameCerts[j].ID })
	sort.Slice(s.grants, func(i, j int) bool { return s.grants[i].ID < s.grants[j].ID })

	// Name closure to least fixed point.
	for changed := true; changed; {
		changed = false
		for _, c := range s.nameCerts {
			issuerPub := cp.Keys[c.Body.Name.Issuer].Hex
			res := s.resolveAtom(c.Body.Name.Subject, cp)
			for _, keyHex := range sortedKeys(res) {
				e := edge{Ns: issuerPub, Name: c.Body.Name.Name, Key: keyHex}
				if !s.edges[e] {
					s.edges[e] = true
					s.edgeW[e] = edgeWitness{CertID: c.ID, Deps: res[keyHex]}
					changed = true
				}
			}
		}
	}

	// Seed anchors.
	for idx, a := range cp.Anchors {
		for _, res := range cp.descendants(a.Scope) {
			for _, act := range a.Actions {
				f := capFact{Key: a.KeyHex, Action: act, Resource: res, Delegate: false}
				if !s.caps[f] {
					s.caps[f] = true
					s.capW[f] = capWitness{Kind: "anchor", AnchorIndex: idx, Action: act, Resource: res}
				}
				if a.Delegate {
					fd := capFact{Key: a.KeyHex, Action: act, Resource: res, Delegate: true}
					if !s.caps[fd] {
						s.caps[fd] = true
						s.capW[fd] = capWitness{Kind: "anchor", AnchorIndex: idx, Action: act, Resource: res}
					}
				}
			}
		}
	}

	// Capability closure to least fixed point.
	for changed := true; changed; {
		changed = false
		for _, c := range s.grants {
			g := c.Body.Grant
			actions := append([]string{}, g.Actions...)
			sort.Strings(actions)
			for _, act := range actions {
				if !cp.Actions[act] {
					continue
				}
				for _, res := range cp.descendants(g.Scope) {
					pairs := s.matching(c, act, res)
					if len(pairs) < g.Threshold {
						continue
					}
					pairs = pairs[:g.Threshold]
					branchDeps := map[int][]edge{}
					resolvedBranches := map[int]map[string][]edge{}
					for _, p := range pairs {
						if _, ok := resolvedBranches[p.Branch]; !ok {
							resolvedBranches[p.Branch] = s.resolveAtom(g.Issuers[p.Branch], cp)
						}
						branchDeps[p.Branch] = resolvedBranches[p.Branch][p.KeyHex]
					}
					// Resolve recipients once.
					subjSets := make([]map[string][]edge, len(g.Subjects))
					subjectDeps := map[string][]edge{}
					for i, at := range g.Subjects {
						subjSets[i] = s.resolveAtom(at, cp)
					}
					for _, set := range subjSets {
						for _, k := range sortedKeys(set) {
							subjectDeps[k] = chooseDeps(subjectDeps[k], set[k])
						}
					}
					witFor := func(keyHex string, deleg bool) capWitness {
						bd := map[int][]edge{}
						for _, p := range pairs {
							bd[p.Branch] = branchDeps[p.Branch]
						}
						return capWitness{
							Kind: "grant", CertID: c.ID, Pairs: append([]matchPair{}, pairs...),
							BranchDeps: bd, SubjectDeps: map[string][]edge{keyHex: subjectDeps[keyHex]},
							Action: act, Resource: res,
						}
					}
					for _, set := range subjSets {
						for _, k := range sortedKeys(set) {
							f := capFact{Key: k, Action: act, Resource: res, Delegate: false}
							if !s.caps[f] {
								s.caps[f] = true
								s.capW[f] = witFor(k, false)
								changed = true
							}
							if g.Delegate {
								fd := capFact{Key: k, Action: act, Resource: res, Delegate: true}
								if !s.caps[fd] {
									s.caps[fd] = true
									s.capW[fd] = witFor(k, true)
									changed = true
								}
							}
						}
					}
				}
			}
		}
	}
	return s
}

// matching computes a deterministic maximum matching between issuer branches
// (left) and distinct real public keys that are valid signers of this grant and
// currently hold delegate for the exact (action, resource) pair (right).
func (s *snapshot) matching(c *compCert, action, resource string) []matchPair {
	g := c.Body.Grant
	adj := make([][]string, len(g.Issuers))
	for i, at := range g.Issuers {
		res := s.resolveAtom(at, s.cp)
		for _, keyHex := range sortedKeys(res) {
			if !c.ValidPubs[keyHex] {
				continue
			}
			if !s.caps[capFact{Key: keyHex, Action: action, Resource: resource, Delegate: true}] {
				continue
			}
			adj[i] = append(adj[i], keyHex)
		}
		sort.Slice(adj[i], func(a, b int) bool {
			ca, cb := canonID(s.cp, adj[i][a]), canonID(s.cp, adj[i][b])
			if ca != cb {
				return ca < cb
			}
			return adj[i][a] < adj[i][b]
		})
	}
	matchR := map[string]int{}
	var try func(int, map[string]bool) bool
	try = func(i int, seen map[string]bool) bool {
		for _, keyHex := range adj[i] {
			if seen[keyHex] {
				continue
			}
			seen[keyHex] = true
			prev, ok := matchR[keyHex]
			if !ok || try(prev, seen) {
				matchR[keyHex] = i
				return true
			}
		}
		return false
	}
	for i := 0; i < len(adj); i++ {
		if try(i, map[string]bool{}) {
			// matched
		}
	}
	pairs := make([]matchPair, 0, len(matchR))
	for keyHex, branch := range matchR {
		pairs = append(pairs, matchPair{Branch: branch, KeyHex: keyHex})
	}
	sort.Slice(pairs, func(i, j int) bool {
		if pairs[i].Branch != pairs[j].Branch {
			return pairs[i].Branch < pairs[j].Branch
		}
		ci, cj := canonID(s.cp, pairs[i].KeyHex), canonID(s.cp, pairs[j].KeyHex)
		if ci != cj {
			return ci < cj
		}
		return pairs[i].KeyHex < pairs[j].KeyHex
	})
	return pairs
}

// -----------------------------------------------------------------------------
// Proof construction

type quorumPairOut struct {
	Branch int    `json:"branch"`
	Key    string `json:"key"`
}

type capClaimOut struct {
	Type     string `json:"type"`
	Key      string `json:"key"`
	Action   string `json:"action"`
	Resource string `json:"resource"`
	Delegate bool   `json:"delegate"`
}

type nameClaimOut struct {
	Type  string `json:"type"`
	Owner string `json:"owner"`
	Key   string `json:"key"`
	Name  string `json:"name"`
}

type proofStepOut struct {
	ID            string          `json:"id"`
	Kind          string          `json:"kind"`
	CertificateID string          `json:"certificateId"`
	Dependencies  []string        `json:"dependencies"`
	Claim         json.RawMessage `json:"claim"`
	Quorum        []quorumPairOut `json:"quorum,omitempty"`
}

type proofOut struct {
	CertificateIDs []string        `json:"certificateIds"`
	Steps          []*proofStepOut `json:"steps"`
	FinalStep      string          `json:"finalStep"`
}

type proofBuilder struct {
	s       *snapshot
	cp      *compiledProject
	steps   []*proofStepOut
	emitted map[string]string
	next    int
}

func newProofBuilder(s *snapshot) *proofBuilder {
	return &proofBuilder{s: s, cp: s.cp, emitted: map[string]string{}}
}

func capNodeKey(f capFact) string { return "cap\x00" + f.sortKey() }
func nameNodeKey(e edge) string   { return "name\x00" + e.sortKey() }

func (b *proofBuilder) addStep(kind, certID string, deps []string, claim interface{}, quorum []quorumPairOut) string {
	b.next++
	id := fmt.Sprintf("s%d", b.next)
	raw, _ := json.Marshal(claim)
	if deps == nil {
		deps = []string{}
	}
	step := &proofStepOut{ID: id, Kind: kind, CertificateID: certID, Dependencies: deps, Claim: raw}
	if len(quorum) > 0 {
		step.Quorum = quorum
	}
	b.steps = append(b.steps, step)
	return id
}

func (b *proofBuilder) visitCap(f capFact) string {
	nk := capNodeKey(f)
	if id, ok := b.emitted[nk]; ok {
		return id
	}
	w, ok := b.s.capW[f]
	if !ok {
		return ""
	}
	var depIDs []string
	switch w.Kind {
	case "anchor":
		b.emitted[nk] = "pending"
		id := b.addStep("anchor", "", nil, capClaimOut{
			Type: "cap", Key: canonID(b.cp, f.Key), Action: f.Action, Resource: f.Resource, Delegate: f.Delegate,
		}, nil)
		b.emitted[nk] = id
		return id
	case "grant":
		var parts []capFact
		for _, p := range w.Pairs {
			parts = append(parts, capFact{Key: p.KeyHex, Action: w.Action, Resource: w.Resource, Delegate: true})
		}
		sort.Slice(parts, func(i, j int) bool { return parts[i].sortKey() < parts[j].sortKey() })
		for _, pf := range parts {
			id := b.visitCap(pf)
			if id == "" {
				return ""
			}
			depIDs = append(depIDs, id)
		}
		// name edges: issuer-branch resolution for each pair, recipient resolution
		var depEdges []edge
		for _, p := range w.Pairs {
			depEdges = append(depEdges, w.BranchDeps[p.Branch]...)
		}
		if sd, ok := w.SubjectDeps[f.Key]; ok {
			depEdges = append(depEdges, sd...)
		}
		depEdges = mergeEdges(depEdges)
		for _, e := range depEdges {
			id := b.visitEdge(e)
			if id == "" {
				return ""
			}
			depIDs = append(depIDs, id)
		}
		quorum := make([]quorumPairOut, 0, len(w.Pairs))
		for _, p := range w.Pairs {
			quorum = append(quorum, quorumPairOut{Branch: p.Branch, Key: canonID(b.cp, p.KeyHex)})
		}
		sort.Slice(quorum, func(i, j int) bool {
			if quorum[i].Branch != quorum[j].Branch {
				return quorum[i].Branch < quorum[j].Branch
			}
			return quorum[i].Key < quorum[j].Key
		})
		b.emitted[nk] = "pending"
		id := b.addStep("grant", w.CertID, dedupeStrings(depIDs), capClaimOut{
			Type: "cap", Key: canonID(b.cp, f.Key), Action: f.Action, Resource: f.Resource, Delegate: f.Delegate,
		}, quorum)
		b.emitted[nk] = id
		return id
	}
	return ""
}

func (b *proofBuilder) visitEdge(e edge) string {
	nk := nameNodeKey(e)
	if id, ok := b.emitted[nk]; ok {
		return id
	}
	w, ok := b.s.edgeW[e]
	if !ok {
		return ""
	}
	var depIDs []string
	for _, de := range w.Deps {
		id := b.visitEdge(de)
		if id == "" {
			return ""
		}
		depIDs = append(depIDs, id)
	}
	b.emitted[nk] = "pending"
	id := b.addStep("name", w.CertID, dedupeStrings(depIDs), nameClaimOut{
		Type: "name", Owner: canonID(b.cp, e.Ns), Key: canonID(b.cp, e.Key), Name: e.Name,
	}, nil)
	b.emitted[nk] = id
	return id
}

func dedupeStrings(in []string) []string {
	if len(in) == 0 {
		return []string{}
	}
	sort.Strings(in)
	out := in[:0]
	for i, s := range in {
		if i == 0 || s != in[i-1] {
			out = append(out, s)
		}
	}
	return out
}

func (b *proofBuilder) finish(finalFact capFact) *proofOut {
	b.visitCap(finalFact)
	ids := map[string]bool{}
	for _, st := range b.steps {
		if st.CertificateID != "" {
			ids[st.CertificateID] = true
		}
	}
	certIDs := make([]string, 0, len(ids))
	for id := range ids {
		certIDs = append(certIDs, id)
	}
	sort.Strings(certIDs)
	final := ""
	if len(b.steps) > 0 {
		final = b.steps[len(b.steps)-1].ID
	}
	return &proofOut{CertificateIDs: certIDs, Steps: b.steps, FinalStep: final}
}

// -----------------------------------------------------------------------------
// Query solving

func (cp *compiledProject) activeAt(c *compCert, t int64, disabled map[string]bool) bool {
	if disabled[c.ID] {
		return false
	}
	return cp.isActive(c.Body, t)
}

func (cp *compiledProject) baseEligible(c *compCert, t int64, disabled map[string]bool) bool {
	if c.BodyErr != nil || c.RefErr != nil || !cp.isActive(c.Body, t) || disabled[c.ID] {
		return false
	}
	return true
}

func (cp *compiledProject) nameEligible(c *compCert, t int64, disabled map[string]bool) bool {
	if !cp.baseEligible(c, t, disabled) || c.Body.Kind != "name" {
		return false
	}
	return c.ValidPubs[cp.Keys[c.Body.Name.Issuer].Hex]
}

func (cp *compiledProject) grantEligible(c *compCert, t int64, disabled map[string]bool, action, resource string) bool {
	if !cp.baseEligible(c, t, disabled) || c.Body.Kind != "grant" {
		return false
	}
	if len(c.ValidPubs) == 0 {
		return false
	}
	g := c.Body.Grant
	foundAction := false
	for _, a := range g.Actions {
		if a == action {
			foundAction = true
		}
	}
	if !foundAction {
		return false
	}
	return cp.scopeCovers(g.Scope, resource)
}

type candidateSet struct {
	names  []*compCert
	grants []*compCert
	all    []*compCert
}

// relevantCandidates narrows to certificates that can possibly contribute to a
// derivation of the given query, keeping the search exact.
func (cp *compiledProject) relevantCandidates(t int64, disabled map[string]bool, action, resource string) *candidateSet {
	cs := &candidateSet{}
	for _, c := range cp.Certs {
		if cp.grantEligible(c, t, disabled, action, resource) {
			cs.grants = append(cs.grants, c)
		}
	}
	usedNames := map[string]bool{}
	for _, c := range cs.grants {
		g := c.Body.Grant
		for _, at := range append(append([]atom{}, g.Issuers...), g.Subjects...) {
			if !at.isKey() {
				for _, nm := range at.Names {
					usedNames[nm] = true
				}
			}
		}
	}
	// Names appearing in subjects of name certs selected by a used local name.
	for changed := true; changed; {
		changed = false
		for _, c := range cp.Certs {
			if !cp.nameEligible(c, t, disabled) {
				continue
			}
			nb := c.Body.Name
			if usedNames[nb.Name] && !nb.Subject.isKey() {
				for _, nm := range nb.Subject.Names {
					if !usedNames[nm] {
						usedNames[nm] = true
						changed = true
					}
				}
			}
		}
	}
	for _, c := range cp.Certs {
		if !cp.nameEligible(c, t, disabled) {
			continue
		}
		if usedNames[c.Body.Name.Name] {
			cs.names = append(cs.names, c)
		}
	}
	cs.all = append(append([]*compCert{}, cs.names...), cs.grants...)
	sort.Slice(cs.all, func(i, j int) bool { return cs.all[i].ID < cs.all[j].ID })
	return cs
}

func (cs *candidateSet) grantsFor(sel map[string]bool) []*compCert {
	var out []*compCert
	for _, c := range cs.grants {
		if sel[c.ID] {
			out = append(out, c)
		}
	}
	return out
}

func (cs *candidateSet) namesFor(sel map[string]bool) []*compCert {
	var out []*compCert
	for _, c := range cs.names {
		if sel[c.ID] {
			out = append(out, c)
		}
	}
	return out
}

func (s *snapshot) hasFact(f capFact) bool { return s.caps[f] }

// canActivate reports whether the grant can satisfy its quorum in this snapshot
// for at least one of its actions at one covered resource. In any subset of a
// superset snapshot this is necessary for the grant to contribute facts.
func (s *snapshot) canActivate(c *compCert) bool {
	g := c.Body.Grant
	actions := append([]string{}, g.Actions...)
	sort.Strings(actions)
	for _, act := range actions {
		if !s.cp.Actions[act] {
			continue
		}
		for _, res := range s.cp.descendants(g.Scope) {
			if len(s.matching(c, act, res)) >= g.Threshold {
				return true
			}
		}
	}
	return false
}

// pruneCandidates retains only certificates that can possibly contribute to a
// derivation of the query. This is a sound over-approximation (monotonicity):
// anything used by a valid derivation of a subset also appears derivable in the
// full snapshot.
func (s *snapshot) pruneCandidates(cs *candidateSet) *candidateSet {
	out := &candidateSet{}
	for _, c := range cs.names {
		if s.nameCanContribute(c) {
			out.names = append(out.names, c)
		}
	}
	for _, c := range cs.grants {
		if s.canActivate(c) {
			out.grants = append(out.grants, c)
		}
	}
	out.all = append(append([]*compCert{}, out.names...), out.grants...)
	sort.Slice(out.all, func(i, j int) bool { return out.all[i].ID < out.all[j].ID })
	return out
}

func (s *snapshot) nameCanContribute(c *compCert) bool {
	if c.Body == nil || c.Body.Kind != "name" {
		return false
	}
	nb := c.Body.Name
	issuer := s.cp.Keys[nb.Issuer]
	if issuer == nil || !c.ValidPubs[issuer.Hex] {
		return false
	}
	res := s.resolveAtom(nb.Subject, s.cp)
	for keyHex := range res {
		if s.edges[edge{Ns: issuer.Hex, Name: nb.Name, Key: keyHex}] {
			return true
		}
	}
	return false
}

// solveQuery finds the globally smallest certificate set (by cardinality, then
// lexicographic sorted-ID vector) that derives the query, and builds a proof.
func (cp *compiledProject) solveQuery(q Query, disabled map[string]bool) (bool, *proofOut, string) {
	key := cp.Keys[q.Key]
	if key == nil {
		return false, nil, "unknown_key"
	}
	action, resource := q.Action, q.Resource
	cs := cp.relevantCandidates(q.Time, disabled, action, resource)
	fullSnap := buildSnapshot(cp, cs.all, q.Time)
	pruned := fullSnap.pruneCandidates(cs)
	fact := capFact{Key: key.Hex, Action: action, Resource: resource, Delegate: q.RequireDelegate}
	if !fullSnap.hasFact(fact) {
		return false, nil, cp.denyReason(q, pruned)
	}
	cs = pruned
	// Enumerate subsets by increasing size, lexicographic ID vector.
	n := len(cs.all)
	for k := 0; k <= n; k++ {
		sel := map[string]bool{}
		var try func(start, need int) *snapshot
		try = func(start, need int) *snapshot {
			if need == 0 {
				certs := append(cs.namesFor(sel), cs.grantsFor(sel)...)
				s := buildSnapshot(cp, certs, q.Time)
				if s.hasFact(fact) {
					return s
				}
				return nil
			}
			for i := start; i <= n-need; i++ {
				id := cs.all[i].ID
				sel[id] = true
				if r := try(i+1, need-1); r != nil {
					return r
				}
				delete(sel, id)
			}
			return nil
		}
		if snap := try(0, k); snap != nil {
			proof := newProofBuilder(snap).finish(fact)
			return true, proof, ""
		}
	}
	return false, nil, "no_derivation"
}

func (cp *compiledProject) denyReason(q Query, cs *candidateSet) string {
	key := cp.Keys[q.Key]
	if key == nil {
		return "unknown_key"
	}
	action, resource := q.Action, q.Resource
	// Analyze full eligible snapshot for category.
	certs := append([]*compCert{}, cs.all...)
	snap := buildSnapshot(cp, certs, q.Time)
	anyFired := false
	anyGroundedName := len(snap.edges) > 0
	for _, c := range cs.grants {
		g := c.Body.Grant
		for _, res := range cp.descendants(g.Scope) {
			if res != resource {
				continue
			}
			pairs := snap.matching(c, action, res)
			if len(pairs) >= g.Threshold {
				anyFired = true
			}
		}
	}
	if !anyFired {
		if !anyGroundedName {
			return "no_grounded_name"
		}
		return "missing_delegate_or_matching"
	}
	if q.RequireDelegate {
		return "delegate_not_granted"
	}
	return "no_capability_for_key"
}

// blockingFor lists per-certificate reasons that a cryptographically valid
// grant could not exercise the query capability. This is explanatory only.
func (cp *compiledProject) blockingFor(q Query, cs *candidateSet) []blockingOut {
	action, resource := q.Action, q.Resource
	key := cp.Keys[q.Key]
	if key == nil {
		return nil
	}
	certs := append([]*compCert{}, cs.all...)
	snap := buildSnapshot(cp, certs, q.Time)
	var out []blockingOut
	for _, c := range cs.grants {
		g := c.Body.Grant
		covered := false
		for _, res := range cp.descendants(g.Scope) {
			if res == resource {
				covered = true
			}
		}
		if !covered {
			continue
		}
		hasAction := false
		for _, a := range g.Actions {
			if a == action {
				hasAction = true
			}
		}
		if !hasAction {
			continue
		}
		members := snap.resolveAtom(g.Issuers[0], cp)
		hasDelegate := false
		for other := range members {
			if snap.caps[capFact{Key: other, Action: action, Resource: resource, Delegate: true}] {
				hasDelegate = true
			}
		}
		reasons := []string{}
		activated := false
		for _, res := range cp.descendants(g.Scope) {
			if res != resource {
				continue
			}
			if len(snap.matching(c, action, res)) >= g.Threshold {
				activated = true
			}
		}
		if !activated {
			if !hasDelegate {
				reasons = append(reasons, "issuer_lacks_delegate")
			}
			reasons = append(reasons, "quorum_not_matched")
		}
		recipients := snap.resolveAtom(g.Subjects[0], cp)
		recipientOK := false
		for r := range recipients {
			if r == key.Hex {
				recipientOK = true
			}
		}
		if !recipientOK {
			reasons = append(reasons, "recipient_not_resolved")
		}
		if len(reasons) > 0 {
			out = append(out, blockingOut{ID: c.ID, Status: "valid", Reason: joinReasons(reasons)})
		}
	}
	return out
}

func joinReasons(rs []string) string {
	s := ""
	for i, r := range rs {
		if i > 0 {
			s += ","
		}
		s += r
	}
	return s
}
