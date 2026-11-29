# One jump table used by two indirect jumps. The first use is guarded for two
# entries, the second has no guard at all. The two-entry proof must not cut the
# table down: the unguarded use keeps the existing heuristic, which finds all
# four valid entries.
.text
.globl shared_guarded
.type shared_guarded,@function
shared_guarded:
 movl %edi,%edi
 cmpl $1,%edi
 ja .Ldefault2
 jmp *.Lshared_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Ldefault2:
 movl $-1,%eax
 ret
.size shared_guarded,.-shared_guarded

.globl shared_unguarded
.type shared_unguarded,@function
shared_unguarded:
 jmp *.Lshared_table(,%rdi,8)
.Lcase2:
 movl $30,%eax
 ret
.Lcase3:
 movl $40,%eax
 ret
.size shared_unguarded,.-shared_unguarded
.section .rodata
.p2align 3
.Lshared_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
