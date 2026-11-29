# One jump table used by two guarded indirect jumps. The first use proves two
# entries and the second proves four. The table must keep four entries.
.text
.globl shared_two
.type shared_two,@function
shared_two:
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
.size shared_two,.-shared_two

.globl shared_all
.type shared_all,@function
shared_all:
 movl %edi,%edi
 cmpl $3,%edi
 ja .Ldefault3
 jmp *.Lshared_table(,%rdi,8)
.Lcase2:
 movl $30,%eax
 ret
.Lcase3:
 movl $40,%eax
 ret
.Ldefault3:
 movl $-1,%eax
 ret
.size shared_all,.-shared_all
.section .rodata
.p2align 3
.Lshared_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad .Lcase3
