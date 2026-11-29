# The range guard is invalidated by a write to the index register before the
# indirect jump. The table must fall back to the heuristic and keep all four
# valid entries, not the two allowed by the stale guard.
.text
.globl invalidation
.type invalidation,@function
invalidation:
 movl %edi,%edi
 cmpl $1,%edi
 ja .Ldefault
 xorl %ecx,%ecx
 jmp *.Linv_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Lcase2:
 movl $30,%eax
 ret
.Lcase3:
 movl $40,%eax
 ret
.Ldefault:
 movl $-1,%eax
 ret
.size invalidation,.-invalidation
.section .rodata
.p2align 3
.Linv_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
