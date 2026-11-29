; Disassembly of file: tests/fixtures/copy_bounds.o
; Mon Nov 30 08:27:07 2026
; Mode: 64 bits
; Syntax: YASM/NASM
; Instruction set: 8086, x64

default rel

global copy_bounds: function


SECTION .text   align=4 execute                         ; section number 1, code

copy_bounds:; Function begin
        mov     edi, edi                                ; 0000 _ 89. FF
        cmp     edi, 1                                  ; 0002 _ 83. FF, 01
        ja      ?_003                                   ; 0005 _ 77, 15
        mov     eax, edi                                ; 0007 _ 89. F8
; Note: Address is not rip-relative
        jmp     near [abs ?_004+rax*8]                  ; 0009 _ FF. 24 C5, 00000000(d)

?_001:  mov     eax, 10                                 ; 0010 _ B8, 0000000A
        ret                                             ; 0015 _ C3

?_002:  mov     eax, 20                                 ; 0016 _ B8, 00000014
        ret                                             ; 001B _ C3
; copy_bounds End of function

?_003:  ; Local function
        mov     eax, 4294967295                         ; 001C _ B8, FFFFFFFF
        ret                                             ; 0021 _ C3

        mov     eax, 99                                 ; 0022 _ B8, 00000063
        ret                                             ; 0027 _ C3


SECTION .rodata align=8 noexecute                       ; section number 2, const

?_004:                                                  ; switch/case jump table
        dq ?_001                                        ; 0000 _ 0000000000000000 (d)
        dq ?_002                                        ; 0008 _ 0000000000000000 (d)

        dq Unnamed_1_22                                 ; 0010 _ 0000000000000000 (d)


