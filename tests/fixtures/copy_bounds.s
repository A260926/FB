# A mov between the guard and the jump must not break the proof, and a
# zero-extending 32 bit write to the index must be recognized. Here the index
# is copied through eax and the table is bounded to two entries even though a
# valid third target follows.
.text
.globl copy_bounds
.type copy_bounds,@function
copy_bounds:
 movl %edi,%edi
 cmpl $1,%edi
 ja .Ldefault
 movl %edi,%eax
 jmp *.Lcopy_table(,%rax,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Ldefault:
 movl $-1,%eax
 ret
.Ltail:
 movl $99,%eax
 ret
.size copy_bounds,.-copy_bounds
.section .rodata
.p2align 3
.Lcopy_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Ltail
