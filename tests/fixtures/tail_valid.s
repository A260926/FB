# The guard proves two entries but the table is followed by a valid code
# address. Without the guard this address would be read as a third table
# entry and would extend the table. With the guard the table stops after the
# second entry and the tail address is never treated as a case.
.text
.globl tail_valid
.type tail_valid,@function
tail_valid:
 movl %edi,%edi
 cmpl $1,%edi
 ja .Ldefault
 jmp *.Ltail_table(,%rdi,8)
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
.size tail_valid,.-tail_valid
.section .rodata
.p2align 3
.Ltail_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Ltail
