# The guard proves four entries, but the third slot holds zero (a hole in the
# table). The table must still be four entries long: the proof is
# authoritative, and the invalid slot must not shorten it. Later slots are
# still valid case targets.
.text
.globl hole_bounds
.type hole_bounds,@function
hole_bounds:
 movl %edi,%edi
 cmpl $3,%edi
 ja .Ldefault
 jmp *.Lhole_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Lcase3:
 movl $40,%eax
 ret
.Ldefault:
 movl $-1,%eax
 ret
.tail:
 movl $99,%eax
 ret
.size hole_bounds,.-hole_bounds
.section .rodata
.p2align 3
.Lhole_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad 0
 .quad .Lcase3
