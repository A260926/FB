# First-order masking security note (single byte-valued probe model)

Scope: exactly one observation of one byte-valued intermediate in one
operation. All callback bytes are assumed independent uniform bytes,
independent of logical inputs and of any pre-existing input sharing. Nothing
here claims resistance to power/EM analysis, multi-probe or higher-order
adversaries, glitches, register transitions or compiler-introduced
recombination. The functional domain (every XOR encoding, including `(s,0)`)
and the security domain (uniform marginal input shares conditional on the
logical tuple) are distinct; deterministic encodings and fixed test tapes are
functional fixtures only, and a later refresh cannot undo an earlier raw-share
observation.

## 1. Invariants

1. Every persistent or live secret byte is held as two shares `(s0,s1)` with
   logical value `s = s0 xor s1`. The full value is assembled only at the key
   and plaintext entry boundaries and at final public output release.
2. Whenever a secret byte is first formed (key entry, block plaintext entry),
   one fresh uniform mask `m` is drawn and the encoding is `(m, s xor m)`;
   each marginal share is uniform conditional on `s`.
3. Linear AES operations (XOR key addition, ShiftRows, GF(2)-linear
   MixColumns/doubling, Frobenius squaring, the linear part `L` of the S-box
   affine map) act per share, so a uniform marginal stays uniform and no
   cross-share term is ever computed.
4. The only cross-share computations are the two-share multiplication gadget
   and the masked S-box built from it; both first re-mask their operands with
   fresh independent bytes before combining anything.
5. No branch or memory address depends on secret data: GF multiplication and
   the affine map are table-free straight-line code with bit-masked selects;
   all loops and table indices are public round/byte positions.

## 2. Refresh gadget

`refresh(s, r)` computes `(s0 xor r, s1 xor r)` for a fresh uniform `r`. The
logical value is unchanged, and each new share is uniform conditional on the
logical value, regardless of any correlation with other masks, because `r` is
independent of everything observed so far. A single probe of either output
share is therefore independent of the secret. Persisted round-key shares (176
bytes) and any live cached CTR keystream (16 bytes, only when partially
consumed) are refreshed this way at the start of every nonempty block/CTR
operation, using one fixed-size randomness request whose length depends only
on the public call shape and `used`.

## 3. Multiplication with correlated operands

Inputs `a=(a0,a1)`, `b=(b0,b1)` encode `x`, `y`. The only precondition is that
each of the four input shares is uniform conditional on `(x,y)` and the public
history; the masks of `a` and `b` may be identical, derived from one another,
or passed via the same array. Three fresh independent bytes `ra, rb, r` are
drawn.

Step 1 refreshes each operand separately:

    A0 = a0 xor ra, A1 = a1 xor ra   (A0 xor A1 = x)
    B0 = b0 xor rb, B1 = b1 xor rb   (B0 xor B1 = y)

Because `ra` and `rb` are fresh and independent of the input masks and of each
other, `A0` is an independent uniform byte and `B0` is an independent uniform
byte, even when `a` and `b` were the same object or shared a mask (including
the squaring case `a == b`). All four refreshed shares are functions of
independent uniform masks and the public logical tuple.

Step 2 computes the four field products and folds them ISW-style:

    v00 = A0*B0, v01 = A0*B1, v10 = A1*B0, v11 = A1*B1
    out0 = v00 xor r,  out1 = v11 xor v01 xor v10 xor r

Algebra gives `out0 xor out1 = (A0 xor A1)*(B0 xor B1) = x*y`. For a single
probe:

- any refreshed share contains a fresh independent uniform mask;
- any product `Ai*Bj` is a fixed public function of `(x,y)` and the independent
  uniform masks `A0, B0` (write `A1 = A0 xor x`, `B1 = B0 xor y`), hence
  simulatable from the logical tuple; in particular no probe equals `x*y`
  unmasked or any secret-derived scalar index;
- `r` appears exactly once in each folded term (`out0`, and the internal fold
  `v01 xor r xor v10`), so each folded value is uniform conditional on the
  logical tuple, including when operands were algebraically related;
- the raw input shares are observed as they enter: under the stated marginal
  precondition each is uniform conditional on `(x,y)`. For a deterministic
  encoding such as `(s,0)` that precondition does not hold, and the contract
  makes no privacy promise for those raw observations — refreshing afterwards
  does not erase them.

The output shares again have uniform marginals conditional on `(x,y)`, which
re-establishes the gadget precondition at every internal boundary.

## 4. Masked S-box

The AES S-box is `A(inv(x))` with `inv(x) = x^254`; `0^254 = 0`, so the chain
also handles zero without a special case. Squaring in GF(2^8) is the Frobenius
endomorphism and is GF(2)-linear, hence applied per share with no randomness
and no cross-share term. Four multiplications implement the exponentiation:

    x^2, x^4, x^8, x^16  (linear squarings)
    x^6   = x^4 * x^2
    x^7   = x^6 * x
    x^14  = (x^7)^2,  x^224 = (x^7)^32   (linear squarings)
    x^30  = x^14 * x^16
    x^254 = x^224 * x^30

All four products go through the gadget of section 3, which refreshes both
operands before combining them; this covers the related-input multiplications
(`x^6*x`, the repeated squaring descendants of `x^7`, etc.). The affine layer
is `L(inv0) xor 0x63`, `L(inv1)`: `L` is linear and acts per share, and `0x63`
is a public constant folded into share 0. No scalar S-box and no full-secret
index exists anywhere in the production path.

## 5. Key schedule, rounds, CTR and composition

- Key entry splits each key byte with a fresh mask. RotWord is a public
  permutation per share; SubWord applies the section-4 S-box to four shares;
  Rcon is public. XOR chaining of schedule words is per-share addition, which
  preserves uniform marginals. Every produced round-key share is a masked
  value and is refreshed before each later operation.
- A block cipher entry masks the 16 plaintext bytes with fresh masks; AddRound
  Key, ShiftRows and MixColumns are per-share linear steps; all 160 S-box
  evaluations use section 4. The public block is assembled once, at release.
- CTR never materializes an unmasked keystream byte: the cached block lives as
  two shares, and an output byte is formed as
  `plain xor stream0[used] xor stream1[used]` only at release. A fully
  consumed cache is wiped; a partially consumed one persists in two shares and
  is refreshed before the next nonempty operation. The counter is public, so
  its big-endian increment introduces no secret-dependent control flow.
- Composition: between gadgets every secret is a two-share value whose
  marginals are uniform conditional on the logical tuple (sections 2–4), and
  fresh callback bytes are independent of all earlier masks, so the
  single-probe argument applies inductively. Individual gadget checks do not
  by themselves prove this composition; the invariants above are the argument,
  and the finite distribution tests only check the uniformity premises on
  concrete sites.

## 6. Failure and request-shape discipline

Randomness is always requested in fixed-size windows determined solely by
public data (init 496 bytes; a block 1936 bytes; a gadget 3 or 12 bytes;
persistent refresh 176 bytes plus a further 16 bytes for the cached stream
when the public `used < 16` shows a partial block is live). On any callback
failure no output byte is published: block/CTR write only into local
snapshots/staging, the whole context and all temporaries are cleared with
volatile writes, and subsequent calls return `AES_MASKED_STATE` until a
successful re-init. Parameter errors return before any randomness request and
leave all caller memory untouched.
