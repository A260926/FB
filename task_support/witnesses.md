# Fixed four-field witnesses

`witness-a.m2v` has two 32x32 interlaced I pictures: every Y byte is 40,
every Cb byte is 88, and every Cr byte is 168. `witness-b.m2v` has two
48x32 interlaced I pictures with Y=96, Cb=152, Cr=56. Both have TFF, two
fields per displayed picture, 30000/1001 fps, no repeated first field and
an explicit sequence end. They therefore expand to four alternating-parity
fields. `witness_decode.c` actually runs the original decoder and checks every
visible byte, dimensions, field count, frame period and field flags.
`witness_source.c` generates the uncompressed source pixels; no encoder is
needed at runtime because the fixed ES bytes are included.

For these inputs every legal weave has C=0 and every three-field repeat has
R=0. With `bob_cost=b` and `cadence_cost=k`, the complete finite possibilities
are:

| Field counts | Total cost | Output pictures |
| --- | ---: | ---: |
| 1+1+1+1 | 4*b | 4 |
| 1+1+2 | 2*b | 3 |
| 1+2+1 | 2*b | 3 |
| 1+3 | b | 2 |
| 2+1+1 | 2*b | 3 |
| 2+2 | k | 2 |
| 3+1 | b | 2 |

At options `{16384,4,4096}`, `2+2` uniquely wins with cost 4096. A local
longest-first `3+1` costs 16384; all bob costs 65536. At `{0,4,4096}`,
the minimum cost is zero. The fewest-output and longest-first tie rules pick
`3+1` over `1+3`. Each output plane is still exactly the input constant color,
so every byte can be checked without another field-matching implementation.

The first field starts at tick 0. `2+2` covers [0,900900) and
[900900,1801800). `3+1` covers [0,1351350) and [1351350,1801800).
The API consumer checks both option choices for A and the default for B.
It additionally keeps the original telecine.m2v 20-field shape/clock call;
that additional call does not independently certify its optimum or all pixels.

The demo uses exactly options `{16384,4,4096}` for any input path. It is run
on both witnesses. Its CSV must start with the exact LF-terminated header
`first_field,field_count,start27,end27,width,height`. The fixed validator checks
the two `2+2` records, all Y/Cb/Cr bytes, exact length and EOF. These finite
examples supplement the required full matching/cadence/replay tests; they do
not replace B-picture reordering, BFF, RFF, field-pair or memory-peak tests.
