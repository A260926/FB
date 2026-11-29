# No range guard at all. The disassembler keeps its classic heuristic: read
# until the next label or an invalid entry. This checks that nothing is cut
# just because a compare exists elsewhere.
.text
.globl plain_table
.type plain_table,@function
plain_table:
 jmp *.Lplain_table(,%rdi,8)
.Lcase0:
 movl $10,%eax
 ret
.Lcase1:
 movl $20,%eax
 ret
.Lcase2:
 movl $30,%eax
 ret
.size plain_table,.-plain_table
.section .rodata
.p2align 3
.Lplain_table:
 .quad .Lcase0
 .quad .Lcase1
 .quad .Lcase2
 .quad 0
