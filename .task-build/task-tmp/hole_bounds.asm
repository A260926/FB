; Disassembly of file: tests/fixtures/hole_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global hole_bounds: function


SECTION .text   align=4 execute                         ; section number 1, code

hole_bounds:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 3                                  ; 0002 _ 83. FF, 03
        ja      ?_004                                   ; 0005 _ 77, 19
; Note: Address is not rip-relative
        jmp     near [abs ?_005+rdi*8]                  ; 0007 _ FF. 24 FD, 00000000(d)

?_001:  mov     eax, 10                                 ; 000E _ B8, 0000000A
        ret                                             ; 0013 _ C3

?_002:  mov     eax, 20                                 ; 0014 _ B8, 00000014
        ret                                             ; 0019 _ C3

?_003:  mov     eax, 40                                 ; 001A _ B8, 00000028
        ret                                             ; 001F _ C3
; hole_bounds End of function

?_004:  ; Local function
        mov     eax, 4294967295                         ; 0020 _ B8, FFFFFFFF
        ret                                             ; 0025 _ C3

.tail:  ; Local function
        mov     eax, 99                                 ; 0026 _ B8, 00000063
        ret                                             ; 002B _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_005:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)
        dq 0000000000000000H                            ; 0010 _ 0000000000000000 
        dq ?_003                                        ; 0018 _ 0000000000000000 (d)


